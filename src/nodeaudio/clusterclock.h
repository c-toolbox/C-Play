/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef CLUSTERCLOCK_H
#define CLUSTERCLOCK_H

#include <array>
#include <atomic>
#include <cstdint>
#include <mutex>

namespace nodeaudio {

// Relates a node's steady clock to the master's, and records when the node swaps its frames.
// Used by audio to master (NodeAudioSender) to express capture times in the master's clock.
//
// Clock offset: the master writes its steady clock into every frame's sync data right before it
// is sent (encode()); the node reads it on SGCT's network thread as the data arrives (decode()).
// Each frame gives offset + network delay; the smallest value of the last few seconds is used,
// since the delay is never negative and on a LAN its minimum is a few tens of microseconds.
//
// Swap times: SGCT calls preSync() right after the swap on every machine, so the node records the
// time there. Frame-locked clusters swap all machines together.
class ClusterClock {
public:
    static ClusterClock &instance();

    // Node, SGCT network thread: the master's steady clock when it sent this frame's sync data, and
    // the master's audio to master UDP port.
    void onMasterStamp(int64_t masterNs, uint16_t audioPort);
    // Node, any thread: localNs (this machine's steady clock) in the master's steady clock. False
    // until the first sync data arrived.
    bool toMasterNs(int64_t localNs, int64_t &masterNs) const;
    // Node: local minus master clock, ns (status/logging). 0 when unknown.
    int64_t offsetNs() const;
    // Node: the port the master receives audio on (0 = unknown yet).
    uint16_t masterAudioPort() const;

    // Node, render thread (preSync): a frame was just swapped.
    void onSwap();
    // Number of swaps so far. A frame drawn while swapCount() is n is shown at swap n + 1.
    uint64_t swapCount() const;
    // Time of swap number n, when it is one of the last kSwapHistory swaps.
    bool swapTimeNs(uint64_t n, int64_t &ns) const;

private:
    ClusterClock() = default;

    static constexpr int64_t kWindowNs = 2'000'000'000; // offset minimum: 2..4 s of samples
    static constexpr size_t kSwapHistory = 32;

    mutable std::mutex m_offsetMutex;
    int64_t m_bucketStartNs = 0;
    int64_t m_bucketMin = 0;
    int64_t m_previousMin = 0;
    bool m_hasBucket = false;
    bool m_hasPrevious = false;
    std::atomic<int64_t> m_offsetNs{0};
    std::atomic<bool> m_offsetValid{false};
    std::atomic<uint16_t> m_audioPort{0};

    // Written by the render thread only.
    std::atomic<uint64_t> m_swapCount{0};
    struct SwapEntry {
        std::atomic<uint64_t> index{0};
        std::atomic<int64_t> ns{0};
    };
    std::array<SwapEntry, kSwapHistory> m_swaps{};
};

} // namespace nodeaudio

#endif // CLUSTERCLOCK_H
