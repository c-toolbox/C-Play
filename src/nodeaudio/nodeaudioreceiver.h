/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef NODEAUDIORECEIVER_H
#define NODEAUDIORECEIVER_H

#include "nodeaudioprotocol.h"

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace nodeaudio {

// Master side of audio to master: the audio one layer receives from its capturing node, buffered
// by sample index and played out at the times the node asked for (PacketHeader::playAtNs).
//
// pull() runs on the audio output callback. It reads the sample due at the moment the output
// buffer reaches the speakers and keeps the read position on that schedule with a small playback
// rate correction (at most +-0.5 %), so drift between the node's capture clock and the master's
// output clock never builds up. Larger errors (a stream restart, a jump of the node's timeline)
// resync at once.
//
// When the audio arrives too late to be played on time (slow capture path on the node, e.g. the
// large blocks of a DirectShow WDM audio filter), the stream adds the missing time as automatic
// delay rather than dropping out; status() reports it.
class NodeAudioStream {
public:
    explicit NodeAudioStream(uint32_t layerId);

    uint32_t layerId() const { return m_layerId; }

    // Receiver thread.
    void onPacket(const PacketHeader &header, const float *samples, int64_t nowNs, const std::string &source);
    // Drop queued samples immediately on a pause, seek or stop.
    void clear();

    // Audio thread: fills frames x channels interleaved samples for an output buffer that is heard
    // at dacNs (master steady clock). delayNs: extra delay from the settings. requiredMarginNs: how
    // long before its play time a sample must be here to make it into the output (output latency
    // plus buffering). Returns false (and silence) when the stream has nothing to play or another
    // channel count than expected.
    bool pull(float *out, int channels, size_t frames, int64_t dacNs, int64_t delayNs, int64_t requiredMarginNs);

    // Format of the stream being received; false while nothing is received.
    bool format(int &sampleRate, int &channels) const;

    struct Status {
        bool receiving = false;
        int sampleRate = 0;
        int channels = 0;
        std::string source;          // sender address
        double videoLatencyMs = 0.0; // node: capture -> display
        double autoDelayMs = 0.0;    // added because the audio arrived late
        uint64_t missingFrames = 0;  // frames played as silence since the stream started
        uint64_t resyncs = 0;
    };
    Status status() const;

private:
    void resetSession(const PacketHeader &header);
    float sampleAt(int64_t index, int channel) const; // caller holds m_mutex

    const uint32_t m_layerId;
    mutable std::mutex m_mutex;

    uint32_t m_session = 0;
    int m_rate = 0;
    int m_channels = 0;
    std::vector<float> m_ring;
    int64_t m_capacity = 0;  // frames
    bool m_hasData = false;
    int64_t m_writeEnd = 0;  // one past the newest frame received
    int64_t m_validFrom = 0; // older frames belong to an abandoned part of the timeline
    int64_t m_lastPacketNs = 0;
    std::string m_source;
    int64_t m_videoLatencyNs = 0;

    // Play time of frame i: m_anchorNs + (i - m_anchorIndex) / rate.
    bool m_anchored = false;
    int64_t m_anchorIndex = 0;
    double m_anchorNs = 0.0;

    // How early packets arrive before their play time: minimum over 2..4 s.
    int64_t m_marginBucketStartNs = 0;
    int64_t m_marginBucketMin = 0;
    int64_t m_marginPreviousMin = 0;
    bool m_hasMarginBucket = false;
    bool m_hasMarginPrevious = false;
    double m_autoDelayNs = 0.0;

    // Audio thread state.
    bool m_playing = false;
    double m_readPos = 0.0;
    uint64_t m_missingFrames = 0;
    uint64_t m_resyncs = 0;
};

// Master: one UDP socket receiving the audio of every node for every layer, dispatched to the
// subscribed streams by layer id. The socket is open while any stream is subscribed.
class NodeAudioReceiver {
public:
    static NodeAudioReceiver &instance();

    // Any thread. The stream stays subscribed while the returned pointer lives.
    std::shared_ptr<NodeAudioStream> subscribe(uint32_t layerId);
    // UDP port to receive on (AudioSettings::nodeAudioPort()).
    void setPort(uint16_t port);
    // Last socket error, empty when receiving.
    std::string lastError() const;

    ~NodeAudioReceiver();

private:
    NodeAudioReceiver() = default;
    void run();
    bool hasSubscribers();

    mutable std::mutex m_mutex;
    std::condition_variable m_cv;
    std::unordered_map<uint32_t, std::weak_ptr<NodeAudioStream>> m_streams;
    std::thread m_thread;
    bool m_stop = false;
    std::atomic<uint16_t> m_port{kDefaultPort};
    std::string m_lastError;
};

} // namespace nodeaudio

#endif // NODEAUDIORECEIVER_H
