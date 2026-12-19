// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "mainvideomix.h"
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
// seek. Keep the last explicit target until the player has applied it or
// a new file replaces the one that was being sought.
inline void applyPosition(double sample, bool seek, bool newLoad,
                          double& position, bool& pendingSeek) {
    if (newLoad || seek || !pendingSeek) {
        position = sample;
        pendingSeek = seek;
    }
}

inline void readPosition(const std::vector<std::byte>& data, unsigned int& pos,
                         double& position, bool& pendingSeek) {
    double sample = 0.0;
    bool seek = false;
    sgct::deserializeObject(data, pos, sample);
    sgct::deserializeObject(data, pos, seek);
    applyPosition(sample, seek, false, position, pendingSeek);
}

inline void writeVideoMix(std::vector<std::byte>& data, MainVideoMix& mix) {
    using sgct::serializeObject;
    serializeObject(data, mix.prepareId);
    serializeObject(data, mix.takeId);
    serializeObject(data, mix.progress);
    serializeObject(data, mix.dirty);
    if (mix.dirty) {
        serializeObject(data, mix.seekFromId);
        serializeObject(data, mix.loadedFile);
        serializeObject(data, mix.nodeMediaMap);
        serializeObject(data, mix.position);
        serializeObject(data, mix.audioId);
        serializeObject(data, mix.audioTrackFile);
        mix.dirty = false;
    }
}

inline bool readVideoMix(const std::vector<std::byte>& data, unsigned int& pos, MainVideoMix& frame) {
    auto read = [&](auto& value) {
        if (pos > data.size() || sizeof(value) > data.size() - pos)
            return false;
        sgct::deserializeObject(data, pos, value);
        return true;
    };
    auto readString = [&](std::string& value) {
        uint32_t size = 0;
        if (!read(size) || size > data.size() - pos)
            return false;
        value.assign(reinterpret_cast<const char*>(data.data() + pos), size);
        pos += size;
        return true;
    };
    if (!read(frame.prepareId) || !read(frame.takeId) || !read(frame.progress) || !read(frame.dirty))
        return false;
    return !frame.dirty || (read(frame.seekFromId) && readString(frame.loadedFile)
        && readString(frame.nodeMediaMap) && read(frame.position) && read(frame.audioId)
        && readString(frame.audioTrackFile));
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
