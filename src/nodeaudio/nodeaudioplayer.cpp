/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "nodeaudioplayer.h"
#include "utils/guardedthread.h"
#include "nodeaudioreceiver.h"

#include <sgct/log.h>

#include <algorithm>
#include <cmath>
#include <format>
#include <utility>

#ifdef CPLAY_PORTAUDIO
#include "audiosettings.h"
#include <audio/portaudiolock.h>
#include <portaudio.h>
#endif

namespace nodeaudio {

namespace {
constexpr auto kKeepAliveTimeout = std::chrono::milliseconds(750);
constexpr auto kRetryInterval = std::chrono::seconds(5);
constexpr unsigned long kFramesPerBuffer = 256;
// Safety added to the time a sample needs to reach the output.
constexpr int64_t kMarginSafetyNs = 5'000'000;

#ifdef CPLAY_PORTAUDIO
int outputCallback(const void *, void *output, unsigned long frames, const PaStreamCallbackTimeInfo *timeInfo,
                   PaStreamCallbackFlags, void *userData) {
    if (!output || !userData)
        return paContinue;
    // Time until this buffer is heard. Virtual streams of the shared output pass no times.
    double latency = -1.0;
    if (timeInfo && timeInfo->outputBufferDacTime > 0.0 && timeInfo->currentTime > 0.0) {
        const double d = timeInfo->outputBufferDacTime - timeInfo->currentTime;
        if (d >= 0.0 && d < 1.0)
            latency = d;
    }
    static_cast<NodeAudioPlayer *>(userData)->fillOutput(static_cast<float *>(output), frames, latency);
    return paContinue;
}

// The output device of the audio settings (same choice as the other PortAudio layers).
PaDeviceIndex chooseOutputDevice() {
    const PaDeviceIndex fallback = Pa_GetDefaultOutputDevice();
    // The JACK output is a virtual stream: any device stands in for it.
    if (cplay::audio::jackOutputSelected() || !AudioSettings::portAudioCustomOutput()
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
#endif
} // namespace

NodeAudioPlayer::NodeAudioPlayer(uint32_t layerId)
    : NodeAudioPlayer(NodeAudioReceiver::instance().subscribe(layerId)) {
}

NodeAudioPlayer::NodeAudioPlayer(std::shared_ptr<NodeAudioStream> stream)
    : m_layerId(stream->layerId()), m_stream(std::move(stream)) {
    m_lastKeepAlive = std::chrono::steady_clock::now();
    m_thread = std::thread(guardedThread("node audio player", [this] { run(); }));
}

NodeAudioPlayer::~NodeAudioPlayer() {
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_terminate = true;
    }
    m_cv.notify_all();
    if (m_thread.joinable())
        m_thread.join();
}

void NodeAudioPlayer::keepAlive(float volume, bool reportLevels, bool mixToOutput, const cplay::audio::SpatialSource &source,
                                uint16_t port, int delayMs) {
    if (port)
        NodeAudioReceiver::instance().setPort(port);
    m_volume.store(std::clamp(volume, 0.f, 1.f));
    m_reportLevels.store(reportLevels);
    m_delayNs.store(static_cast<int64_t>(delayMs) * 1'000'000);
    m_mixer.setSource(source);
    if (m_mixToOutput.exchange(mixToOutput) != mixToOutput && m_running.load())
        restart();
    bool wake = false;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_lastKeepAlive = std::chrono::steady_clock::now();
        wake = !m_running.load();
    }
    if (wake)
        m_cv.notify_all();
}

void NodeAudioPlayer::restart() {
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_restart = true;
    }
    m_cv.notify_all();
}

float NodeAudioPlayer::takePeak() {
    return m_peak.exchange(-1.f);
}

std::string NodeAudioPlayer::status() const {
    const NodeAudioStream::Status s = m_stream->status();
    const std::string error = NodeAudioReceiver::instance().lastError();
    if (!error.empty())
        return "Not receiving: " + error;
    if (!s.receiving)
        return "Waiting for audio from the node";
    std::string device;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        device = m_deviceName;
    }
    std::string text = std::format("{} Hz, {} ch from {}; node video latency {:.0f} ms", s.sampleRate, s.channels,
                                   s.source, s.videoLatencyMs);
    if (s.autoDelayMs >= 1.0)
        text += std::format("; audio arrives late, delayed {:.0f} ms behind the video", s.autoDelayMs);
    if (!m_running.load())
        text += "; output not open";
    else if (!device.empty())
        text += " -> " + device;
    return text;
}

void NodeAudioPlayer::fillOutput(float *out, unsigned long frames, double dacLatencySeconds) {
    const int outChannels = m_outChannels.load();
    const int srcChannels = m_sourceChannels.load();
    const int rate = m_sampleRate.load();
    if (srcChannels <= 0 || srcChannels > kMaxChannels || rate <= 0) {
        std::fill_n(out, static_cast<size_t>(frames) * outChannels, 0.f);
        return;
    }
    const int64_t latencyNs = dacLatencySeconds >= 0.0 ? static_cast<int64_t>(dacLatencySeconds * 1.0e9) : m_outputLatencyNs.load();
    const int64_t requiredMarginNs = latencyNs + 2 * m_bufferNs.load() + kMarginSafetyNs;
    const int64_t dacNs = steadyNowNs() + latencyNs;
    const int64_t delayNs = m_delayNs.load();
    const float volume = m_volume.load();

    constexpr unsigned long kChunk = 256;
    float source[kChunk * cplay::audio::kMaxChannels];
    float peak = 0.f;
    for (unsigned long first = 0; first < frames; first += kChunk) {
        const unsigned long n = std::min(kChunk, frames - first);
        const int64_t chunkDacNs = dacNs + static_cast<int64_t>(static_cast<double>(first) * 1.0e9 / rate);
        m_stream->pull(source, srcChannels, n, chunkDacNs, delayNs, requiredMarginNs);
        const size_t samples = static_cast<size_t>(n) * static_cast<size_t>(srcChannels);
        for (size_t i = 0; i < samples; ++i) {
            source[i] *= volume;
            peak = std::max(peak, std::fabs(source[i]));
        }
        m_mixer.processInterleaved(source, srcChannels, out + static_cast<size_t>(first) * outChannels, outChannels, n);
    }
    if (m_reportLevels.load()) {
        float previous = m_peak.load();
        while (peak > previous && !m_peak.compare_exchange_weak(previous, peak)) {
        }
    }
}

void NodeAudioPlayer::run() {
    auto nextAttempt = std::chrono::steady_clock::now();
    int openRate = 0;
    int openChannels = 0;
    std::unique_lock<std::mutex> lock(m_mutex);
    while (!m_terminate) {
        m_cv.wait_for(lock, std::chrono::milliseconds(200));
        if (m_terminate)
            break;

        const auto now = std::chrono::steady_clock::now();
        const bool wanted = now - m_lastKeepAlive < kKeepAliveTimeout;
        const bool restart = std::exchange(m_restart, false);
        lock.unlock();

        int rate = 0;
        int channels = 0;
        const bool hasFormat = m_stream->format(rate, channels);
        const bool formatChanged = hasFormat && (rate != openRate || channels != openChannels);
        // A restart request (audio settings changed) reopens the output only when the device,
        // its channel count or its routing would change, so other settings do not interrupt it.
        const bool reopen = restart && m_running.load() && outputChanged(openChannels);
        if (m_running.load() && (!wanted || reopen || formatChanged))
            close();
        if (wanted && hasFormat && !m_running.load() && (restart || formatChanged || now >= nextAttempt)) {
            if (open(rate, channels)) {
                openRate = rate;
                openChannels = channels;
            } else {
                nextAttempt = now + kRetryInterval;
            }
        }
        lock.lock();
    }
    lock.unlock();

    close();
#ifdef CPLAY_PORTAUDIO
    if (m_paInitialized)
        cplay::audio::paTerminate();
#endif
}

bool NodeAudioPlayer::outputChanged(int channels) const {
#ifdef CPLAY_PORTAUDIO
    std::lock_guard<std::recursive_mutex> paLock(cplay::audio::portAudioMutex());
    const PaDeviceIndex device = chooseOutputDevice();
    if (device != m_openDevice)
        return true;
    const int maxChannels = device != paNoDevice ? cplay::audio::outputMaxChannels(device) : 0;
    if (maxChannels <= 0)
        return true;
    const int wanted = m_mixToOutput.load() ? cplay::audio::configuredOutputChannels(maxChannels) : channels;
    if (std::clamp(wanted, 1, maxChannels) != m_outChannels.load())
        return true;
    return cplay::audio::outputRoutingChanged(static_cast<PaStream *>(m_paStream), device);
#else
    (void)channels;
    return false;
#endif
}

bool NodeAudioPlayer::open(int sampleRate, int channels) {
#ifdef CPLAY_PORTAUDIO
    const auto fail = [this](const std::string &msg) {
        if (msg != m_lastLoggedError) {
            m_lastLoggedError = msg;
            sgct::Log::Warning(std::format("Cluster audio: layer {}: {}", m_layerId, msg));
        }
        close();
        return false;
    };

    if (!m_paInitialized) {
        const PaError paErr = cplay::audio::paInitialize();
        if (paErr != paNoError)
            return fail(std::format("PortAudio initialization failed ({})", Pa_GetErrorText(paErr)));
        m_paInitialized = true;
    }

    PaStreamParameters params{};
    params.device = chooseOutputDevice();
    const PaDeviceInfo *device = params.device != paNoDevice ? Pa_GetDeviceInfo(params.device) : nullptr;
    const int maxChannels = params.device != paNoDevice ? cplay::audio::outputMaxChannels(params.device) : 0;
    if (!device || maxChannels <= 0)
        return fail("no audio output device");
    // Up/down mix to the output layout, or the source channels unmixed (as the other live layers).
    const int wanted = m_mixToOutput.load() ? cplay::audio::configuredOutputChannels(maxChannels) : channels;
    const int outChannels = std::clamp(wanted, 1, maxChannels);
    params.channelCount = outChannels;
    params.sampleFormat = paFloat32;
    params.suggestedLatency = device->defaultLowOutputLatency;

    m_sourceChannels.store(channels);
    m_outChannels.store(outChannels);
    m_sampleRate.store(sampleRate);
    m_bufferNs.store(static_cast<int64_t>(static_cast<double>(kFramesPerBuffer) * 1.0e9 / sampleRate));
    m_outputLatencyNs.store(static_cast<int64_t>(device->defaultLowOutputLatency * 1.0e9));

    PaStream *stream = nullptr;
    PaError paErr = cplay::audio::paOpenStream(&stream, nullptr, &params, static_cast<double>(sampleRate), kFramesPerBuffer,
                                               paClipOff, outputCallback, this);
    if (paErr == paNoError) {
        m_paStream = stream;
        m_openDevice = params.device;
        {
            std::lock_guard<std::recursive_mutex> paLock(cplay::audio::portAudioMutex());
            if (!cplay::audio::isSharedStream(stream)) {
                if (const PaStreamInfo *info = Pa_GetStreamInfo(stream); info && info->outputLatency > 0.0)
                    m_outputLatencyNs.store(static_cast<int64_t>(info->outputLatency * 1.0e9));
            }
        }
        m_running.store(true);
        paErr = cplay::audio::paStartStream(stream);
    }
    if (paErr != paNoError)
        return fail(std::format("could not open the audio output ({})", Pa_GetErrorText(paErr)));

    m_lastLoggedError.clear();
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_deviceName = std::format("'{}' ({} ch)", device->name, outChannels);
    }
    sgct::Log::Info(std::format("Cluster audio: layer {} plays {} Hz {} ch -> '{}' ({} ch)", m_layerId,
                                sampleRate, channels, device->name, outChannels));
    return true;
#else
    (void)sampleRate;
    (void)channels;
    if (m_lastLoggedError.empty()) {
        m_lastLoggedError = "built without PortAudio";
        sgct::Log::Warning("Audio to master: built without PortAudio - the audio of the nodes cannot be played");
    }
    return false;
#endif
}

void NodeAudioPlayer::close() {
    m_running.store(false);
#ifdef CPLAY_PORTAUDIO
    if (m_paStream) {
        PaStream *stream = static_cast<PaStream *>(m_paStream);
        if (cplay::audio::paStopStream(stream) != paNoError)
            cplay::audio::paAbortStream(stream);
        cplay::audio::paCloseStream(stream);
        m_paStream = nullptr;
    }
    m_openDevice = -1;
#endif
    m_sourceChannels.store(0);
    std::lock_guard<std::mutex> lock(m_mutex);
    m_deviceName.clear();
}

} // namespace nodeaudio
