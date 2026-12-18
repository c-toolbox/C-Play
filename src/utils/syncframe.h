// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <sgct/shareddata.h>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace cplay::sync {

// SGCT drains zero or more packets before each draw. Only the flag on the
// wire controls how many bytes to read. A pending action survives until used.
inline bool readCommand(const std::vector<std::byte>& data, unsigned int& pos, bool& pending) {
    bool present = false;
    sgct::deserializeObject(data, pos, present);
    pending |= present;
    return present;
}

// An ordinary position sample can still be from before the master's async
// seek. Keep the last explicit target until the player has applied it.
inline void readPosition(const std::vector<std::byte>& data, unsigned int& pos,
                         double& position, bool& pendingSeek) {
    double sample = 0.0;
    sgct::deserializeObject(data, pos, sample);
    const bool seek = readCommand(data, pos, pendingSeek);
    if (seek || !pendingSeek)
        position = sample;
}

struct LayerPacket {
    uint32_t id = 0;
    bool full = false;
    int type = -1;
    std::vector<std::byte> payload;
};

struct LayerFrame {
    bool replacesList = false;
    bool preLoad = false;
    std::vector<LayerPacket> packets;
};

// A list replacement can itself contain incremental packets for retained
// layers. Even "always" packets can carry deltas (text, seeks, web input).
// Preserve their order and own the bytes after SGCT recycles its buffers.
inline bool readLayerFrame(const std::vector<std::byte>& data, unsigned int& pos,
                           std::vector<LayerFrame>& frames) {
    auto available = [&](size_t n) { return pos <= data.size() && n <= data.size() - pos; };
    if (!available(2 * sizeof(bool) + sizeof(int)))
        return false;

    LayerFrame frame;
    int count = 0;
    sgct::deserializeObject(data, pos, frame.replacesList);
    sgct::deserializeObject(data, pos, frame.preLoad);
    sgct::deserializeObject(data, pos, count);
    if (count < 0 || count > 10000)
        return false;

    frame.packets.reserve(count);
    for (int i = 0; i < count; ++i) {
        if (!available(sizeof(uint32_t) + sizeof(int) +
                       (frame.replacesList ? sizeof(bool) + sizeof(int) : 0)))
            return false;
        LayerPacket& packet = frame.packets.emplace_back();
        sgct::deserializeObject(data, pos, packet.id);
        if (frame.replacesList) {
            sgct::deserializeObject(data, pos, packet.full);
            sgct::deserializeObject(data, pos, packet.type);
        }
        int size = 0;
        sgct::deserializeObject(data, pos, size);
        if (size < 0 || !available(size))
            return false;
        packet.payload.assign(data.begin() + pos, data.begin() + pos + size);
        pos += size;
    }
    frames.push_back(std::move(frame));
    return true;
}

} // namespace cplay::sync
