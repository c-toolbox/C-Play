/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef NODEAUDIOSENDER_H
#define NODEAUDIOSENDER_H

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace nodeaudio {

// Node side of audio to master: the audio a layer captures on this node is sent to the master
// (UDP unicast to the master address of the cluster configuration, on the port the master syncs),
// timed so that the master plays it when the video captured at the same moment is shown here.
//
// Timing, all in this node's steady clock until the last step:
//  - capture time of the samples: push() gives the time a block of samples became available.
//    The sample timeline (index -> capture time) is estimated from these as the earliest
//    consistent fit over a few seconds, since delivery is only ever late.
//  - video latency: noteVideoFrame() gives the arrival time of the frame the layer draws; the
//    next swap (ClusterClock) shows it. The smoothed difference is the delay the audio needs.
//  - play time = capture time + video latency, converted to the master's clock (ClusterClock).
//
// Thread safety: push() from any thread (capture callbacks), noteVideoFrame() from the render
// thread. Packets are built and sent on an own thread. Shared by the layer and its capture
// backend through std::shared_ptr.
class NodeAudioSender {
public:
    // masterHost: the master's address (resolved on the sender thread).
    NodeAudioSender(uint32_t layerId, std::string masterHost);
    ~NodeAudioSender();

    NodeAudioSender(const NodeAudioSender &) = delete;
    NodeAudioSender &operator=(const NodeAudioSender &) = delete;

    // Any thread: interleaved float samples that became available at deliveryNs (steady clock of
    // this machine, see steadyNowNs()). A change of channels or rate starts a new session.
    void push(const float *interleaved, size_t frames, int channels, int sampleRate, int64_t deliveryNs);

    // Render thread, every frame while sending: arrival time (steady clock) of the video frame the
    // layer draws this frame; newFrame is false when it shows the same frame again.
    void noteVideoFrame(int64_t arrivalNs, bool newFrame);

    uint32_t layerId() const { return m_layerId; }
    // Smoothed capture -> display latency of the video on this node.
    int64_t videoLatencyNs() const { return m_videoLatencyNs.load(); }

private:
    struct Measurement {
        uint64_t endIndex = 0; // timeline index after the last frame of the block
        int64_t deliveryNs = 0;
    };

    // Earliest consistent fit of capture time = baseNs + index / rate (sender thread).
    struct Timeline {
        bool valid = false;
        int64_t baseNs = 0;
        int64_t bucketStartNs = 0;
        int64_t bucketMin = 0;
        int64_t previousMin = 0;
        bool hasPrevious = false;
        void reset() { *this = Timeline{}; }
        void add(const Measurement &m, int rate);
    };

    void run();

    const uint32_t m_layerId;
    const std::string m_masterHost;
    std::thread m_thread;

    std::mutex m_mutex;
    std::condition_variable m_cv;
    bool m_stop = false;
    // Guarded by m_mutex.
    int m_channels = 0;
    int m_rate = 0;
    uint32_t m_session = 0;
    uint64_t m_nextIndex = 0;         // timeline index after the last pushed frame
    uint64_t m_pendingStartIndex = 0; // timeline index of m_pending's first frame
    std::vector<float> m_pending;
    std::vector<Measurement> m_measurements;
    bool m_timelineReset = false;

    std::atomic<int64_t> m_videoLatencyNs;

    // Render thread (noteVideoFrame).
    bool m_frameNoted = false;
    int64_t m_frameArrivalNs = 0;
    uint64_t m_frameSwap = 0;
    bool m_latencyMeasured = false;
};

} // namespace nodeaudio

#endif // NODEAUDIOSENDER_H
