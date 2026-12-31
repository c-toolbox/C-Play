// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <sgct/shareddata.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <map>
#include <mutex>
#include <numeric>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace cplay::sync {

// Master: finds the nodes that connect while the show runs, e.g. after C-Troll started
// them again. Most state is only sent when it changes, so such a node has missed all of it.
// Nodes are identified by their sync port, which is unique in a cluster.
class RejoinTracker {
public:
    struct Node {
        int port = 0;            // of the sync connection
        int dataConnection = -1; // id of the data transfer connection, -1 when it has none
        bool connected = false;
    };

    // A node opened a new data transfer connection. Called from the network threads. Needed as
    // well as update(), which misses a node that is replaced between two frames: the new
    // process can already be waiting when the connection of the old one closes.
    void dataConnected(int connection) {
        const std::lock_guard<std::mutex> lock(m_mutex);
        m_dataConnected.insert(connection);
    }

    // Render thread, every frame, with all nodes. Those in the first call start with the show
    // and get its state as it is set up.
    void update(const std::vector<Node>& nodes) {
        std::set<int> dataConnected;
        {
            const std::lock_guard<std::mutex> lock(m_mutex);
            dataConnected.swap(m_dataConnected);
        }
        for (const Node& node : nodes) {
            const auto known = m_connected.find(node.port);
            const bool isNew = known != m_connected.end()
                && (!known->second || dataConnected.contains(node.dataConnection));
            if (!node.connected)
                m_waiting.erase(node.port);
            else if (isNew)
                m_waiting.insert(node.port);
            m_connected[node.port] = node.connected;
        }
    }

    // The nodes that still need the state of the show. Kept until sent(), as the state cannot
    // be sent while synchronization is off.
    const std::set<int>& waiting() const { return m_waiting; }
    void sent() { m_waiting.clear(); }

private:
    std::mutex m_mutex;
    std::set<int> m_dataConnected;
    std::map<int, bool> m_connected;
    std::set<int> m_waiting;
};

// The files of the show. Applying them opens them again, so unlike the other state they are
// addressed to the nodes that need them, and every other node plays on undisturbed.
struct ShowFiles {
    int loadFileId = 0;
    std::string loadedFile, nodeMediaMap, overlayFile, bgImageFile, fgImageFile;
    bool multiVideoEnabled = false;
    std::string multiVideoConfig, noSignalImageCapture, noSignalImageDirectShow;
};

inline void writeShowFiles(std::vector<std::byte>& data, const std::set<int>& ports, const ShowFiles& files) {
    using sgct::serializeObject;
    serializeObject(data, static_cast<int>(ports.size()));
    if (ports.empty())
        return;
    for (int port : ports)
        serializeObject(data, port);
    serializeObject(data, files.loadFileId);
    serializeObject(data, files.multiVideoEnabled);
    for (const std::string* s : { &files.loadedFile, &files.nodeMediaMap, &files.overlayFile, &files.bgImageFile,
                                  &files.fgImageFile, &files.multiVideoConfig, &files.noSignalImageCapture,
                                  &files.noSignalImageDirectShow })
        serializeObject(data, *s);
}

// Returns false for incomplete data. ports is empty in all frames without files.
inline bool readShowFiles(const std::vector<std::byte>& data, unsigned int& pos, std::vector<int>& ports,
                          ShowFiles& files) {
    auto read = [&](auto& value) {
        if (pos > data.size() || sizeof(value) > data.size() - pos)
            return false;
        sgct::deserializeObject(data, pos, value);
        return true;
    };
    ports.clear();
    int count = 0;
    if (!read(count) || count < 0 || count > 10000)
        return false;
    if (count == 0)
        return true;
    ports.resize(count);
    if (!std::all_of(ports.begin(), ports.end(), read) || !read(files.loadFileId) || !read(files.multiVideoEnabled))
        return false;
    for (std::string* s : { &files.loadedFile, &files.nodeMediaMap, &files.overlayFile, &files.bgImageFile,
                            &files.fgImageFile, &files.multiVideoConfig, &files.noSignalImageCapture,
                            &files.noSignalImageDirectShow }) {
        uint32_t size = 0;
        if (!read(size) || size > data.size() - pos)
            return false;
        s->assign(reinterpret_cast<const char*>(data.data() + pos), size);
        pos += size;
    }
    return true;
}

// How far the running nodes are ahead of the position the master sends, in seconds, for each
// playing layer (0: the main video). They drift apart from it together, e.g. in every seek, which
// takes the master longer. A node that joins has to line up with its neighbours, so for some time
// the others measure this and the master passes it on.
using Leads = std::map<uint32_t, double>;

// Each packet is a complete snapshot. A missing layer has no recent report.
inline std::optional<double> leadFor(const Leads& leads, uint32_t layer) {
    if (const auto it = leads.find(layer); it != leads.end())
        return it->second;
    return std::nullopt;
}

inline void writeLeads(std::vector<std::byte>& data, const Leads& leads) {
    sgct::serializeObject(data, static_cast<int>(leads.size()));
    for (const auto& [layer, lead] : leads) {
        sgct::serializeObject(data, layer);
        sgct::serializeObject(data, lead);
    }
}

// Incomplete data leaves the last snapshot intact. The next valid empty snapshot
// must still clear the leads on the layers.
inline bool readLeads(const std::vector<std::byte>& data, unsigned int& pos, Leads& leads) {
    constexpr size_t EntrySize = sizeof(uint32_t) + sizeof(double);
    int count = 0;
    if (pos > data.size() || sizeof(count) > data.size() - pos)
        return false;
    sgct::deserializeObject(data, pos, count);
    if (count < 0 || static_cast<size_t>(count) > (data.size() - pos) / EntrySize)
        return false;
    leads.clear();
    for (int i = 0; i < count; ++i) {
        uint32_t layer = 0;
        double lead = 0.;
        sgct::deserializeObject(data, pos, layer);
        sgct::deserializeObject(data, pos, lead);
        leads[layer] = lead;
    }
    return true;
}

// A node's message to the master with its leads.
constexpr char LeadPacketId[8] = { 'C', 'P', 'L', 'E', 'A', 'D', '1', 0 };

inline std::vector<std::byte> leadPacket(int node, const Leads& leads) {
    const auto* id = reinterpret_cast<const std::byte*>(LeadPacketId);
    std::vector<std::byte> data(id, id + sizeof(LeadPacketId));
    sgct::serializeObject(data, node);
    writeLeads(data, leads);
    return data;
}

// Returns false for all other messages.
inline bool parseLeadPacket(std::span<const std::byte> packet, int& node, Leads& leads) {
    if (packet.size() < sizeof(LeadPacketId) + sizeof(node)
        || std::memcmp(packet.data(), LeadPacketId, sizeof(LeadPacketId)) != 0)
        return false;
    const std::vector<std::byte> data(packet.begin(), packet.end());
    unsigned int pos = sizeof(LeadPacketId);
    sgct::deserializeObject(data, pos, node);
    return readLeads(data, pos, leads);
}

inline double median(std::vector<double> values) {
    const auto middle = values.begin() + values.size() / 2;
    std::nth_element(values.begin(), middle, values.end());
    return *middle;
}

// Positions move in steps of a frame, so the lead of a node changes between two values. This is
// their average, without those that are far off, e.g. at a loop.
inline double averageLead(std::vector<double> values) {
    const double middle = median(values);
    std::erase_if(values, [middle](double value) { return std::abs(value - middle) > 0.1; });
    return std::accumulate(values.begin(), values.end(), 0.) / static_cast<double>(values.size());
}

// Master: the latest leads of every node. Times in seconds of any steady clock.
class NodeLeads {
public:
    // Between rejoins the render thread can send an empty snapshot without a clock read or lock.
    bool hasReports() const { return m_hasReports.load(); }

    // Called from the network threads.
    void set(int node, Leads leads, double now) {
        const std::lock_guard<std::mutex> lock(m_mutex);
        m_nodes[node] = { std::move(leads), now };
        m_hasReports = true;
    }

    // The median of the nodes that reported lately.
    Leads latest(double now) {
        const std::lock_guard<std::mutex> lock(m_mutex);
        std::erase_if(m_nodes, [now](const auto& node) { return now - node.second.second > MaxAge; });
        if (m_nodes.empty()) {
            m_hasReports = false;
            return {};
        }
        std::map<uint32_t, std::vector<double>> values;
        for (const auto& [node, report] : m_nodes) {
            for (const auto& [layer, lead] : report.first)
                values[layer].push_back(lead);
        }
        Leads result;
        for (auto& [layer, v] : values)
            result[layer] = median(std::move(v));
        return result;
    }

private:
    static constexpr double MaxAge = 1.;
    std::atomic_bool m_hasReports = false;
    std::mutex m_mutex;
    std::map<int, std::pair<Leads, double>> m_nodes;
};

} // namespace cplay::sync
