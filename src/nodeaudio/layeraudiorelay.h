/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef LAYERAUDIORELAY_H
#define LAYERAUDIORELAY_H

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

struct mpv_handle;
class BaseLayer;

namespace nodeaudio {

class NodeAudioPlayer;
class NodeAudioStream;

// One output per receiving layer. The same path can monitor the relay on the master.
class LayerAudioOutput {
public:
    explicit LayerAudioOutput(uint32_t layerId);
    ~LayerAudioOutput();
    void clear();
    void receive(BaseLayer &layer, const std::vector<std::byte> &data, unsigned int &pos);

private:
    std::shared_ptr<NodeAudioStream> m_stream;
    std::unique_ptr<NodeAudioPlayer> m_player;
    std::vector<float> m_samples;
};

// Master only. Capture the selected track from the mpv instance drawing the video.
// The pipe reader must stay alive until mpv has closed its audio output.
class LayerAudioRelay {
public:
    LayerAudioRelay();
    ~LayerAudioRelay();
    bool active() const { return m_active.load(); }
    // Render thread. Don't retry a failed pipe or missing PCM driver every frame.
    bool requested() const { return m_requested; }
    void configure(mpv_handle *handle, bool enabled);
    void shutdown();
    void reset();
    void setBuffering(bool buffering);
    void encode(std::vector<std::byte> &data, uint32_t layerId, bool paused, int volume);

private:
    void startTimeline(int64_t nowNs); // caller holds m_mutex
    class Pipe;
    std::unique_ptr<Pipe> m_pipe;
    std::vector<std::pair<std::string, std::string>> m_savedOptions;
    bool m_requested = false;
    std::atomic_bool m_active{false};

    // Shared by mpv events, the pipe reader and the frame sync thread.
    std::mutex m_mutex;
    std::vector<std::byte> m_pcm;
    size_t m_read = 0;
    bool m_buffering = false;
    int64_t m_startNs = 0;
    uint64_t m_sent = 0;
    uint32_t m_session = 0;
    bool m_stopPending = false;
};

} // namespace nodeaudio
#endif
