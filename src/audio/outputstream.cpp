/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "outputstream.h"

#include "audiosettings.h"
#include <audio/audiomixer.h>
#include <audio/portaudiolock.h>
#include <utils/guardedthread.h>

#include <sgct/log.h>

#include <QString>

#include <algorithm>
#include <chrono>
#include <format>
#include <utility>

namespace cplay::audio {

namespace {
using Clock = std::chrono::steady_clock;

constexpr auto kRetryInterval = std::chrono::seconds(5);
// Sound that waits for the device: more than this would be heard as a delay.
constexpr double kMaxQueuedSeconds = 0.2;

// The output device of the audio settings. Caller holds portAudioMutex().
PaDeviceIndex chosenDevice() {
    const PaDeviceIndex fallback = Pa_GetDefaultOutputDevice();
    // The JACK output is a virtual stream: any device stands in for it.
    if (jackOutputSelected() || !AudioSettings::portAudioCustomOutput()
        || AudioSettings::portAudioOutputDevice().isEmpty() || AudioSettings::portAudioOutputApi().isEmpty())
        return fallback;
    const int count = Pa_GetDeviceCount();
    for (int i = 0; i < count; ++i) {
        const PaDeviceInfo *info = Pa_GetDeviceInfo(i);
        const PaHostApiInfo *api = info ? Pa_GetHostApiInfo(info->hostApi) : nullptr;
        if (info && api && info->maxOutputChannels > 0
            && QString::fromUtf8(info->name) == AudioSettings::portAudioOutputDevice()
            && QString::fromUtf8(api->name) == AudioSettings::portAudioOutputApi())
            return i;
    }
    return fallback;
}

// Channels to open on the device, 0 when it has none.
int channelsFor(PaDeviceIndex device, const OutputStream::Source &source) {
    const int most = device != paNoDevice ? outputMaxChannels(device) : 0;
    if (most <= 0)
        return 0;
    return std::clamp(source.mixToOutput ? configuredOutputChannels(most) : source.channels, 1, most);
}
} // namespace

OutputStream::OutputStream(std::string name, PaSampleFormat format, PaStreamCallback *callback, void *userData)
    : m_name(std::move(name)), m_format(format), m_callback(callback), m_userData(userData) {
}

OutputStream::~OutputStream() {
    shutdown();
}

bool OutputStream::open(const Source &source) {
    if (m_open || source.channels <= 0 || source.sampleRate <= 0.)
        return false;
    const std::lock_guard<std::mutex> lock(m_mutex);
    if (m_source == source)
        return false;
    const bool first = !m_source;
    m_source = source;
    if (first)
        m_playing = true;
    m_changed = true;
    if (!m_thread.joinable())
        m_thread = std::thread(guardedThread("sound output", [this] { run(); }));
    m_cv.notify_all();
    return first;
}

void OutputStream::setPlaying(bool playing) {
    const std::lock_guard<std::mutex> lock(m_mutex);
    if (!m_source || m_playing == playing)
        return;
    m_playing = playing;
    m_changed = true;
    m_cv.notify_all();
}

bool OutputStream::isPaused() const {
    const std::lock_guard<std::mutex> lock(m_mutex);
    return m_source && !m_playing;
}

void OutputStream::refresh(const Source &source) {
    const std::lock_guard<std::mutex> lock(m_mutex);
    if (!m_source)
        return;
    if (source.channels > 0 && source.sampleRate > 0.)
        m_source = source;
    m_refresh = m_changed = true;
    m_cv.notify_all();
}

void OutputStream::close() {
    const std::lock_guard<std::mutex> lock(m_mutex);
    if (!m_source)
        return;
    m_source.reset();
    m_blocks.clear();
    m_changed = true;
    m_cv.notify_all();
}

void OutputStream::shutdown() {
    {
        const std::lock_guard<std::mutex> lock(m_mutex);
        m_source.reset();
        m_blocks.clear();
        m_quit = true;
    }
    m_cv.notify_all();
    if (m_thread.joinable())
        m_thread.join();
    m_quit = false;
}

void OutputStream::write(std::vector<float> samples, int channels) {
    if (!m_open || channels <= 0 || samples.empty())
        return;
    const std::lock_guard<std::mutex> lock(m_mutex);
    if (!m_source || !m_playing)
        return;
    std::size_t queued = samples.size();
    for (const Block &block : m_blocks)
        queued += block.samples.size();
    const auto most = static_cast<std::size_t>(m_source->sampleRate * channels * kMaxQueuedSeconds);
    while (queued > most && !m_blocks.empty()) {
        queued -= m_blocks.front().samples.size();
        m_blocks.pop_front();
    }
    m_blocks.push_back({std::move(samples), channels});
    m_cv.notify_all();
}

void OutputStream::run() {
    Clock::time_point nextAttempt{};
    std::unique_lock<std::mutex> lock(m_mutex);
    while (!m_quit) {
        const auto somethingToDo = [this] { return m_quit || m_changed || !m_blocks.empty(); };
        if (m_source && !m_stream)
            m_cv.wait_until(lock, nextAttempt, somethingToDo);
        else
            m_cv.wait(lock, somethingToDo);
        if (m_quit)
            break;

        const std::optional<Source> source = m_source;
        const bool playing = m_playing;
        const bool refresh = std::exchange(m_refresh, false);
        m_changed = false;
        Block block;
        if (!m_blocks.empty()) {
            block = std::move(m_blocks.front());
            m_blocks.pop_front();
        }
        lock.unlock();

        if (m_stream && (!source || (refresh && outputChanged(*source))))
            closeStream();
        if (!source || refresh)
            nextAttempt = {};
        if (source && !m_stream && Clock::now() >= nextAttempt && !openStream(*source))
            nextAttempt = Clock::now() + kRetryInterval;

        if (m_stream && playing != m_started) {
            const PaError error = playing ? paStartStream(m_stream) : paStopStream(m_stream);
            if (error == paNoError || (!playing && error == paStreamIsStopped)) {
                m_started = playing;
            } else {
                fail(Pa_GetErrorText(error));
                closeStream();
                nextAttempt = Clock::now() + kRetryInterval;
            }
        }
        if (m_stream && m_started && !block.samples.empty() && block.channels == m_channels) {
            const PaError error = paWriteStream(m_stream, block.samples.data(),
                                                static_cast<unsigned long>(block.samples.size() / block.channels));
            if (error != paNoError && error != paOutputUnderflowed) {
                fail(Pa_GetErrorText(error));
                closeStream();
                nextAttempt = Clock::now() + kRetryInterval;
            }
        }
        lock.lock();
    }
    lock.unlock();

    closeStream();
    if (std::exchange(m_paInitialized, false))
        paTerminate();
}

bool OutputStream::openStream(const Source &source) {
    if (!m_paInitialized) {
        if (const PaError error = paInitialize(); error != paNoError) {
            fail(Pa_GetErrorText(error));
            return false;
        }
        m_paInitialized = true;
    }

    const std::lock_guard<std::recursive_mutex> paLock(portAudioMutex());
    PaStreamParameters parameters{};
    parameters.device = chosenDevice();
    const PaDeviceInfo *device = parameters.device != paNoDevice ? Pa_GetDeviceInfo(parameters.device) : nullptr;
    const int channels = channelsFor(parameters.device, source);
    // A computer without an audio output: the picture is shown without sound.
    if (!device || channels <= 0) {
        fail("there is no audio output device");
        return false;
    }
    parameters.channelCount = channels;
    parameters.sampleFormat = m_format;
    parameters.suggestedLatency = device->defaultLowOutputLatency;

    m_channels = channels; // before the callback runs
    PaStream *stream = nullptr;
    const PaError error = paOpenStream(&stream, nullptr, &parameters, source.sampleRate, source.framesPerBuffer, paClipOff,
                                       m_callback, m_callback ? m_userData : nullptr);
    if (error != paNoError) {
        fail(Pa_GetErrorText(error));
        return false;
    }
    m_stream = stream;
    m_device = parameters.device;
    m_started = false;
    m_open = true;
    m_lastError.clear();
    sgct::Log::Info(std::format("{}: plays {} Hz, {} channels on '{}' with {} channels", m_name, source.sampleRate,
                                source.channels, device->name, channels));
    return true;
}

void OutputStream::closeStream() {
    m_open = false;
    if (!m_stream)
        return;
    if (m_started) {
        const PaError error = paStopStream(m_stream);
        if (error != paNoError && error != paStreamIsStopped)
            paAbortStream(m_stream);
    }
    paCloseStream(m_stream);
    m_stream = nullptr;
    m_started = false;
    m_device = paNoDevice;
}

bool OutputStream::outputChanged(const Source &source) const {
    const std::lock_guard<std::recursive_mutex> paLock(portAudioMutex());
    const PaDeviceIndex device = chosenDevice();
    return device != m_device || channelsFor(device, source) != m_channels || outputRoutingChanged(m_stream, device);
}

void OutputStream::fail(const std::string &text) {
    // Tried again every few seconds: only what is new is worth a line in the log.
    if (text == m_lastError)
        return;
    m_lastError = text;
    sgct::Log::Error(std::format("{}: no sound, {}", m_name, text));
}

} // namespace cplay::audio
