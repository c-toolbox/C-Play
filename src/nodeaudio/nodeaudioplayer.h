/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef NODEAUDIOPLAYER_H
#define NODEAUDIOPLAYER_H

#include <audio/audiomixer.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

namespace nodeaudio {

class NodeAudioStream;

// Plays the audio received for one layer (see NodeAudioStream) on the PortAudio
// output device of the audio settings, through the layer's channel mapping (standard up/down mix
// or spatial mapping), like the layers that capture their audio on the master.
//
// Opening and closing the output runs on an own worker thread; the render thread only calls
// keepAlive() every frame while the audio should play. The output follows the stream's format and
// closes shortly after the calls stop. Without PortAudio support it plays nothing.
class NodeAudioPlayer {
public:
    explicit NodeAudioPlayer(uint32_t layerId);
    // Audio supplied directly by layer sync, without subscribing to the audio-to-master socket.
    explicit NodeAudioPlayer(std::shared_ptr<NodeAudioStream> stream);
    ~NodeAudioPlayer();

    NodeAudioPlayer(const NodeAudioPlayer &) = delete;
    NodeAudioPlayer &operator=(const NodeAudioPlayer &) = delete;

    // Render thread, every frame while the audio should play. volume is linear 0..1, delayMs the
    // extra delay of the audio settings; port: the UDP port, or zero for layer sync.
    void keepAlive(float volume, bool reportLevels, bool mixToOutput, const cplay::audio::SpatialSource &source,
                   uint16_t port, int delayMs);
    // Reopens the output, e.g. after the output device setting changed.
    void restart();
    // Peak level since the previous call in [0..1], or -1 when nothing was played meanwhile.
    float takePeak();
    // Human readable state for the UI.
    std::string status() const;

    // PortAudio callback thread.
    void fillOutput(float *out, unsigned long frames, double dacLatencySeconds);

private:
    void run();
    bool open(int sampleRate, int channels);
    void close();
    // Worker thread: the output open for channels source channels differs from what open() would
    // choose now (another device, channel count or routing).
    bool outputChanged(int channels) const;

    const uint32_t m_layerId;
    std::shared_ptr<NodeAudioStream> m_stream;
    cplay::audio::ChannelMixer m_mixer;

    std::thread m_thread;
    mutable std::mutex m_mutex;
    std::condition_variable m_cv;
    bool m_terminate = false;
    bool m_restart = false;
    std::chrono::steady_clock::time_point m_lastKeepAlive{};

    // Worker thread.
    bool m_paInitialized = false;
    void *m_paStream = nullptr; // PaStream
    int m_openDevice = -1;      // PaDeviceIndex of m_paStream
    std::string m_lastLoggedError;

    // Read by the PortAudio callback.
    std::atomic<bool> m_running{false};
    std::atomic<int> m_sourceChannels{0};
    std::atomic<int> m_outChannels{2};
    std::atomic<int> m_sampleRate{0};
    std::atomic<int64_t> m_outputLatencyNs{0};
    std::atomic<int64_t> m_bufferNs{0};
    std::atomic<int64_t> m_delayNs{0};
    std::atomic<float> m_volume{1.f};
    std::atomic<bool> m_reportLevels{false};
    std::atomic<bool> m_mixToOutput{true};
    std::atomic<float> m_peak{-1.f};

    std::string m_deviceName; // guarded by m_mutex
};

} // namespace nodeaudio

#endif // NODEAUDIOPLAYER_H
