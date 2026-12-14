/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "clusterclock.h"
#include "nodeaudioprotocol.h"

#include <algorithm>
#include <charconv>
#include <cstring>
#include <format>
#include <string_view>

namespace nodeaudio {

namespace {
// The master's clock follows the prefix, then the closing brace. A fixed layout lets the node
// recognize the packet without parsing JSON, so the other data transfer consumers can skip it;
// they ignore its unknown "kind" anyway.
constexpr std::string_view kClockPacketPrefix = R"({"kind":"clock","v":1,"ns":)";
} // namespace

ClusterClock &ClusterClock::instance() {
    static ClusterClock clock;
    return clock;
}

std::string ClusterClock::clockPacket(int64_t masterNs) {
    return std::format("{}{}}}", kClockPacketPrefix, masterNs);
}

bool ClusterClock::parseClockPacket(std::span<const std::byte> packet, int64_t &masterNs) {
    if (packet.size() <= kClockPacketPrefix.size() + 1 ||
        std::memcmp(packet.data(), kClockPacketPrefix.data(), kClockPacketPrefix.size()) != 0) {
        return false;
    }
    const char *begin = reinterpret_cast<const char *>(packet.data()) + kClockPacketPrefix.size();
    const char *end = reinterpret_cast<const char *>(packet.data()) + packet.size();
    const auto [ptr, ec] = std::from_chars(begin, end, masterNs);
    return ec == std::errc() && ptr + 1 == end && *ptr == '}';
}

void ClusterClock::onMasterStamp(int64_t masterNs, uint16_t audioPort) {
    const int64_t now = steadyNowNs();
    m_audioPort.store(audioPort);
    addOffsetSample(masterNs, now);
}

void ClusterClock::onMasterClockPacket(int64_t masterNs, int64_t arrivalNs) {
    addOffsetSample(masterNs, arrivalNs);
}

void ClusterClock::addOffsetSample(int64_t masterNs, int64_t localNs) {
    if (masterNs == 0)
        return;
    const int64_t now = localNs;
    const int64_t sample = now - masterNs;

    std::lock_guard<std::mutex> lock(m_offsetMutex);
    if (!m_hasBucket || now - m_bucketStartNs >= kWindowNs) {
        // Rotate: the previous bucket keeps the minimum for one more window, so the estimate
        // always covers at least kWindowNs of samples.
        if (m_hasBucket) {
            m_previousMin = m_bucketMin;
            m_hasPrevious = true;
        }
        m_bucketStartNs = now;
        m_bucketMin = sample;
        m_hasBucket = true;
    } else {
        m_bucketMin = std::min(m_bucketMin, sample);
    }
    const int64_t offset = m_hasPrevious ? std::min(m_bucketMin, m_previousMin) : m_bucketMin;
    m_offsetNs.store(offset);
    m_offsetValid.store(true);
}

bool ClusterClock::toMasterNs(int64_t localNs, int64_t &masterNs) const {
    if (!m_offsetValid.load())
        return false;
    masterNs = localNs - m_offsetNs.load();
    return true;
}

int64_t ClusterClock::offsetNs() const {
    return m_offsetValid.load() ? m_offsetNs.load() : 0;
}

uint16_t ClusterClock::masterAudioPort() const {
    return m_audioPort.load();
}

void ClusterClock::onSwap() {
    const uint64_t n = m_swapCount.load() + 1;
    SwapEntry &entry = m_swaps[n % kSwapHistory];
    entry.ns.store(steadyNowNs());
    entry.index.store(n);
    m_swapCount.store(n);
}

uint64_t ClusterClock::swapCount() const {
    return m_swapCount.load();
}

bool ClusterClock::swapTimeNs(uint64_t n, int64_t &ns) const {
    const SwapEntry &entry = m_swaps[n % kSwapHistory];
    if (n == 0 || entry.index.load() != n)
        return false;
    ns = entry.ns.load();
    return true;
}

} // namespace nodeaudio
