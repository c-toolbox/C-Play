/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef NODEAUDIOPROTOCOL_H
#define NODEAUDIOPROTOCOL_H

#include <bit>
#include <chrono>
#include <cstddef>
#include <cstdint>

// Audio to master: wire format for the audio a node captures (DirectShow device, capture card)
// and sends back to the master over UDP unicast, so the master can play it in sync with the
// video the node shows. Every datagram is self-describing: a fixed header followed by
// interleaved float32 samples.
//
// Timing: playAtNs is the master's steady clock time at which the first sample of the packet
// should be heard. The node derives it from the capture time of the samples, the latency of
// its own video path (capture -> swap) and the clock offset to the master (see ClusterClock),
// so the master only has to schedule the samples against its own output clock.
namespace nodeaudio {

static_assert(std::endian::native == std::endian::little, "Node audio protocol assumes a little-endian host");

constexpr uint32_t kMagic = 0x414E5043; // "CPNA"
constexpr uint8_t kVersion = 1;
constexpr uint16_t kDefaultPort = 50110;
constexpr int kMaxChannels = 8;
// Keeps a datagram inside one Ethernet frame (no IP fragmentation).
constexpr size_t kMaxDatagram = 1400;

#pragma pack(push, 1)
struct PacketHeader {
    uint32_t magic;
    uint8_t version;
    uint8_t channels;
    uint16_t frames;       // sample frames in the payload
    uint32_t layerId;      // BaseLayer::identifier() of the layer the audio belongs to
    uint32_t sessionId;    // changes whenever the sender restarts its sample timeline
    uint32_t sampleRate;
    uint32_t flags;        // reserved, 0
    uint64_t sampleIndex;  // index of the first frame in the session's timeline
    int64_t playAtNs;      // master steady clock: when the first frame should be heard
    int64_t videoLatencyNs; // node: measured capture -> display latency of the video (status only)
};
#pragma pack(pop)
static_assert(sizeof(PacketHeader) == 48, "PacketHeader must stay 48 bytes on the wire");

constexpr size_t kMaxPayload = kMaxDatagram - sizeof(PacketHeader);

inline int maxFramesPerPacket(int channels) {
    return channels > 0 ? static_cast<int>(kMaxPayload / (static_cast<size_t>(channels) * sizeof(float))) : 0;
}

// Steady clock in nanoseconds; the time base of all node audio timestamps.
inline int64_t steadyNowNs() {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

} // namespace nodeaudio

#endif // NODEAUDIOPROTOCOL_H
