/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "nodeaudioreceiver.h"
#include "utils/guardedthread.h"
#include "nodeaudiosocket.h"

#include <sgct/log.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <format>

namespace nodeaudio {

namespace {
// Received audio kept per stream: covers the play-out delay plus late packets.
constexpr int64_t kBufferSeconds = 3;
// Silence once nothing arrived for this long.
constexpr int64_t kStreamTimeoutNs = 500'000'000;
// Packets whose play time disagrees with the smoothed schedule by more than this re-anchor it.
constexpr double kReanchorNs = 20'000'000.0;
constexpr double kAnchorSmoothing = 0.02;
// Read position errors above this resync at once; below, the playback rate corrects them.
constexpr double kResyncSeconds = 0.025;
constexpr double kMaxRateCorrection = 0.005;
// Arrival margin minimum over 2..4 s.
constexpr int64_t kMarginWindowNs = 2'000'000'000;
// Automatic delay: grows at once, shrinks by 2 ms per second (through the rate correction).
constexpr double kAutoDelayDecayPerSecondNs = 2'000'000.0;
constexpr double kAutoDelayHysteresisNs = 2'000'000.0;
constexpr int kReceiveTimeoutMs = 200;
constexpr int kReceiveBufferBytes = 1 << 20;
constexpr auto kReopenInterval = std::chrono::seconds(2);
} // namespace

// ---------------------------------------------------------------------------
// NodeAudioStream
// ---------------------------------------------------------------------------

NodeAudioStream::NodeAudioStream(uint32_t layerId)
    : m_layerId(layerId) {
}

void NodeAudioStream::clear() {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_hasData = false;
    m_anchored = false;
    m_playing = false;
}

void NodeAudioStream::resetSession(const PacketHeader &header) {
    m_session = header.sessionId;
    m_rate = static_cast<int>(header.sampleRate);
    m_channels = header.channels;
    m_capacity = static_cast<int64_t>(m_rate) * kBufferSeconds;
    m_ring.assign(static_cast<size_t>(m_capacity) * static_cast<size_t>(m_channels), 0.f);
    m_hasData = false;
    m_writeEnd = 0;
    m_validFrom = 0;
    m_anchored = false;
    m_hasMarginBucket = false;
    m_hasMarginPrevious = false;
    m_autoDelayNs = 0.0;
    m_playing = false;
    m_readPos = 0.0;
}

void NodeAudioStream::onPacket(const PacketHeader &header, const float *samples, int64_t nowNs, const std::string &source) {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (header.sessionId != m_session || static_cast<int>(header.sampleRate) != m_rate || header.channels != m_channels)
        resetSession(header);

    const int64_t first = static_cast<int64_t>(header.sampleIndex);
    const int64_t frames = header.frames;
    const size_t ch = static_cast<size_t>(m_channels);
    if (!m_hasData) {
        m_hasData = true;
        m_writeEnd = first;
        m_validFrom = first;
    }
    if (first + frames <= std::max(m_validFrom, m_writeEnd - m_capacity))
        return; // too old: already overwritten or before a timeline jump
    if (first > m_writeEnd + m_capacity || first + frames < m_validFrom) {
        // The node's timeline jumped: start over from this packet.
        m_writeEnd = first;
        m_validFrom = first;
        m_playing = false;
    }
    // Frames skipped by lost (or not yet arrived) packets play as silence.
    for (int64_t i = m_writeEnd; i < first; ++i)
        std::fill_n(m_ring.begin() + static_cast<std::ptrdiff_t>(static_cast<size_t>(i % m_capacity) * ch), ch, 0.f);
    for (int64_t f = 0; f < frames; ++f) {
        const int64_t index = first + f;
        if (index < m_validFrom || index < m_writeEnd - m_capacity)
            continue;
        std::memcpy(m_ring.data() + static_cast<size_t>(index % m_capacity) * ch, samples + static_cast<size_t>(f) * ch,
                    ch * sizeof(float));
    }
    m_writeEnd = std::max(m_writeEnd, first + frames);

    // Smoothed play schedule.
    const double playAt = static_cast<double>(header.playAtNs);
    if (m_anchored) {
        const double predicted = m_anchorNs + static_cast<double>(first - m_anchorIndex) * 1.0e9 / m_rate;
        if (std::fabs(playAt - predicted) > kReanchorNs) {
            m_anchorNs = playAt;
        } else {
            m_anchorNs = predicted + (playAt - predicted) * kAnchorSmoothing;
        }
        m_anchorIndex = first;
    } else {
        m_anchored = true;
        m_anchorIndex = first;
        m_anchorNs = playAt;
    }

    // How early this packet arrived before its first frame is due.
    const int64_t margin = header.playAtNs - nowNs;
    if (!m_hasMarginBucket || nowNs - m_marginBucketStartNs >= kMarginWindowNs) {
        if (m_hasMarginBucket) {
            m_marginPreviousMin = m_marginBucketMin;
            m_hasMarginPrevious = true;
        }
        m_marginBucketStartNs = nowNs;
        m_marginBucketMin = margin;
        m_hasMarginBucket = true;
    } else {
        m_marginBucketMin = std::min(m_marginBucketMin, margin);
    }

    m_lastPacketNs = nowNs;
    m_source = source;
    m_videoLatencyNs = header.videoLatencyNs;
}

float NodeAudioStream::sampleAt(int64_t index, int channel) const {
    if (index < m_validFrom || index >= m_writeEnd || index < m_writeEnd - m_capacity)
        return 0.f;
    return m_ring[static_cast<size_t>(index % m_capacity) * static_cast<size_t>(m_channels) + static_cast<size_t>(channel)];
}

bool NodeAudioStream::pull(float *out, int channels, size_t frames, int64_t dacNs, int64_t delayNs, int64_t requiredMarginNs) {
    const size_t total = frames * static_cast<size_t>(std::max(channels, 0));
    std::lock_guard<std::mutex> lock(m_mutex);
    const int64_t nowNs = steadyNowNs();
    if (!m_hasData || !m_anchored || channels != m_channels || m_rate <= 0 || nowNs - m_lastPacketNs > kStreamTimeoutNs) {
        std::fill_n(out, total, 0.f);
        m_playing = false;
        return false;
    }

    // Automatic delay for audio that arrives later than its play time (plus the extra delay of the
    // settings) allows. A negative extra delay cannot play audio before it arrived.
    const int64_t minMargin = m_hasMarginPrevious ? std::min(m_marginBucketMin, m_marginPreviousMin) : m_marginBucketMin;
    const double wanted = std::max(0.0, static_cast<double>(requiredMarginNs - (minMargin + delayNs)));
    if (wanted > m_autoDelayNs + kAutoDelayHysteresisNs) {
        m_autoDelayNs = wanted;
    } else if (wanted < m_autoDelayNs) {
        const double decay = kAutoDelayDecayPerSecondNs * static_cast<double>(frames) / m_rate;
        m_autoDelayNs = std::max(wanted, m_autoDelayNs - decay);
    }

    // Frame due when this buffer is heard.
    const double totalDelay = static_cast<double>(delayNs) + m_autoDelayNs;
    const double target = static_cast<double>(m_anchorIndex)
                          + (static_cast<double>(dacNs) - totalDelay - m_anchorNs) * m_rate / 1.0e9;
    if (!m_playing) {
        m_readPos = target;
        m_playing = true;
    }
    double error = m_readPos - target; // > 0: playing ahead of schedule
    if (std::fabs(error) > kResyncSeconds * m_rate) {
        m_readPos = target;
        error = 0.0;
        ++m_resyncs;
    }
    const double step = 1.0 - std::clamp(error / m_rate, -kMaxRateCorrection, kMaxRateCorrection);

    bool any = false;
    for (size_t f = 0; f < frames; ++f) {
        const double pos = m_readPos + static_cast<double>(f) * step;
        const double floorPos = std::floor(pos);
        const int64_t i0 = static_cast<int64_t>(floorPos);
        const float frac = static_cast<float>(pos - floorPos);
        const bool available = i0 >= m_validFrom && i0 + 1 < m_writeEnd && i0 >= m_writeEnd - m_capacity;
        if (!available)
            ++m_missingFrames;
        any = any || available;
        for (int c = 0; c < channels; ++c) {
            const float a = sampleAt(i0, c);
            const float b = sampleAt(i0 + 1, c);
            out[f * static_cast<size_t>(channels) + static_cast<size_t>(c)] = a + (b - a) * frac;
        }
    }
    m_readPos += static_cast<double>(frames) * step;
    return any;
}

bool NodeAudioStream::format(int &sampleRate, int &channels) const {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (!m_hasData || steadyNowNs() - m_lastPacketNs > kStreamTimeoutNs)
        return false;
    sampleRate = m_rate;
    channels = m_channels;
    return true;
}

NodeAudioStream::Status NodeAudioStream::status() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    Status s;
    s.receiving = m_hasData && steadyNowNs() - m_lastPacketNs <= kStreamTimeoutNs;
    s.sampleRate = m_rate;
    s.channels = m_channels;
    s.source = m_source;
    s.videoLatencyMs = static_cast<double>(m_videoLatencyNs) / 1.0e6;
    s.autoDelayMs = m_autoDelayNs / 1.0e6;
    s.missingFrames = m_missingFrames;
    s.resyncs = m_resyncs;
    return s;
}

// ---------------------------------------------------------------------------
// NodeAudioReceiver
// ---------------------------------------------------------------------------

NodeAudioReceiver &NodeAudioReceiver::instance() {
    static NodeAudioReceiver receiver;
    return receiver;
}

NodeAudioReceiver::~NodeAudioReceiver() {
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_stop = true;
    }
    m_cv.notify_all();
    if (m_thread.joinable())
        m_thread.join();
}

std::shared_ptr<NodeAudioStream> NodeAudioReceiver::subscribe(uint32_t layerId) {
    std::shared_ptr<NodeAudioStream> stream;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        stream = m_streams[layerId].lock();
        if (!stream) {
            stream = std::make_shared<NodeAudioStream>(layerId);
            m_streams[layerId] = stream;
        }
        if (!m_thread.joinable())
            m_thread = std::thread(guardedThread("node audio receiver", [this] { run(); }));
    }
    m_cv.notify_all();
    return stream;
}

void NodeAudioReceiver::setPort(uint16_t port) {
    m_port.store(port == 0 ? kDefaultPort : port);
}

std::string NodeAudioReceiver::lastError() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_lastError;
}

bool NodeAudioReceiver::hasSubscribers() {
    // Caller holds m_mutex.
    for (auto it = m_streams.begin(); it != m_streams.end();) {
        if (it->second.expired())
            it = m_streams.erase(it);
        else
            ++it;
    }
    return !m_streams.empty();
}

void NodeAudioReceiver::run() {
    UdpSocket socket;
    uint16_t openPort = 0;
    auto lastOpenAttempt = std::chrono::steady_clock::time_point{};
    alignas(16) std::array<std::byte, 65536> buffer{};
    std::string source;

    for (;;) {
        {
            std::unique_lock<std::mutex> lock(m_mutex);
            if (m_stop)
                break;
            if (!hasSubscribers()) {
                // Free the port while no layer plays audio from a node.
                if (socket.isOpen()) {
                    socket.close();
                    sgct::Log::Info(std::format("Audio to master: stopped receiving on UDP port {}", openPort));
                }
                m_cv.wait(lock, [this] { return m_stop || hasSubscribers(); });
                if (m_stop)
                    break;
            }
        }

        const uint16_t port = m_port.load();
        if (!socket.isOpen() || port != openPort) {
            const auto now = std::chrono::steady_clock::now();
            if (socket.isOpen() || now - lastOpenAttempt >= kReopenInterval) {
                lastOpenAttempt = now;
                if (socket.openReceiver(port, kReceiveBufferBytes, kReceiveTimeoutMs)) {
                    openPort = port;
                    sgct::Log::Info(std::format("Audio to master: receiving node audio on UDP port {}", port));
                    std::lock_guard<std::mutex> lock(m_mutex);
                    m_lastError.clear();
                } else {
                    std::lock_guard<std::mutex> lock(m_mutex);
                    if (m_lastError != socket.lastError())
                        sgct::Log::Warning("Audio to master: " + socket.lastError());
                    m_lastError = socket.lastError();
                }
            }
            if (!socket.isOpen()) {
                std::unique_lock<std::mutex> lock(m_mutex);
                m_cv.wait_for(lock, std::chrono::milliseconds(kReceiveTimeoutMs), [this] { return m_stop; });
                continue;
            }
        }

        const int received = socket.receive(buffer.data(), buffer.size(), &source);
        if (received <= 0) {
            if (received < 0) {
                socket.close(); // reopened on the next iteration
                std::unique_lock<std::mutex> lock(m_mutex);
                m_cv.wait_for(lock, std::chrono::milliseconds(kReceiveTimeoutMs), [this] { return m_stop; });
            }
            continue;
        }
        const int64_t nowNs = steadyNowNs();
        if (static_cast<size_t>(received) < sizeof(PacketHeader))
            continue;
        PacketHeader header{};
        std::memcpy(&header, buffer.data(), sizeof(header));
        if (header.magic != kMagic || header.version != kVersion || header.channels == 0 || header.channels > kMaxChannels
            || header.frames == 0 || header.sampleRate < 8000 || header.sampleRate > 384000
            || header.sampleIndex > INT64_MAX / 2)
            continue;
        const size_t payload = static_cast<size_t>(header.frames) * header.channels * sizeof(float);
        if (static_cast<size_t>(received) != sizeof(PacketHeader) + payload)
            continue;

        std::shared_ptr<NodeAudioStream> stream;
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            const auto it = m_streams.find(header.layerId);
            if (it != m_streams.end())
                stream = it->second.lock();
        }
        if (!stream)
            continue;
        // The payload follows the 48 byte header, so it is float aligned within the buffer.
        stream->onPacket(header, reinterpret_cast<const float *>(buffer.data() + sizeof(PacketHeader)), nowNs, source);
    }
    socket.close();
}

} // namespace nodeaudio
