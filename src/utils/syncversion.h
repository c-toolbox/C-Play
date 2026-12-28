// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <sgct/shareddata.h>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <map>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace cplay::sync {

// The order and types of everything the master sends to the nodes: encode() in main.cpp and the
// encode functions of the layers. Raise it with every change of those. A node only reads the
// data of a master with the same number.
constexpr uint32_t SyncFormat = 1;

struct SyncVersion {
    uint32_t format = 0; // 0: from before the version was sent
    std::string version; // of C-Play, for messages

    bool operator==(const SyncVersion&) const = default;
};

namespace detail {
constexpr uint32_t SyncVersionMark = 0x56535043; // "CPSV"
}

inline void writeSyncVersion(std::vector<std::byte>& data, const SyncVersion& version) {
    sgct::serializeObject(data, detail::SyncVersionMark);
    sgct::serializeObject(data, version.format);
    sgct::serializeObject(data, version.version);
}

// Leaves pos where it was and returns format 0 for data without a version.
inline SyncVersion readSyncVersion(const std::vector<std::byte>& data, unsigned int& pos) {
    uint32_t mark = 0;
    if (pos > data.size() || data.size() - pos < sizeof(mark))
        return {};
    std::memcpy(&mark, data.data() + pos, sizeof(mark));
    if (mark != detail::SyncVersionMark)
        return {};
    pos += sizeof(mark);
    SyncVersion version;
    sgct::deserializeObject(data, pos, version.format);
    sgct::deserializeObject(data, pos, version.version);
    return version;
}

// A node's message to the master with its own version.
constexpr char VersionPacketId[8] = { 'C', 'P', 'V', 'E', 'R', 'S', '1', 0 };

inline std::vector<std::byte> versionPacket(int node, const SyncVersion& version) {
    const auto* id = reinterpret_cast<const std::byte*>(VersionPacketId);
    std::vector<std::byte> data(id, id + sizeof(VersionPacketId));
    sgct::serializeObject(data, node);
    writeSyncVersion(data, version);
    return data;
}

// Returns false for all other messages.
inline bool parseVersionPacket(std::span<const std::byte> packet, int& node, SyncVersion& version) {
    if (packet.size() < sizeof(VersionPacketId) + sizeof(node)
        || std::memcmp(packet.data(), VersionPacketId, sizeof(VersionPacketId)) != 0)
        return false;
    const std::vector<std::byte> data(packet.begin(), packet.end());
    unsigned int pos = sizeof(VersionPacketId);
    try {
        sgct::deserializeObject(data, pos, node);
        version = readSyncVersion(data, pos);
    } catch (const std::exception&) {
        return false;
    }
    return version.format != 0;
}

// Master: the versions the nodes reported. Any thread.
class NodeVersions {
public:
    static NodeVersions& instance() {
        static NodeVersions versions;
        return versions;
    }

    // Returns true when the node had not reported this version yet.
    bool set(int node, const SyncVersion& version) {
        const std::lock_guard<std::mutex> lock(m_mutex);
        auto [it, added] = m_versions.try_emplace(node, version);
        if (added)
            return true;
        const bool changed = it->second != version;
        it->second = version;
        return changed;
    }

    std::optional<SyncVersion> get(int node) const {
        const std::lock_guard<std::mutex> lock(m_mutex);
        const auto it = m_versions.find(node);
        return it == m_versions.end() ? std::nullopt : std::optional(it->second);
    }

    // The node is gone. Another version can be started in its place.
    void forget(int node) {
        const std::lock_guard<std::mutex> lock(m_mutex);
        m_versions.erase(node);
    }

private:
    mutable std::mutex m_mutex;
    std::map<int, SyncVersion> m_versions;
};

} // namespace cplay::sync
