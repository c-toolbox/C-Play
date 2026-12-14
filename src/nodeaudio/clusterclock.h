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
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <span>
#include <string>

namespace nodeaudio {

// Relates a node's steady clock to the master's, and records when the node swaps its frames.
// Used by audio to master (NodeAudioSender) to express capture times in the master's clock.
//
// Clock offset: each sample is the node's clock when a master clock stamp arrived minus that
// stamp, i.e. offset + delay. The smallest sample of the last few seconds is used, since the
// delay is never negative and on a LAN its minimum is a few tens of microseconds. Samples come
// from two places:
// - Clock packets on the data transfer connection (clockPacket()), which the master sends a few
//   times per second. The node stamps them on SGCT's network thread as they arrive, so their
//   delay is the network delay only.
// - The master's clock in every frame's sync data (encode()). SGCT decodes sync data on the
//   node's render thread right before postSyncPreDraw, not as it arrives, so these samples
//   include the time the data waited for the node's frame. They are only a fallback for when
//   the data transfer connection is missing: the minimum ignores them when clock packets arrive.
//
// Swap times: SGCT calls preSync() right after the swap on every machine, so the node records the
// time there. Frame-locked clusters swap all machines together.
class ClusterClock {
public:
    static ClusterClock &instance();

    // Master: a data transfer packet with the master's steady clock masterNs.
    static std::string clockPacket(int64_t masterNs);
    // Node: true if packet is a clock packet, with the master's clock it carries.
    static bool parseClockPacket(std::span<const std::byte> packet, int64_t &masterNs);

    // Node, render thread (decode()): the master's steady clock when it sent this frame's sync
    // data, and the master's audio to master UDP port.
    void onMasterStamp(int64_t masterNs, uint16_t audioPort);
    // Node, SGCT network thread: a clock packet with the master's clock masterNs arrived at
    // arrivalNs (this machine's steady clock).
    void onMasterClockPacket(int64_t masterNs, int64_t arrivalNs);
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

    // A master clock stamp masterNs was received at localNs (this machine's steady clock).
    void addOffsetSample(int64_t masterNs, int64_t localNs);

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
