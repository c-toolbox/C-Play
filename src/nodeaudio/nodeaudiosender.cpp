/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "nodeaudiosender.h"
#include "utils/guardedthread.h"
#include "clusterclock.h"
#include "nodeaudioprotocol.h"
#include "nodeaudiosocket.h"

#include <sgct/log.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <format>
#include <random>
#include <utility>

namespace nodeaudio {

namespace {
// Used until the first video frame was measured (about two frames at 60 Hz plus display).
constexpr int64_t kDefaultVideoLatencyNs = 40'000'000;
constexpr int64_t kMaxVideoLatencyNs = 2'000'000'000;
constexpr double kLatencySmoothing = 0.05;
// The timeline minimum covers 2..4 s of deliveries.
constexpr int64_t kTimelineWindowNs = 2'000'000'000;
// A block delivered this much later than the timeline predicts means samples were lost (driver
// hiccup, restart): start over instead of waiting for the window to forget the old fit.
constexpr int64_t kTimelineJumpNs = 100'000'000;
constexpr size_t kMaxMeasurements = 1024;
constexpr auto kReopenInterval = std::chrono::seconds(2);

uint32_t newSessionId() {
    static std::mt19937 rng{std::random_device{}() ^ static_cast<uint32_t>(steadyNowNs())};
    static std::mutex rngMutex;
    std::lock_guard<std::mutex> lock(rngMutex);
    uint32_t id = 0;
    while (id == 0)
        id = rng();
    return id;
}

int64_t indexToNs(uint64_t index, int rate) {
    return static_cast<int64_t>(std::llround(static_cast<double>(index) * 1.0e9 / static_cast<double>(rate)));
}
} // namespace

void NodeAudioSender::Timeline::add(const Measurement &m, int rate) {
    const int64_t base = m.deliveryNs - indexToNs(m.endIndex, rate);
    if (!valid || base > baseNs + kTimelineJumpNs) {
        valid = true;
        baseNs = base;
        bucketStartNs = m.deliveryNs;
        bucketMin = base;
        hasPrevious = false;
        return;
    }
    if (m.deliveryNs - bucketStartNs >= kTimelineWindowNs) {
        previousMin = bucketMin;
        hasPrevious = true;
        bucketStartNs = m.deliveryNs;
        bucketMin = base;
    } else {
        bucketMin = std::min(bucketMin, base);
    }
    baseNs = hasPrevious ? std::min(bucketMin, previousMin) : bucketMin;
}

NodeAudioSender::NodeAudioSender(uint32_t layerId, std::string masterHost)
    : m_layerId(layerId), m_masterHost(std::move(masterHost)), m_videoLatencyNs(kDefaultVideoLatencyNs) {
    m_thread = std::thread(guardedThread("node audio sender", [this] { run(); }));
}

NodeAudioSender::~NodeAudioSender() {
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_stop = true;
    }
    m_cv.notify_all();
    if (m_thread.joinable())
        m_thread.join();
}

void NodeAudioSender::push(const float *interleaved, size_t frames, int channels, int sampleRate, int64_t deliveryNs) {
    if (!interleaved || frames == 0 || channels <= 0 || channels > kMaxChannels || sampleRate <= 0)
        return;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (channels != m_channels || sampleRate != m_rate) {
            m_channels = channels;
            m_rate = sampleRate;
            m_session = newSessionId();
            m_nextIndex = 0;
            m_pendingStartIndex = 0;
            m_pending.clear();
            m_measurements.clear();
            m_timelineReset = true;
        }
        const size_t ch = static_cast<size_t>(channels);
        m_pending.insert(m_pending.end(), interleaved, interleaved + frames * ch);
        m_nextIndex += frames;
        // The sender thread fell behind by more than a second: drop the oldest samples.
        const size_t limit = static_cast<size_t>(sampleRate) * ch;
        if (m_pending.size() > limit) {
            const size_t drop = (m_pending.size() - limit) / ch;
            m_pending.erase(m_pending.begin(), m_pending.begin() + static_cast<std::ptrdiff_t>(drop * ch));
            m_pendingStartIndex += drop;
        }
        if (m_measurements.size() >= kMaxMeasurements)
            m_measurements.erase(m_measurements.begin());
        m_measurements.push_back({m_nextIndex, deliveryNs});
    }
    m_cv.notify_one();
}

void NodeAudioSender::noteVideoFrame(int64_t arrivalNs, bool newFrame) {
    const ClusterClock &clock = ClusterClock::instance();
    const uint64_t swaps = clock.swapCount();
    if (m_frameNoted && swaps > m_frameSwap) {
        // The frame noted while swapCount() was m_frameSwap became visible at the next swap.
        int64_t swapNs = 0;
        if (clock.swapTimeNs(m_frameSwap + 1, swapNs)) {
            const int64_t latency = swapNs - m_frameArrivalNs;
            if (latency > 0 && latency < kMaxVideoLatencyNs) {
                int64_t current = m_videoLatencyNs.load();
                if (!m_latencyMeasured) {
                    current = latency;
                    m_latencyMeasured = true;
                } else {
                    current += static_cast<int64_t>(static_cast<double>(latency - current) * kLatencySmoothing);
                }
                m_videoLatencyNs.store(current);
            }
        }
        m_frameNoted = false;
    }
    if (newFrame && arrivalNs > 0) {
        m_frameNoted = true;
        m_frameArrivalNs = arrivalNs;
        m_frameSwap = swaps;
    }
}

void NodeAudioSender::run() {
    UdpSocket socket;
    uint16_t openPort = 0;
    auto lastOpenAttempt = std::chrono::steady_clock::time_point{};
    std::string lastError;
    bool loggedNoClock = false;

    Timeline timeline;
    std::vector<float> batch;
    std::vector<Measurement> measurements;

    for (;;) {
        uint64_t startIndex = 0;
        int channels = 0;
        int rate = 0;
        uint32_t session = 0;
        bool reset = false;
        batch.clear();
        {
            std::unique_lock<std::mutex> lock(m_mutex);
            m_cv.wait_for(lock, std::chrono::milliseconds(100), [this] { return m_stop || !m_pending.empty(); });
            if (m_stop)
                break;
            batch.swap(m_pending);
            m_pending.clear();
            measurements.swap(m_measurements);
            m_measurements.clear();
            startIndex = m_pendingStartIndex;
            m_pendingStartIndex = m_nextIndex;
            channels = m_channels;
            rate = m_rate;
            session = m_session;
            reset = std::exchange(m_timelineReset, false);
        }
        if (reset)
            timeline.reset();
        for (const Measurement &m : measurements)
            timeline.add(m, rate);
        measurements.clear();
        if (batch.empty() || channels <= 0 || rate <= 0 || !timeline.valid)
            continue;

        // (Re)open the socket when the master's port is known or changed.
        const uint16_t port = ClusterClock::instance().masterAudioPort();
        if (port == 0 || m_masterHost.empty())
            continue;
        if (!socket.isOpen() || port != openPort) {
            const auto now = std::chrono::steady_clock::now();
            if (socket.isOpen() || now - lastOpenAttempt >= kReopenInterval) {
                lastOpenAttempt = now;
                if (socket.openSender(m_masterHost, port)) {
                    openPort = port;
                    lastError.clear();
                    sgct::Log::Info(std::format("Audio to master: layer {} sends to {}:{}", m_layerId, m_masterHost, port));
                } else if (socket.lastError() != lastError) {
                    lastError = socket.lastError();
                    sgct::Log::Warning(std::format("Audio to master: layer {}: {}", m_layerId, lastError));
                }
            }
            if (!socket.isOpen())
                continue;
        }

        const int64_t latency = m_videoLatencyNs.load();
        const size_t ch = static_cast<size_t>(channels);
        const size_t frames = batch.size() / ch;
        const size_t perPacket = static_cast<size_t>(maxFramesPerPacket(channels));
        PacketHeader header{};
        header.magic = kMagic;
        header.version = kVersion;
        header.channels = static_cast<uint8_t>(channels);
        header.layerId = m_layerId;
        header.sessionId = session;
        header.sampleRate = static_cast<uint32_t>(rate);
        header.videoLatencyNs = latency;
        for (size_t offset = 0; offset < frames; offset += perPacket) {
            const size_t n = std::min(perPacket, frames - offset);
            const uint64_t index = startIndex + offset;
            const int64_t playLocalNs = timeline.baseNs + indexToNs(index, rate) + latency;
            int64_t playMasterNs = 0;
            if (!ClusterClock::instance().toMasterNs(playLocalNs, playMasterNs)) {
                if (!loggedNoClock) {
                    sgct::Log::Warning("Audio to master: no clock reference from the master yet - audio is not sent");
                    loggedNoClock = true;
                }
                break;
            }
            header.frames = static_cast<uint16_t>(n);
            header.sampleIndex = index;
            header.playAtNs = playMasterNs;
            if (!socket.send(&header, sizeof(header), batch.data() + offset * ch, n * ch * sizeof(float))
                && socket.lastError() != lastError) {
                lastError = socket.lastError();
                sgct::Log::Warning(std::format("Audio to master: layer {}: {}", m_layerId, lastError));
            }
        }
    }
}

} // namespace nodeaudio
