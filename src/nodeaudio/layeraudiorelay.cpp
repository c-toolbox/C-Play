/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "layeraudiorelay.h"
#include "utils/guardedthread.h"

#include "clusterclock.h"
#include "nodeaudioplayer.h"
#include "nodeaudioreceiver.h"

#include <client.h>
#include <layers/baselayer.h>
#include <sgct/log.h>
#include <QTemporaryDir>
#include <QUuid>

#include <algorithm>
#include <array>
#include <cstring>
#include <format>
#include <ranges>
#include <thread>

#ifdef _WIN32
#include <deque>
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace nodeaudio {

namespace {
constexpr int kRate = 48000;
constexpr int kChannels = 2;
constexpr size_t kFrameBytes = kChannels * sizeof(int16_t);
constexpr size_t kMaxFrames = kRate / 5;
constexpr int64_t kLeadNs = 60'000'000;
// Layer packets have their own length prefix. The optional trailer uses the node audio
// timing header with a distinct magic for interleaved stereo S16 instead of UDP float32.
constexpr uint32_t kLayerMagic = 0x414C5043; // "CPLA"
} // namespace

// libmpv has no audio callback. Its PCM output writes to a private, local pipe. Always
// drain it independently of rendering, including during seeks and mpv shutdown.
class LayerAudioRelay::Pipe {
public:
    ~Pipe() {
        if (m_reader.joinable()) {
            m_reader.request_stop();
            m_reader.join();
        }
#ifdef _WIN32
        for (const HANDLE handle : m_handles)
            CloseHandle(handle);
#else
        if (m_fd >= 0)
            ::close(m_fd);
#endif
    }

    bool start(LayerAudioRelay &relay) {
#ifdef _WIN32
        name = R"(\\.\pipe\cplay-)" + QUuid::createUuid().toString(QUuid::WithoutBraces).toStdString();
        const HANDLE first = createInstance(FILE_FLAG_FIRST_PIPE_INSTANCE);
        if (first == INVALID_HANDLE_VALUE)
            return false;
        m_handles.push_back(first);
#else
        if (!m_dir.isValid())
            return false;
        name = m_dir.filePath(QStringLiteral("audio")).toStdString();
        if (::mkfifo(name.c_str(), 0600) != 0)
            return false;
        // Hold both ends so opening mpv's writer can't block and EOF doesn't close the reader.
        m_fd = ::open(name.c_str(), O_RDWR | O_NONBLOCK | O_CLOEXEC);
        if (m_fd < 0)
            return false;
#endif
        m_reader = std::jthread(guardedThread("layer audio", [this, &relay](std::stop_token stop) {
            std::array<std::byte, 32768> buf;
            while (!stop.stop_requested()) {
                const size_t n = readBytes(buf.data(), buf.size());
                if (n == 0) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(relay.active() ? 2 : 20));
                    continue;
                }
                std::lock_guard lock(relay.m_mutex);
                if (!relay.active())
                    continue;
                // Start the clock when mpv writes, even if cluster sync is suspended.
                // A late first sync then skips old audio instead of playing it on a delay.
                if (!relay.m_startNs)
                    relay.startTimeline(steadyNowNs());
                auto &pcm = relay.m_pcm;
                if (relay.m_read >= kRate * kFrameBytes) {
                    pcm.erase(pcm.begin(), pcm.begin() + relay.m_read);
                    relay.m_read = 0;
                }
                pcm.insert(pcm.end(), buf.begin(), buf.begin() + n);
                // Bound memory if sync stops or an untimed output runs ahead of video.
                constexpr size_t limit = 3 * kRate * kFrameBytes;
                if (pcm.size() - relay.m_read > limit)
                    relay.m_read = (pcm.size() - limit) / kFrameBytes * kFrameBytes;
            }
        }));
        return true;
    }

    std::string name;

private:
    std::jthread m_reader;
#ifdef _WIN32
    // Oldest first. mpv can open its output again before the reader has drained and
    // released the previous connection, so the last instance is kept listening: with
    // none free, ao_pcm's open fails with ERROR_PIPE_BUSY and mpv plays no audio.
    std::deque<HANDLE> m_handles;

    HANDLE createInstance(DWORD flags) const {
        const HANDLE handle = CreateNamedPipeA(name.c_str(), PIPE_ACCESS_INBOUND | flags,
                                               PIPE_TYPE_BYTE | PIPE_NOWAIT | PIPE_REJECT_REMOTE_CLIENTS,
                                               PIPE_UNLIMITED_INSTANCES, 0, 131072, 0, nullptr);
        if (handle != INVALID_HANDLE_VALUE)
            ConnectNamedPipe(handle, nullptr);
        return handle;
    }

    // In nonblocking mode, ConnectNamedPipe reports whether a writer has opened the instance.
    static bool hasWriter(HANDLE handle) {
        if (ConnectNamedPipe(handle, nullptr))
            return false;
        const DWORD error = GetLastError();
        return error == ERROR_PIPE_CONNECTED || error == ERROR_NO_DATA;
    }

    size_t readBytes(std::byte *buf, size_t size) {
        if (hasWriter(m_handles.back())) {
            const HANDLE spare = createInstance(0);
            if (spare != INVALID_HANDLE_VALUE)
                m_handles.push_back(spare);
        }
        for (;;) {
            DWORD n = 0;
            if (ReadFile(m_handles.front(), buf, static_cast<DWORD>(size), &n, nullptr))
                return n;
            if (GetLastError() != ERROR_BROKEN_PIPE)
                return 0;
            // That writer is closed and drained. A newer one is on the next instance.
            if (m_handles.size() == 1) {
                DisconnectNamedPipe(m_handles.front());
                ConnectNamedPipe(m_handles.front(), nullptr);
                return 0;
            }
            CloseHandle(m_handles.front());
            m_handles.pop_front();
        }
    }
#else
    QTemporaryDir m_dir;
    int m_fd = -1;
    size_t readBytes(std::byte *buf, size_t size) {
        const auto n = ::read(m_fd, buf, size);
        return n > 0 ? static_cast<size_t>(n) : 0;
    }
#endif
};

LayerAudioRelay::LayerAudioRelay() = default;
LayerAudioRelay::~LayerAudioRelay() {
    shutdown();
}

void LayerAudioRelay::shutdown() {
    m_requested = false;
    m_active = false;
    m_pipe.reset();
    m_savedOptions.clear();
    reset();
}

void LayerAudioRelay::configure(mpv_handle *handle, bool enabled) {
    m_requested = enabled;
    if (enabled && !m_pipe) {
        auto pipe = std::make_unique<Pipe>();
        if (!pipe->start(*this)) {
            sgct::Log::Error("Could not open the audio pipe for node streaming");
            return;
        }
        m_pipe = std::move(pipe);
    }
    if (enabled) {
        const std::pair<const char *, const char *> options[] = {
            {"ao-pcm-file", m_pipe->name.c_str()}, {"ao-pcm-waveheader", "no"},
            {"audio-format", "s16"}, {"audio-samplerate", "48000"}, {"audio-channels", "stereo"},
            {"audio-device", "auto"}, {"ao", "pcm"}
        };
        bool ok = true;
        for (auto [key, value] : options) {
            if (!active()) {
                char *previous = mpv_get_property_string(handle, key);
                // mpv prints an unspecified audio-format as "no" but rejects that
                // value on input. Keep S16 in that case until the player closes.
                if (std::strcmp(key, "audio-format") != 0 || (previous && std::strcmp(previous, "no") != 0))
                    m_savedOptions.emplace_back(key, previous ? previous : "");
                mpv_free(previous);
            }
            if (mpv_set_property_string(handle, key, value) < 0) {
                sgct::Log::Error(std::format("Could not set mpv {} for node audio streaming", key));
                ok = false;
                break;
            }
        }
        if (ok) {
            m_active = true;
            return;
        }
    }
    m_active = false;
    // Changing the audio device can reopen the output immediately. Restore
    // the driver first, while the PCM pipe name is still valid.
    for (const auto &[key, value] : std::views::reverse(m_savedOptions))
        mpv_set_property_string(handle, key.c_str(), value.c_str());
    m_savedOptions.clear();
    reset();
}

void LayerAudioRelay::reset() {
    std::lock_guard lock(m_mutex);
    m_pcm.clear();
    m_read = 0;
    m_startNs = 0;
    m_buffering = false;
    m_stopPending = true;
}

void LayerAudioRelay::setBuffering(bool buffering) {
    std::lock_guard lock(m_mutex);
    m_buffering = buffering;
}

void LayerAudioRelay::startTimeline(int64_t nowNs) {
    m_startNs = nowNs;
    m_sent = 0;
    ++m_session;
}

void LayerAudioRelay::encode(std::vector<std::byte> &data, uint32_t layerId, bool paused, int volume) {
    std::lock_guard lock(m_mutex);
    const int64_t now = steadyNowNs();
    size_t frames = 0;
    if (paused || m_buffering || !active()) {
        // Preserve the unplayed part of mpv's read-ahead on pause. A seek discards it.
        if (m_startNs)
            m_stopPending = true;
        m_startNs = 0;
    } else {
        const size_t available = (m_pcm.size() - m_read) / kFrameBytes;
        if (available) {
            // ao=pcm is untimed. mpv can deliver a second or more on the first frame,
            // then small blocks paced by video. Send at most one short lead ahead.
            if (!m_startNs)
                startTimeline(now); // resuming with samples buffered before the pause
            const auto due = static_cast<uint64_t>((now - m_startNs + kLeadNs) * (kRate / 1000) / 1'000'000);
            if (due > m_sent + kMaxFrames) {
                // A long rendering stall or underrun. Don't replay stale sound in a burst.
                const size_t skip = std::min<size_t>(available, due - m_sent - kLeadNs * kRate / 1'000'000'000);
                m_read += skip * kFrameBytes;
                m_startNs = 0;
                m_stopPending = true;
            } else if (due > m_sent) {
                frames = std::min<size_t>(available, due - m_sent);
            }
        }
    }
    if (!frames && !m_stopPending)
        return;

    PacketHeader header{};
    header.magic = kLayerMagic;
    header.version = kVersion;
    header.layerId = layerId;
    header.sessionId = m_session;
    header.channels = kChannels;
    header.frames = static_cast<uint16_t>(frames);
    header.sampleRate = kRate;
    header.sampleIndex = m_sent;
    header.playAtNs = m_startNs + kLeadNs + static_cast<int64_t>(m_sent * 1'000'000 / (kRate / 1000));
    const size_t offset = data.size();
    data.resize(offset + sizeof(header) + frames * kFrameBytes);
    std::memcpy(data.data() + offset, &header, sizeof(header));
    m_stopPending = false;
    if (!frames)
        return;

    // Apply mpv's cubic volume curve here, after read-ahead, so fades and mute take
    // effect on the next transmitted block. mpv itself stays at unity gain.
    const float v = static_cast<float>(std::clamp(volume, 0, 100)) * 0.01f;
    const float gain = v * v * v;
    auto *dest = data.data() + offset + sizeof(header);
    for (size_t i = 0; i < frames * kFrameBytes; i += sizeof(int16_t)) {
        int16_t sample;
        std::memcpy(&sample, m_pcm.data() + m_read + i, sizeof(sample));
        sample = static_cast<int16_t>(sample * gain);
        std::memcpy(dest + i, &sample, sizeof(sample));
    }
    m_read += frames * kFrameBytes;
    m_sent += frames;
}

LayerAudioOutput::LayerAudioOutput(uint32_t layerId)
    : m_stream(std::make_shared<NodeAudioStream>(layerId)) {
}

LayerAudioOutput::~LayerAudioOutput() = default;

void LayerAudioOutput::clear() {
    if (m_samples.empty())
        return;
    m_samples.clear();
    m_stream->clear();
}

void LayerAudioOutput::receive(BaseLayer &layer, const std::vector<std::byte> &data, unsigned int &pos) {
    PacketHeader header;
    if (pos > data.size() || data.size() - pos < sizeof(header))
        return;
    std::memcpy(&header, data.data() + pos, sizeof(header));
    if (header.magic != kLayerMagic || header.version != kVersion || header.layerId != layer.identifier()
        || header.sampleRate != kRate || header.channels != kChannels || header.frames > kMaxFrames
        || header.sampleIndex > INT64_MAX / 2 || data.size() - pos != sizeof(header) + header.frames * kFrameBytes)
        return;
    pos += sizeof(header);
    if (!header.frames) {
        clear();
        return;
    }
    // Reject invalid or stale timestamps before converting to the local steady clock.
    const auto now = steadyNowNs();
    const int64_t offset = layer.isMaster() ? 0 : ClusterClock::instance().offsetNs();
    const int64_t masterNow = now - offset;
    if (header.playAtNs < masterNow - 500'000'000 || header.playAtNs > masterNow + 500'000'000) {
        pos = static_cast<unsigned int>(data.size());
        return;
    }
    header.playAtNs += offset;
    m_samples.resize(header.frames * kChannels);
    for (float &value : m_samples) {
        int16_t sample;
        std::memcpy(&sample, data.data() + pos, sizeof(sample));
        pos += sizeof(sample);
        value = sample / 32768.f;
    }
    m_stream->onPacket(header, m_samples.data(), now, "master");
    if (!m_player)
        m_player = std::make_unique<NodeAudioPlayer>(m_stream);
    m_player->keepAlive(1.f, false, layer.audioMixingEnabled(), layer.audioSpatialSource(), 0, 0);
}

} // namespace nodeaudio
