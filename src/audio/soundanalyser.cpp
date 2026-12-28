/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "audio/soundanalyser.h"
#include "utils/guardedthread.h"

#ifdef CPLAY_PORTAUDIO
#include "audio/sharedaudiooutput.h"
#endif
#include "audiosettings.h"
#include <sgct/log.h>

#include <algorithm>
#include <cstring>
#include <format>
#include <functional>

#ifdef _WIN32
#include <windows.h>
#include <audioclient.h>
#include <mmdeviceapi.h>
#if __has_include(<audioclientactivationparams.h>)
#include <audioclientactivationparams.h>
#endif
#endif
#ifdef JACK_SUPPORT
#include <jack/jack.h>
#endif

namespace cplay::audio {

namespace {

constexpr auto ListenAfterUse = std::chrono::seconds(3);
constexpr auto Interval = std::chrono::milliseconds(10);
constexpr auto RetryInterval = std::chrono::seconds(5);
constexpr int64_t TapSilentMs = 150;

int64_t nowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

#ifdef _WIN32

#if !__has_include(<audioclientactivationparams.h>)
// Not in the headers of MinGW.
enum AUDIOCLIENT_ACTIVATION_TYPE { AUDIOCLIENT_ACTIVATION_TYPE_DEFAULT, AUDIOCLIENT_ACTIVATION_TYPE_PROCESS_LOOPBACK };
enum PROCESS_LOOPBACK_MODE { PROCESS_LOOPBACK_MODE_INCLUDE_TARGET_PROCESS_TREE, PROCESS_LOOPBACK_MODE_EXCLUDE_TARGET_PROCESS_TREE };
struct AUDIOCLIENT_PROCESS_LOOPBACK_PARAMS {
    DWORD TargetProcessId;
    PROCESS_LOOPBACK_MODE ProcessLoopbackMode;
};
struct AUDIOCLIENT_ACTIVATION_PARAMS {
    AUDIOCLIENT_ACTIVATION_TYPE ActivationType;
    union {
        AUDIOCLIENT_PROCESS_LOOPBACK_PARAMS ProcessLoopbackParams;
    };
};
#define VIRTUAL_AUDIO_DEVICE_PROCESS_LOOPBACK L"VAD\\Process_Loopback"
#endif

// Waits for the system to hand out the audio client. Called on a thread of the system.
class ActivationHandler : public IActivateAudioInterfaceCompletionHandler, public IAgileObject {
public:
    ActivationHandler() : m_done(CreateEventW(nullptr, TRUE, FALSE, nullptr)) {}
    bool wait(DWORD milliseconds) const { return WaitForSingleObject(m_done, milliseconds) == WAIT_OBJECT_0; }

    HRESULT STDMETHODCALLTYPE ActivateCompleted(IActivateAudioInterfaceAsyncOperation *) override {
        SetEvent(m_done);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void **object) override {
        if (id == __uuidof(IUnknown) || id == __uuidof(IActivateAudioInterfaceCompletionHandler))
            *object = static_cast<IActivateAudioInterfaceCompletionHandler *>(this);
        else if (id == __uuidof(IAgileObject))
            *object = static_cast<IAgileObject *>(this);
        else {
            *object = nullptr;
            return E_NOINTERFACE;
        }
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++m_references; }
    ULONG STDMETHODCALLTYPE Release() override {
        const ULONG left = --m_references;
        if (left == 0)
            delete this;
        return left;
    }

private:
    virtual ~ActivationHandler() { CloseHandle(m_done); }
    std::atomic<ULONG> m_references{1};
    HANDLE m_done;
};

// What this process and its child processes play through the system's mixer.
class ProcessRecorder {
public:
    ProcessRecorder() : m_event(CreateEventW(nullptr, FALSE, FALSE, nullptr)) {}
    ~ProcessRecorder() {
        close();
        CloseHandle(m_event);
    }

    bool isOpen() const { return m_capture != nullptr; }

    // Empty, or why it did not work.
    std::string open() {
        const HRESULT result = tryOpen();
        if (SUCCEEDED(result))
            return {};
        close();
        return std::format("Windows does not let C-Play listen to its own sound (error {:#010x}). This needs Windows 10 version 2004 or newer.",
                           static_cast<unsigned long>(result));
    }

    void close() {
        if (m_client)
            m_client->Stop();
        if (m_capture)
            m_capture->Release();
        if (m_client)
            m_client->Release();
        m_capture = nullptr;
        m_client = nullptr;
    }

    void waitForSound(std::chrono::milliseconds longest) const {
        WaitForSingleObject(m_event, static_cast<DWORD>(longest.count()));
    }

    // Hands on what has been recorded since the last call.
    void read(SoundTap &tap) {
        UINT32 frames = 0;
        HRESULT result = S_OK;
        while (m_capture && SUCCEEDED(result = m_capture->GetNextPacketSize(&frames)) && frames > 0) {
            BYTE *data = nullptr;
            DWORD flags = 0;
            result = m_capture->GetBuffer(&data, &frames, &flags, nullptr, nullptr);
            if (FAILED(result))
                break;
            if (flags & AUDCLNT_BUFFERFLAGS_SILENT) {
                m_silence.resize(static_cast<std::size_t>(frames) * Channels, 0.f);
                tap.write(m_silence.data(), Channels, frames, SampleRate);
            } else {
                tap.write(reinterpret_cast<const float *>(data), Channels, frames, SampleRate);
            }
            m_capture->ReleaseBuffer(frames);
        }
        if (FAILED(result))
            close(); // opened again later
    }

private:
    static constexpr int Channels = 2;
    static constexpr int SampleRate = 48000;

    HRESULT tryOpen() {
        // Not in older versions of Windows, where C-Play has to start as well.
        using Activate = HRESULT(WINAPI *)(LPCWSTR, REFIID, PROPVARIANT *, IActivateAudioInterfaceCompletionHandler *,
                                           IActivateAudioInterfaceAsyncOperation **);
        static const HMODULE s_library = LoadLibraryExW(L"mmdevapi.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        const auto activate = s_library ? reinterpret_cast<Activate>(reinterpret_cast<void *>(
                                              GetProcAddress(s_library, "ActivateAudioInterfaceAsync")))
                                        : nullptr;
        if (!activate)
            return E_NOTIMPL;

        AUDIOCLIENT_ACTIVATION_PARAMS parameters{};
        parameters.ActivationType = AUDIOCLIENT_ACTIVATION_TYPE_PROCESS_LOOPBACK;
        parameters.ProcessLoopbackParams.TargetProcessId = GetCurrentProcessId();
        parameters.ProcessLoopbackParams.ProcessLoopbackMode = PROCESS_LOOPBACK_MODE_INCLUDE_TARGET_PROCESS_TREE;
        PROPVARIANT property{};
        property.vt = VT_BLOB;
        property.blob.cbSize = sizeof(parameters);
        property.blob.pBlobData = reinterpret_cast<BYTE *>(&parameters);

        auto *handler = new ActivationHandler;
        IActivateAudioInterfaceAsyncOperation *operation = nullptr;
        HRESULT result = activate(VIRTUAL_AUDIO_DEVICE_PROCESS_LOOPBACK, __uuidof(IAudioClient), &property, handler, &operation);
        if (SUCCEEDED(result)) {
            HRESULT activated = E_FAIL;
            IUnknown *client = nullptr;
            result = handler->wait(3000) ? operation->GetActivateResult(&activated, &client) : HRESULT_FROM_WIN32(ERROR_TIMEOUT);
            if (SUCCEEDED(result))
                result = activated;
            if (SUCCEEDED(result))
                result = client->QueryInterface(__uuidof(IAudioClient), reinterpret_cast<void **>(&m_client));
            if (client)
                client->Release();
        }
        if (operation)
            operation->Release();
        handler->Release();
        if (FAILED(result))
            return result;

        WAVEFORMATEX format{};
        format.wFormatTag = WAVE_FORMAT_IEEE_FLOAT;
        format.nChannels = Channels;
        format.nSamplesPerSec = SampleRate;
        format.wBitsPerSample = 32;
        format.nBlockAlign = Channels * sizeof(float);
        format.nAvgBytesPerSec = SampleRate * format.nBlockAlign;
        constexpr DWORD Flags = AUDCLNT_STREAMFLAGS_LOOPBACK | AUDCLNT_STREAMFLAGS_EVENTCALLBACK | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM;
        result = m_client->Initialize(AUDCLNT_SHAREMODE_SHARED, Flags, 200000, 0, &format, nullptr);
        if (SUCCEEDED(result))
            result = m_client->SetEventHandle(m_event);
        if (SUCCEEDED(result))
            result = m_client->GetService(__uuidof(IAudioCaptureClient), reinterpret_cast<void **>(&m_capture));
        if (SUCCEEDED(result))
            result = m_client->Start();
        return result;
    }

    HANDLE m_event;
    IAudioClient *m_client = nullptr;
    IAudioCaptureClient *m_capture = nullptr;
    std::vector<float> m_silence;
};
#endif // _WIN32

#ifdef JACK_SUPPORT
// Everything that is connected to the playback ports of JACK.
class JackRecorder {
public:
    ~JackRecorder() { close(); }

    bool isOpen() const { return m_client && !m_gone; }

    std::string open() {
        close();
        jack_status_t status{};
        m_client = jack_client_open("cplay-listen", JackNoStartServer, &status);
        if (!m_client)
            return "The JACK server is not running.";
        m_gone = false;
        m_port = jack_port_register(m_client, "in", JACK_DEFAULT_AUDIO_TYPE, JackPortIsInput, 0);
        jack_set_process_callback(m_client, &JackRecorder::process, this);
        jack_on_shutdown(m_client, [](void *self) { static_cast<JackRecorder *>(self)->m_gone = true; }, this);
        if (!m_port || jack_activate(m_client) != 0) {
            close();
            return "C-Play could not listen to JACK.";
        }
        connect();
        return {};
    }

    void close() {
        if (m_client) {
            jack_deactivate(m_client);
            jack_client_close(m_client);
        }
        m_client = nullptr;
        m_port = nullptr;
    }

    // Follows the connections others make. JACK sums what is connected to one port.
    void connect() {
        if (!isOpen())
            return;
        const std::string own = jack_port_name(m_port);
        if (const char **playback = jack_get_ports(m_client, nullptr, JACK_DEFAULT_AUDIO_TYPE, JackPortIsPhysical | JackPortIsInput)) {
            for (int i = 0; playback[i]; ++i) {
                const char **sources = jack_port_get_all_connections(m_client, jack_port_by_name(m_client, playback[i]));
                for (int k = 0; sources && sources[k]; ++k) {
                    if (!jack_port_connected_to(m_port, sources[k]))
                        jack_connect(m_client, sources[k], own.c_str());
                }
                jack_free(sources);
            }
            jack_free(playback);
        }
        if (const char **sources = jack_port_get_connections(m_port)) {
            for (int i = 0; sources[i]; ++i) {
                if (!playsBack(sources[i]))
                    jack_disconnect(m_client, sources[i], own.c_str());
            }
            jack_free(sources);
        }
    }

    const std::shared_ptr<SoundTap> tap = std::make_shared<SoundTap>();

private:
    bool playsBack(const char *source) const {
        bool found = false;
        const char **targets = jack_port_get_all_connections(m_client, jack_port_by_name(m_client, source));
        for (int i = 0; targets && targets[i] && !found; ++i) {
            const jack_port_t *port = jack_port_by_name(m_client, targets[i]);
            found = port && (jack_port_flags(port) & JackPortIsPhysical);
        }
        jack_free(targets);
        return found;
    }

    static int process(jack_nframes_t frames, void *arg) {
        auto *self = static_cast<JackRecorder *>(arg);
        self->tap->write(static_cast<const float *>(jack_port_get_buffer(self->m_port, frames)), 1, frames,
                         static_cast<int>(jack_get_sample_rate(self->m_client)));
        return 0;
    }

    jack_client_t *m_client = nullptr;
    jack_port_t *m_port = nullptr;
    std::atomic_bool m_gone{false};
};

bool jackInUse() {
#ifdef _WIN32
#ifdef CPLAY_PORTAUDIO
    if (jackOutputSelected())
        return true;
#endif
    return AudioSettings::preferredAudioOutputDriver().contains(QLatin1String("jack"));
#else
    return true; // also how PipeWire hands out what it plays
#endif
}
#endif // JACK_SUPPORT

} // namespace

// ---- SoundTap --------------------------------------------------------------

std::atomic_bool SoundTap::s_listening{false};

void SoundTap::write(const float *interleaved, int channels, std::size_t frames, int sampleRate) {
    if (!s_listening.load(std::memory_order_relaxed) || channels <= 0)
        return;
    const float scale = 1.f / static_cast<float>(channels);
    std::size_t written = m_written.load(std::memory_order_relaxed);
    for (std::size_t i = 0; i < frames; ++i, interleaved += channels) {
        float sum = 0.f;
        for (int c = 0; c < channels; ++c)
            sum += interleaved[c];
        m_samples[written++ % Size].store(sum * scale, std::memory_order_relaxed);
    }
    m_sampleRate.store(sampleRate, std::memory_order_relaxed);
    m_lastWriteMs.store(nowMs(), std::memory_order_relaxed);
    m_written.store(written, std::memory_order_release);
}

bool SoundTap::read(std::array<float, SoundFeatures::WindowSize> &samples, int &sampleRate) const {
    const std::size_t written = m_written.load(std::memory_order_acquire);
    if (written < samples.size() || nowMs() - m_lastWriteMs.load(std::memory_order_relaxed) > TapSilentMs)
        return false;
    sampleRate = m_sampleRate.load(std::memory_order_relaxed);
    for (std::size_t i = 0; i < samples.size(); ++i)
        samples[i] = m_samples[(written - samples.size() + i) % Size].load(std::memory_order_relaxed);
    return true;
}

// ---- SoundAnalyser ---------------------------------------------------------

SoundAnalyser &SoundAnalyser::instance() {
    static SoundAnalyser analyser;
    return analyser;
}

SoundAnalyser::~SoundAnalyser() {
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_stop = true;
    }
    m_wake.notify_all();
    if (m_thread.joinable())
        m_thread.join();
}

SoundFrame SoundAnalyser::current() {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_lastUse = std::chrono::steady_clock::now();
    if (!m_running && !m_stop) {
        if (m_thread.joinable())
            m_thread.join(); // has nothing left to do
        m_running = true;
        m_thread = std::thread(guardedThread("sound analysis", [this] { run(); }));
    }
    return m_frame;
}

std::string SoundAnalyser::problem() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_problem;
}

void SoundAnalyser::addTap(std::shared_ptr<SoundTap> tap) {
    std::lock_guard<std::mutex> lock(m_mutex);
    std::erase_if(m_taps, [](const auto &other) { return other.expired(); });
    m_taps.push_back(std::move(tap));
}

void SoundAnalyser::run() {
    using Clock = std::chrono::steady_clock;
    SoundTap::s_listening = true;
    sgct::Log::Info("SoundAnalyser: listening to what C-Play plays");

    const auto features = std::make_unique<SoundFeatures>();
    std::array<float, SoundFeatures::WindowSize> samples{};
    std::string problem;
    const auto report = [&problem](std::string text) {
        if (!text.empty() && text != problem)
            sgct::Log::Warning("SoundAnalyser: " + text);
        problem = std::move(text);
    };

#ifdef _WIN32
    const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const auto system = std::make_unique<ProcessRecorder>();
    const auto systemTap = std::make_unique<SoundTap>();
#elif !defined(JACK_SUPPORT)
    report("Listening to the sound is only possible on Windows, or with JACK.");
#endif
#ifdef JACK_SUPPORT
    const auto jack = std::make_unique<JackRecorder>();
#endif
    Clock::time_point lastCheck{};
    Clock::time_point lastTime = Clock::now();

    while (true) {
        const Clock::time_point now = Clock::now();
        if (now - lastCheck >= (problem.empty() ? std::chrono::seconds(1) : RetryInterval)) {
            lastCheck = now;
            std::string found;
#ifdef _WIN32
            if (!system->isOpen())
                found = system->open();
#endif
#ifdef JACK_SUPPORT
            if (!jackInUse())
                jack->close();
            else if (jack->isOpen())
                jack->connect();
            else if (std::string error = jack->open(); !error.empty())
                found = std::move(error);
            report(std::move(found));
#elif defined(_WIN32)
            report(std::move(found));
#endif
        }

#ifdef _WIN32
        if (system->isOpen()) {
            system->waitForSound(2 * Interval);
            system->read(*systemTap);
        } else
#endif
            std::this_thread::sleep_for(Interval);

        std::vector<std::shared_ptr<SoundTap>> taps;
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            for (const auto &weak : m_taps) {
                if (auto tap = weak.lock())
                    taps.push_back(std::move(tap));
            }
        }
        const auto listenTo = [&](const SoundTap &tap) {
            int sampleRate = 0;
            if (tap.read(samples, sampleRate))
                features->add(samples.data(), sampleRate);
        };
        for (const auto &tap : taps)
            listenTo(*tap);
#ifdef _WIN32
        listenTo(*systemTap);
#endif
#ifdef JACK_SUPPORT
        listenTo(*jack->tap);
#endif
        const Clock::time_point time = Clock::now();
        SoundFrame frame = features->finish(std::chrono::duration<double>(time - lastTime).count());
        lastTime = time;

        std::lock_guard<std::mutex> lock(m_mutex);
        frame.beats += m_beats;
        m_frame = frame;
        m_problem = problem;
        if (m_stop || time - m_lastUse > ListenAfterUse) {
            m_beats = frame.beats;
            m_frame = {};
            m_frame.beats = m_beats;
            m_problem.clear();
            m_running = false;
            break;
        }
    }
    SoundTap::s_listening = false;
#ifdef _WIN32
    system->close();
    if (SUCCEEDED(com))
        CoUninitialize();
#endif
    sgct::Log::Info("SoundAnalyser: no one follows the sound any more");
}

} // namespace cplay::audio
