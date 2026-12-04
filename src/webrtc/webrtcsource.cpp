/*
 * SPDX-FileCopyrightText: 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "webrtc/webrtcsource.h"

#include "webrtc/opusaudiodepacketizer.h"

#include <QCoreApplication>
#include <QHostAddress>
#include <QMetaObject>
#include <QRegularExpression>
#include <QStringList>
#include <QTimer>

#include <rtc/rtc.hpp>
#include <sgct/log.h>

#include <algorithm>
#include <map>
#include <string>
#include <vector>

using namespace Qt::Literals::StringLiterals;

namespace {

constexpr int kVideoPayloadTypeH264 = 106;
constexpr int kVideoPayloadTypeH265 = 103;
constexpr int kAudioPayloadTypeOpus = 111;
constexpr auto kKeyframeRequestInterval = std::chrono::milliseconds(500);
// The offer is posted once ICE gathering completes (no trickle). Host candidates take
// milliseconds; a STUN server that cannot be reached (an offline cluster, a firewall) would
// hold the offer for seconds, so after this long it is posted with the candidates so far.
constexpr int kIceGatheringTimeoutMs = 1000;

/// Public STUN servers used when the WHEP endpoint advertises no ICE servers but lives on the
/// Internet, e.g. a VDO.Ninja caller publishing through https://whep.vdo.ninja (&whepout): the
/// browser is behind its own NAT, so C-Play needs a server-reflexive candidate as well.
const char *const kFallbackStunServers[] = {
    "stun:stun.l.google.com:19302",
    "stun:stun.cloudflare.com:3478",
};

/// True for endpoints on the local network (MediaMTX in the same LAN), where host candidates
/// are enough and a STUN lookup would only delay the non-trickle ICE gathering.
bool isLocalEndpoint(const QUrl &url)
{
    const QString host = url.host().toLower();
    if (host.isEmpty() || host == u"localhost"_s || host.endsWith(u".local"_s)
        || host.endsWith(u".lan"_s) || !host.contains(u'.')) {
        return true;
    }
    const QHostAddress address(host);
    if (address.isNull()) {
        return false; // a public DNS name
    }
    return address.isLoopback() || address.isPrivateUse() || address.isLinkLocal()
           || address.isSiteLocal() || address.isUniqueLocalUnicast();
}

const char *stateName(WebRtcStreamState state)
{
    switch (state) {
    case WebRtcStreamState::Idle: return "Idle";
    case WebRtcStreamState::Connecting: return "Connecting";
    case WebRtcStreamState::Running: return "Running";
    case WebRtcStreamState::Failed: return "Failed";
    case WebRtcStreamState::Stopping: return "Stopping";
    }
    return "Unknown";
}

/// MediaMTX answers with exactly one video codec; find out which so the right
/// depacketizer can be installed before media starts flowing.
WebRtcVideoCodec videoCodecFromAnswer(const QString &sdp)
{
    static const QRegularExpression rtpMap(
        uR"(^a=rtpmap:(\d+)\s+([A-Za-z0-9]+)/(\d+))"_s,
        QRegularExpression::MultilineOption);

    auto it = rtpMap.globalMatch(sdp);
    while (it.hasNext()) {
        const QRegularExpressionMatch match = it.next();
        const QString encoding = match.captured(2).toUpper();
        if (encoding == u"H264"_s) {
            return WebRtcVideoCodec::H264;
        }
        if (encoding == u"H265"_s || encoding == u"HEVC"_s) {
            return WebRtcVideoCodec::H265;
        }
    }
    return WebRtcVideoCodec::Unknown;
}

/// Audio is optional in a WHEP stream: servers without it answer with no m=audio line
/// (or one on port 0). Only then do we wire up the audio track.
bool hasActiveAudioInAnswer(const QString &sdp)
{
    static const QRegularExpression audioLine(
        uR"(^m=audio\s+(\d+))"_s,
        QRegularExpression::MultilineOption);

    auto it = audioLine.globalMatch(sdp);
    while (it.hasNext()) {
        if (it.next().captured(1).toInt() != 0) {
            return true;
        }
    }
    return false;
}

/// True when the answer accepts generic NACK (RFC 4585 "a=rtcp-fb:<pt> nack", no parameter) for
/// the negotiated video codec. A sender that did not agree to it keeps no retransmission buffer.
bool answerAcceptsNack(const QString &sdp, WebRtcVideoCodec codec)
{
    static const QRegularExpression rtpMap(
        uR"(^a=rtpmap:(\d+)\s+([A-Za-z0-9]+)/)"_s,
        QRegularExpression::MultilineOption);
    static const QRegularExpression nackLine(
        uR"(^a=rtcp-fb:(\d+|\*)\s+nack\s*$)"_s,
        QRegularExpression::MultilineOption);

    QStringList payloadTypes;
    auto maps = rtpMap.globalMatch(sdp);
    while (maps.hasNext()) {
        const QRegularExpressionMatch match = maps.next();
        const QString encoding = match.captured(2).toUpper();
        const bool isCodec = codec == WebRtcVideoCodec::H265
                                 ? (encoding == u"H265"_s || encoding == u"HEVC"_s)
                                 : encoding == u"H264"_s;
        if (isCodec) {
            payloadTypes.append(match.captured(1));
        }
    }

    auto lines = nackLine.globalMatch(sdp);
    while (lines.hasNext()) {
        const QString payloadType = lines.next().captured(1);
        if (payloadType == u"*"_s || payloadTypes.contains(payloadType)) {
            return true;
        }
    }
    return false;
}

} // namespace

/// Recovers lost video RTP packets before they reach the depacketizer.
///
/// libdatachannel's depacketizers emit a frame when its marker bit (or the next timestamp)
/// arrives and know nothing about sequence gaps: a lost packet becomes a damaged picture, and a
/// retransmission arriving after its frame was emitted would split the following frame instead.
/// This handler therefore runs first in the track's incoming chain and releases packets in
/// sequence order, per SSRC. Behind a gap it holds the packets that follow and sends RTCP NACKs
/// (RFC 4585 generic NACK) for the missing ones, repeated a few times at an interval derived from
/// the measured retransmission round trip; once the gap is filled everything is released at
/// once. If the retransmissions do not come in time it gives up on the gap, releases what it
/// has and asks for a keyframe, since the decoder's pictures stay damaged until the next one.
///
/// Without NACK in the answer, or once the sender has shown it does not retransmit, a gap is only
/// held for a short reordering window before the keyframe request. Not on the hot path otherwise:
/// in-order packets pass straight through.
///
/// libdatachannel has no timers for media handlers, so deadlines are checked whenever a packet
/// arrives (including RTCP, at least once a second from the sender reports).
class WebRtcRtpLossRecovery final : public rtc::MediaHandler
{
public:
    using Clock = std::chrono::steady_clock;
    using KeyframeRequest = std::function<void()>;

    WebRtcRtpLossRecovery(bool nackNegotiated, KeyframeRequest requestKeyframe)
        : m_nack(nackNegotiated)
        , m_requestKeyframe(std::move(requestKeyframe))
    {
    }

    void incoming(rtc::message_vector &messages, const rtc::message_callback &send) override;

    /// Drops the keyframe callback. Once this returns, no call of it is running or will start.
    void detach()
    {
        std::lock_guard<std::mutex> lock(m_callbackMutex);
        m_requestKeyframe = nullptr;
    }

private:
    // A missing packet is first NACKed once this many newer packets arrived after the gap was
    // seen, or after this long: plain reordering must not be mistaken for loss (and would also
    // spoil the round-trip estimate).
    static constexpr std::uint64_t kNackReorderPackets = 2;
    static constexpr auto kNackReorderDelay = std::chrono::milliseconds(3);
    static constexpr int kMaxNacksPerPacket = 3;
    static constexpr auto kMinNackSpacing = std::chrono::milliseconds(5); // between NACK packets
    static constexpr auto kMinRetryInterval = std::chrono::milliseconds(15);
    static constexpr auto kMaxRetryInterval = std::chrono::milliseconds(150);
    static constexpr auto kInitialRtt = std::chrono::milliseconds(50);
    // Longest a gap holds back the packets behind it. Freezes the picture for at most this long
    // (the playout clock skips the late frames afterwards) instead of smearing it until a keyframe.
    static constexpr auto kMaxHold = std::chrono::milliseconds(250);
    // Hold time of a gap when nothing will be retransmitted: only waits for reordered packets.
    static constexpr auto kReorderWindow = std::chrono::milliseconds(20);
    // A bigger gap is an outage or a burst; asking for it would only add load: keyframe instead.
    static constexpr std::size_t kMaxMissing = 256;
    static constexpr std::size_t kMaxHeld = 2048;
    // This many older-than-released packets in a row means the sender restarted its sequence
    // (a single one is just a late duplicate, however old).
    static constexpr int kMaxConsecutiveLate = 32;
    // Gaps given up after NACKs without a single retransmission ever arriving: the sender
    // advertised NACK but does not answer it, so stop holding packets for it.
    static constexpr int kUnansweredGiveUpsToDisable = 5;
    static constexpr auto kStreamIdle = std::chrono::seconds(2);
    static constexpr auto kStatsInterval = std::chrono::seconds(10);

    struct Missing {
        Clock::time_point detected;
        std::uint64_t receivedAtDetection = 0; // Stream::received when the gap was seen
        Clock::time_point lastNack;
        int nacks = 0;
    };

    struct Stream {
        std::int64_t next = 0;    // extended sequence number of the next packet to release
        std::int64_t highest = 0; // highest extended sequence number received
        std::uint64_t received = 0;
        int consecutiveLate = 0;
        Clock::time_point lastPacket;
        std::map<std::int64_t, rtc::message_ptr> held; // received, waiting behind a gap
        std::map<std::int64_t, Missing> missing;       // the rest of [next, highest]
    };

    struct Counters {
        std::uint64_t missing = 0;   // sequence numbers found missing
        std::uint64_t recovered = 0; // ... that arrived after a NACK
        std::uint64_t reordered = 0; // ... that arrived before one
        std::uint64_t gaveUp = 0;    // ... released as lost
        std::uint64_t late = 0;      // duplicates and packets after their gap was given up
        std::uint64_t nacks = 0;     // sequence numbers requested (retries included)

        bool any() const { return missing || late; }
    };

    void onPacket(std::uint32_t ssrc, rtc::message_ptr message, std::uint16_t seq, Clock::time_point now);
    void releaseReady(Stream &stream);
    void giveUpOldest(Stream &stream);
    void giveUpAll(Stream &stream);
    void expire(Stream &stream, Clock::time_point now);
    void collectNacks(std::uint32_t ssrc, Stream &stream, Clock::time_point now,
                      rtc::message_vector &nacks);
    Clock::duration retryInterval() const
    {
        return std::clamp<Clock::duration>(2 * m_rtt, kMinRetryInterval, kMaxRetryInterval);
    }
    void logStats(Clock::time_point now);

    std::mutex m_mutex; // incoming() may run on any of libdatachannel's threads
    std::map<std::uint32_t, Stream> m_streams;
    rtc::message_vector m_out; // released packets of the current call (reused buffer)
    bool m_nack;
    bool m_keyframeNeeded = false;
    Clock::duration m_rtt = kInitialRtt; // smoothed NACK -> retransmission time
    Clock::time_point m_lastNackSent;
    std::uint64_t m_totalRecovered = 0;
    int m_unansweredGiveUps = 0;
    Counters m_counters;
    Clock::time_point m_statsStart = Clock::now();

    std::mutex m_callbackMutex; // held while m_requestKeyframe runs, see detach()
    KeyframeRequest m_requestKeyframe;
};

void WebRtcRtpLossRecovery::incoming(rtc::message_vector &messages, const rtc::message_callback &send)
{
    const auto now = Clock::now();
    rtc::message_vector nacks;
    bool keyframeNeeded = false;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_out.clear();
        for (auto &message : messages) {
            // RTCP and anything that is not RTP pass untouched; later handlers sort them out.
            if (!message || message->type != rtc::Message::Binary || message->size() < sizeof(rtc::RtpHeader)) {
                m_out.push_back(std::move(message));
                continue;
            }
            const auto *header = reinterpret_cast<const rtc::RtpHeader *>(message->data());
            if (header->version() != 2) {
                m_out.push_back(std::move(message));
                continue;
            }
            const std::uint32_t ssrc = header->ssrc();
            const std::uint16_t seq = header->seqNumber();
            onPacket(ssrc, std::move(message), seq, now);
        }

        for (auto it = m_streams.begin(); it != m_streams.end();) {
            Stream &stream = it->second;
            if (now - stream.lastPacket > kStreamIdle) {
                giveUpAll(stream); // the sender moved on (new SSRC) or stopped
                it = m_streams.erase(it);
                continue;
            }
            expire(stream, now);
            if (m_nack) {
                collectNacks(it->first, stream, now, nacks);
            }
            ++it;
        }

        logStats(now);
        keyframeNeeded = std::exchange(m_keyframeNeeded, false);
        messages.swap(m_out);
    }

    for (auto &nack : nacks) {
        try {
            send(std::move(nack));
        } catch (const std::exception &) {
            // The track closed meanwhile; nothing left to recover.
        }
    }

    if (keyframeNeeded) {
        std::lock_guard<std::mutex> lock(m_callbackMutex);
        if (m_requestKeyframe) {
            m_requestKeyframe(); // coalesced with every other request by WebRtcSource
        }
    }
}

void WebRtcRtpLossRecovery::onPacket(std::uint32_t ssrc, rtc::message_ptr message, std::uint16_t seq,
                                     Clock::time_point now)
{
    auto [it, isNew] = m_streams.try_emplace(ssrc);
    Stream &stream = it->second;
    if (isNew) {
        stream.next = seq;
        stream.highest = std::int64_t(seq) - 1;
    }
    stream.lastPacket = now;
    ++stream.received;

    // Sequence numbers are 16 bits; extend them around the highest one seen.
    const auto delta = static_cast<std::int16_t>(static_cast<std::uint16_t>(seq - static_cast<std::uint16_t>(stream.highest)));
    std::int64_t ext = stream.highest + delta;

    if (ext < stream.next) {
        if (++stream.consecutiveLate < kMaxConsecutiveLate) {
            ++m_counters.late; // a duplicate, or a retransmission after its gap was given up
            return;
        }
        // The sender restarted its sequence numbers: start over at this packet.
        giveUpAll(stream);
        stream.next = ext;
        stream.highest = ext - 1;
        m_keyframeNeeded = true;
    }
    stream.consecutiveLate = 0;

    if (ext > stream.highest) {
        const std::int64_t gap = ext - stream.highest - 1;
        if (gap > 0) {
            m_counters.missing += static_cast<std::uint64_t>(gap);
            if (stream.missing.size() + static_cast<std::size_t>(gap) > kMaxMissing) {
                // Too many to ask for: release what is held, skip the gap, start from a keyframe.
                giveUpAll(stream);
                m_counters.gaveUp += static_cast<std::uint64_t>(gap);
                stream.next = ext;
                m_keyframeNeeded = true;
            } else {
                for (std::int64_t missingSeq = stream.highest + 1; missingSeq < ext; ++missingSeq) {
                    stream.missing.emplace_hint(stream.missing.end(), missingSeq,
                                                Missing{now, stream.received, {}, 0});
                }
            }
        }
        stream.highest = ext;
    } else {
        // Fills a gap, unless it is a duplicate of a packet already held.
        const auto missing = stream.missing.find(ext);
        if (missing == stream.missing.end()) {
            ++m_counters.late;
            return;
        }
        if (missing->second.nacks > 0) {
            ++m_counters.recovered;
            ++m_totalRecovered;
            if (missing->second.nacks == 1) { // unambiguous sample (Karn)
                const auto sample = std::min<Clock::duration>(now - missing->second.lastNack, std::chrono::seconds(1));
                m_rtt = (7 * m_rtt + sample) / 8;
            }
        } else {
            ++m_counters.reordered;
        }
        stream.missing.erase(missing);
    }

    if (ext == stream.next && stream.held.empty()) {
        m_out.push_back(std::move(message)); // in order: the common case
        ++stream.next;
        return;
    }
    stream.held.emplace(ext, std::move(message));
    releaseReady(stream);
    while (stream.held.size() > kMaxHeld && !stream.missing.empty()) {
        giveUpOldest(stream);
    }
}

void WebRtcRtpLossRecovery::releaseReady(Stream &stream)
{
    // Every sequence number in [next, highest] is either held or missing, so this stops at
    // the first gap still open.
    while (!stream.held.empty() && stream.held.begin()->first <= stream.next) {
        auto first = stream.held.begin();
        if (first->first == stream.next) {
            m_out.push_back(std::move(first->second));
            ++stream.next;
        }
        stream.held.erase(first);
    }
}

void WebRtcRtpLossRecovery::giveUpOldest(Stream &stream)
{
    const auto oldest = stream.missing.begin();
    stream.next = std::max(stream.next, oldest->first + 1);
    stream.missing.erase(oldest);
    ++m_counters.gaveUp;
    m_keyframeNeeded = true;
    releaseReady(stream);
}

void WebRtcRtpLossRecovery::giveUpAll(Stream &stream)
{
    if (!stream.missing.empty()) {
        m_counters.gaveUp += stream.missing.size();
        m_keyframeNeeded = true;
        stream.missing.clear();
    }
    for (auto &[seq, message] : stream.held) {
        m_out.push_back(std::move(message)); // in sequence order, around the holes
    }
    stream.held.clear();
    stream.next = stream.highest + 1;
}

void WebRtcRtpLossRecovery::expire(Stream &stream, Clock::time_point now)
{
    // Gaps are found in sequence order, so the oldest missing packet is the most overdue.
    const auto retry = retryInterval();
    bool gaveUpAfterNacks = false;
    while (!stream.missing.empty()) {
        const Missing &oldest = stream.missing.begin()->second;
        const auto waited = now - oldest.detected;
        const bool expired = m_nack ? waited >= kMaxHold
                                          || (oldest.nacks >= kMaxNacksPerPacket && now - oldest.lastNack >= retry)
                                    : waited >= kReorderWindow;
        if (!expired) {
            break;
        }
        gaveUpAfterNacks = gaveUpAfterNacks || oldest.nacks > 0;
        giveUpOldest(stream);
    }

    if (gaveUpAfterNacks && m_nack && m_totalRecovered == 0
        && ++m_unansweredGiveUps >= kUnansweredGiveUpsToDisable) {
        m_nack = false;
        sgct::Log::Warning("WebRTC: the sender negotiated NACK but never retransmitted a lost packet; "
                           "answering video packet loss with keyframe requests only\n");
    }
}

void WebRtcRtpLossRecovery::collectNacks(std::uint32_t ssrc, Stream &stream, Clock::time_point now,
                                         rtc::message_vector &nacks)
{
    if (stream.missing.empty() || now - m_lastNackSent < kMinNackSpacing) {
        return;
    }

    const auto retry = retryInterval();
    std::vector<std::uint16_t> due;
    for (auto &[seq, missing] : stream.missing) {
        const bool ask = missing.nacks == 0
                             ? (stream.received - missing.receivedAtDetection >= kNackReorderPackets
                                || now - missing.detected >= kNackReorderDelay)
                             : (missing.nacks < kMaxNacksPerPacket && now - missing.lastNack >= retry);
        if (ask) {
            due.push_back(static_cast<std::uint16_t>(seq));
            missing.lastNack = now;
            ++missing.nacks;
        }
    }
    if (due.empty()) {
        return;
    }

    // One FCI entry covers a packet id and the 16 after it; size for the worst case first.
    auto message = rtc::make_message(rtc::RtcpNack::Size(static_cast<unsigned int>(due.size())),
                                     rtc::Message::Control);
    auto *nack = reinterpret_cast<rtc::RtcpNack *>(message->data());
    unsigned int fciCount = 0;
    std::uint16_t fciPid = 0;
    for (const std::uint16_t seq : due) {
        nack->addMissingPacket(&fciCount, &fciPid, seq);
    }
    // Same SSRC convention as libdatachannel's own PLI (RtcpReceivingSession): senders look at
    // the media source SSRC only.
    nack->preparePacket(ssrc, fciCount);
    message->resize(rtc::RtcpNack::Size(fciCount));
    nacks.push_back(std::move(message));

    m_lastNackSent = now;
    m_counters.nacks += due.size();
}

void WebRtcRtpLossRecovery::logStats(Clock::time_point now)
{
    if (now - m_statsStart < kStatsInterval) {
        return;
    }
    if (m_counters.any()) {
        const auto seconds = std::chrono::duration_cast<std::chrono::seconds>(now - m_statsStart).count();
        const auto rttMs = std::chrono::duration_cast<std::chrono::milliseconds>(m_rtt).count();
        sgct::Log::Info("WebRTC: video RTP in the last " + std::to_string(seconds) + " s: "
                        + std::to_string(m_counters.missing) + " packets missing, "
                        + std::to_string(m_counters.recovered) + " recovered by retransmission, "
                        + std::to_string(m_counters.reordered) + " reordered, "
                        + std::to_string(m_counters.gaveUp) + " lost (keyframe requested), "
                        + std::to_string(m_counters.late) + " late or duplicate; "
                        + (m_nack ? std::to_string(m_counters.nacks) + " NACKed, retransmission round trip ~"
                                        + std::to_string(rttMs) + " ms\n"
                                  : std::string("NACK off\n")));
    }
    m_counters = {};
    m_statsStart = now;
}

WebRtcSource::WebRtcSource(QObject *parent)
    : WebRtcMediaSource(parent)
{
}

WebRtcSource::~WebRtcSource()
{
    stop();
}

void WebRtcSource::setConfig(const WebRtcStreamConfig &config)
{
    m_config = config;
}

void WebRtcSource::setRawAudioPacketCallback(RawAudioPacketCallback callback)
{
    m_onRawAudioPacket = std::move(callback);
}

WebRtcStreamState WebRtcSource::state() const
{
    return m_state.load(std::memory_order_relaxed);
}

WebRtcVideoCodec WebRtcSource::negotiatedVideoCodec() const
{
    return m_videoCodec.load(std::memory_order_relaxed);
}

void WebRtcSource::setState(WebRtcStreamState state)
{
    const WebRtcStreamState previous = m_state.exchange(state, std::memory_order_relaxed);
    if (previous != state) {
        sgct::Log::Info(std::string("WebRTC: state ") + stateName(previous) + " -> "
                        + stateName(state) + "\n");
        Q_EMIT stateChanged(state);
    }
}

void WebRtcSource::start()
{
    stop();
    webRtcEnsureLibDataChannelLogger();

    m_offerSent = false;
    m_lastKeyframeRequest.store(0, std::memory_order_relaxed);
    m_keyframePending.store(false, std::memory_order_relaxed);
    m_videoCodec.store(WebRtcVideoCodec::Unknown, std::memory_order_relaxed);
    setState(WebRtcStreamState::Connecting);

    sgct::Log::Info("WebRTC: starting WHEP session against "
                    + m_config.whepUrl.toString(QUrl::RemoveUserInfo).toStdString() + "\n");

    m_whep = new WhepClient(this);
    m_whep->setEndpoint(m_config.whepUrl);
    // setCredentials() is a no-op for an empty username, so credentials embedded in
    // the URL (handled by setEndpoint) are kept unless explicitly overridden.
    m_whep->setCredentials(m_config.username, m_config.password);

    connect(m_whep, &WhepClient::iceServersReady, this, &WebRtcSource::beginNegotiation);
    connect(m_whep, &WhepClient::answerReceived, this, &WebRtcSource::onAnswer);
    connect(m_whep, &WhepClient::failed, this, [this](const QString &reason) {
        Q_EMIT errorOccurred(reason);
        setState(WebRtcStreamState::Failed);
    });

    if (isLocalEndpoint(m_config.whepUrl)) {
        // A server on the local network: host candidates are all ICE needs, so skip the
        // OPTIONS round trip before the offer, and with it any STUN/TURN servers it would
        // advertise, which an offline cluster could not reach anyway.
        sgct::Log::Info("WebRTC: local endpoint, negotiating without querying ICE servers\n");
        beginNegotiation({});
    } else {
        m_whep->requestIceServers();
    }
}

void WebRtcSource::beginNegotiation(const QList<IceServerSpec> &iceServers)
{
    rtc::Configuration configuration;
    for (const IceServerSpec &server : iceServers) {
        try {
            rtc::IceServer entry(server.url.toStdString());
            if (!server.username.isEmpty()) {
                entry.username = server.username.toStdString();
                entry.password = server.credential.toStdString();
            }
            configuration.iceServers.push_back(std::move(entry));
        } catch (const std::exception &error) {
            sgct::Log::Warning("WebRTC: ignoring unusable ICE server "
                               + server.url.toStdString() + ": " + error.what() + "\n");
        }
    }

    if (configuration.iceServers.empty() && !isLocalEndpoint(m_config.whepUrl)) {
        for (const char *url : kFallbackStunServers) {
            configuration.iceServers.emplace_back(url);
        }
        sgct::Log::Info("WebRTC: no ICE servers advertised by a public endpoint, using fallback STUN\n");
    }

    sgct::Log::Info("WebRTC: negotiating with "
                    + std::to_string(configuration.iceServers.size())
                    + " advertised ICE server(s)\n");

    configuration.disableAutoNegotiation = true;

    try {
        m_peer = std::make_shared<rtc::PeerConnection>(configuration);
    } catch (const std::exception &error) {
        Q_EMIT errorOccurred(u"Could not create the peer connection: %1"_s
                                 .arg(QString::fromUtf8(error.what())));
        setState(WebRtcStreamState::Failed);
        return;
    }

    m_peer->onStateChange([this](rtc::PeerConnection::State state) {
        switch (state) {
        case rtc::PeerConnection::State::Connected:
            setState(WebRtcStreamState::Running);
            break;
        case rtc::PeerConnection::State::Disconnected:
        case rtc::PeerConnection::State::Failed:
            setState(WebRtcStreamState::Failed);
            break;
        case rtc::PeerConnection::State::Closed:
            setState(WebRtcStreamState::Idle);
            break;
        default:
            break;
        }
    });

    m_peer->onGatheringStateChange([this](rtc::PeerConnection::GatheringState state) {
        if (state == rtc::PeerConnection::GatheringState::Complete) {
            QMetaObject::invokeMethod(this, [this] { onLocalDescriptionReady(true); },
                                      Qt::QueuedConnection);
        }
    });

    rtc::Description::Video video("video", rtc::Description::Direction::RecvOnly);
    for (const WebRtcVideoCodec codec : m_config.preferredCodecs) {
        switch (codec) {
        case WebRtcVideoCodec::H264:
            video.addH264Codec(kVideoPayloadTypeH264);
            break;
        case WebRtcVideoCodec::H265:
            video.addH265Codec(kVideoPayloadTypeH265);
            break;
        case WebRtcVideoCodec::Unknown:
            break;
        }
    }
    {
        std::lock_guard<std::mutex> lock(m_trackMutex);
        m_videoTrack = m_peer->addTrack(video);
    }

    // Offer a recvonly Opus audio track as well. Streams without audio simply omit it
    // in their answer, so this keeps video-only WHEP streams working unchanged.
    rtc::Description::Audio audio("audio", rtc::Description::Direction::RecvOnly);
    audio.addOpusCodec(kAudioPayloadTypeOpus);
    m_audioTrack = m_peer->addTrack(audio);

    try {
        m_peer->setLocalDescription(rtc::Description::Type::Offer);
    } catch (const std::exception &error) {
        Q_EMIT errorOccurred(u"Could not create the SDP offer: %1"_s
                                 .arg(QString::fromUtf8(error.what())));
        setState(WebRtcStreamState::Failed);
        return;
    }

    // Bounded wait for the gathering (see kIceGatheringTimeoutMs). The weak pointer ties the
    // timer to this session: start() may have replaced the peer connection by then.
    std::weak_ptr<rtc::PeerConnection> session = m_peer;
    QTimer::singleShot(kIceGatheringTimeoutMs, Qt::PreciseTimer, this, [this, session] {
        if (!m_offerSent && m_peer && session.lock() == m_peer) {
            onLocalDescriptionReady(false);
        }
    });
}

void WebRtcSource::onLocalDescriptionReady(bool gatheringComplete)
{
    if (m_offerSent || !m_peer || !m_whep) {
        return;
    }
    const auto description = m_peer->localDescription();
    if (!description) {
        return;
    }

    m_offerSent = true;
    if (gatheringComplete) {
        sgct::Log::Info("WebRTC: ICE gathering complete, posting the SDP offer\n");
    } else {
        // The description holds the candidates gathered so far (host ones at least).
        sgct::Log::Warning("WebRTC: ICE gathering not complete after "
                           + std::to_string(kIceGatheringTimeoutMs)
                           + " ms (unreachable STUN server?), posting the SDP offer with the "
                             "candidates gathered so far\n");
    }
    m_whep->sendOffer(QString::fromStdString(std::string(description.value())));
}

void WebRtcSource::onAnswer(const QString &sdpAnswer)
{
    if (!m_peer) {
        return;
    }

    const WebRtcVideoCodec codec = videoCodecFromAnswer(sdpAnswer);
    m_videoCodec.store(codec, std::memory_order_relaxed);
    if (codec == WebRtcVideoCodec::Unknown) {
        Q_EMIT errorOccurred(u"The WHEP answer contains no supported video codec"_s);
        setState(WebRtcStreamState::Failed);
        return;
    }
    sgct::Log::Info(std::string("WebRTC: negotiated video codec ")
                    + (codec == WebRtcVideoCodec::H265 ? "H.265" : "H.264") + "\n");
    Q_EMIT videoCodecNegotiated(codec);

    // Handlers must be in place before setRemoteDescription starts the media flow.
    if (!m_videoTrack) {
        Q_EMIT errorOccurred(u"The peer connection has no video track to attach a depacketizer to"_s);
        setState(WebRtcStreamState::Failed);
        return;
    }

    try {
        std::shared_ptr<rtc::MediaHandler> depacketizer;
        if (codec == WebRtcVideoCodec::H265) {
            depacketizer = std::make_shared<rtc::H265RtpDepacketizer>(
                rtc::NalUnit::Separator::LongStartSequence);
        } else {
            depacketizer = std::make_shared<rtc::H264RtpDepacketizer>(
                rtc::NalUnit::Separator::LongStartSequence);
        }

        // Incoming packets run through the chain from its end: loss recovery first (it must
        // see the raw sequence numbers and repair gaps before frames are reassembled), then
        // the RTCP session (receiver reports, and the PLI behind Track::requestKeyframe()),
        // then the depacketizer.
        const bool nack = answerAcceptsNack(sdpAnswer, codec);
        m_lossRecovery = std::make_shared<WebRtcRtpLossRecovery>(nack, [this] { requestKeyframe(); });
        m_videoTrack->setMediaHandler(depacketizer);
        m_videoTrack->chainMediaHandler(std::make_shared<rtc::RtcpReceivingSession>());
        m_videoTrack->chainMediaHandler(m_lossRecovery);
        sgct::Log::Info(nack ? "WebRTC: lost video packets are requested again (NACK), with a "
                               "keyframe request when they do not arrive in time\n"
                             : "WebRTC: the sender did not accept NACK; lost video packets are "
                               "answered with a keyframe request\n");
    } catch (const std::exception &error) {
        Q_EMIT errorOccurred(u"Could not install the video depacketizer: %1"_s
                                 .arg(QString::fromUtf8(error.what())));
        setState(WebRtcStreamState::Failed);
        return;
    }

    // onFrame calls for one track are serialized, so the unwrapper needs no lock. A fresh
    // one per session: a new WHEP session starts at an unrelated RTP timestamp.
    auto videoUnwrapper = std::make_shared<RtpTimestampUnwrapper>();
    m_videoTrack->onFrame([this, codec, videoUnwrapper](rtc::binary data, rtc::FrameInfo info) {
        if (data.empty()) {
            return;
        }
        WebRtcVideoFrame frame;
        frame.data = reinterpret_cast<const std::uint8_t *>(data.data());
        frame.size = data.size();
        frame.pts = videoUnwrapper->unwrap(info.timestamp);
        frame.keyframe = webRtcIsRandomAccessPoint(frame.data, frame.size, codec);
        if (frame.keyframe) {
            // Serves every consumer attached by now, including one whose request was deferred.
            m_keyframePending.store(false, std::memory_order_relaxed);
        }
        deliverVideo(frame);
    });

    m_videoTrack->onOpen([this] { requestKeyframe(); });

    // Audio is optional: wire it up only if the answer carries an active m=audio line.
    // A failure here must not kill the video path, so errors are logged and swallowed.
    if (m_audioTrack) {
        if (!hasActiveAudioInAnswer(sdpAnswer)) {
            sgct::Log::Info("WebRTC: stream has no audio track (video-only)\n");
        } else {
            try {
                // libdatachannel's generic RtpDepacketizer does not strip RFC 3550 padding (its H264/H265
                // siblings do), so a padded sender would leak the pad bytes into the Opus payload and make
                // two-CBR-frame packets structurally invalid. Use a subclass that removes them first.
                auto opusDepacketizer = std::make_shared<OpusAudioDepacketizer>();
                opusDepacketizer->setRawPacketCallback(m_onRawAudioPacket);
                m_audioTrack->setMediaHandler(opusDepacketizer);
                m_audioTrack->chainMediaHandler(std::make_shared<rtc::RtcpReceivingSession>());
                auto audioUnwrapper = std::make_shared<RtpTimestampUnwrapper>();
                m_audioTrack->onFrame([this, audioUnwrapper](rtc::binary data, rtc::FrameInfo info) {
                    if (!data.empty()) {
                        deliverAudio(reinterpret_cast<const std::uint8_t *>(data.data()), data.size(),
                                     audioUnwrapper->unwrap(info.timestamp));
                    }
                });
                sgct::Log::Info("WebRTC: stream carries an Opus audio track\n");
            } catch (const std::exception &error) {
                sgct::Log::Warning(std::string("WebRTC: could not install the audio depacketizer, "
                                               "continuing video-only: ")
                                   + error.what() + "\n");
            }
        }
    }

    try {
        m_peer->setRemoteDescription(
            rtc::Description(sdpAnswer.toStdString(), rtc::Description::Type::Answer));
    } catch (const std::exception &error) {
        Q_EMIT errorOccurred(u"Could not apply the SDP answer: %1"_s
                                 .arg(QString::fromUtf8(error.what())));
        setState(WebRtcStreamState::Failed);
    }
}

void WebRtcSource::requestKeyframe()
{
    // Called from the main thread, the decode worker and the hub (node joins, starved or
    // lagging nodes). Several nodes asking at once must not become a PLI storm: one IDR
    // serves all of them, so requests within kKeyframeRequestInterval are coalesced.
    const auto now = std::chrono::steady_clock::now().time_since_epoch().count();
    auto last = m_lastKeyframeRequest.load(std::memory_order_relaxed);
    const auto interval =
        std::chrono::duration_cast<std::chrono::steady_clock::duration>(kKeyframeRequestInterval).count();
    if (last != 0 && now - last < interval) {
        // Not dropped: the IDR answering the previous request may already have passed before
        // this consumer was attached (a node joining just after the master's own request at
        // track open), and it would then wait for its starved check instead.
        deferKeyframeRequest(interval - (now - last));
        return;
    }
    if (!m_lastKeyframeRequest.compare_exchange_strong(last, now, std::memory_order_relaxed)) {
        return; // another thread is sending the request right now
    }
    m_keyframePending.store(false, std::memory_order_relaxed); // this request covers it

    std::shared_ptr<rtc::Track> track;
    {
        std::lock_guard<std::mutex> lock(m_trackMutex);
        track = m_videoTrack;
    }
    if (track && track->isOpen()) {
        track->requestKeyframe();
    } else {
        m_lastKeyframeRequest.store(0, std::memory_order_relaxed); // nothing was sent
    }
}

void WebRtcSource::deferKeyframeRequest(std::chrono::steady_clock::rep delayTicks)
{
    m_keyframePending.store(true, std::memory_order_relaxed);
    if (m_keyframeRetryScheduled.exchange(true, std::memory_order_relaxed)) {
        return; // one deferred send serves every request made meanwhile
    }

    const auto delay = std::chrono::steady_clock::duration(delayTicks);
    const int delayMs =
        std::max(1, static_cast<int>(std::chrono::ceil<std::chrono::milliseconds>(delay).count()));
    // The timer needs this object's (main) thread; requests also come from the hub and media threads.
    QMetaObject::invokeMethod(this, [this, delayMs] {
        QTimer::singleShot(delayMs, Qt::PreciseTimer, this, [this] {
            m_keyframeRetryScheduled.store(false, std::memory_order_relaxed);
            // Cleared when a keyframe arrived meanwhile, or by stop()/start().
            if (m_keyframePending.exchange(false, std::memory_order_relaxed)) {
                requestKeyframe();
            }
        });
    }, Qt::QueuedConnection);
}

void WebRtcSource::teardownPeer()
{
    // The handler stays in the track's chain while libdatachannel holds the track; cut its
    // way back into this object first (it waits for a keyframe request in progress).
    if (m_lossRecovery) {
        m_lossRecovery->detach();
        m_lossRecovery.reset();
    }

    std::shared_ptr<rtc::Track> videoTrack;
    {
        std::lock_guard<std::mutex> lock(m_trackMutex);
        videoTrack = std::move(m_videoTrack);
    }
    // Resetting waits for a callback in progress, and none runs afterwards: they capture this,
    // and libdatachannel can still call them from its threads after close().
    if (videoTrack) {
        videoTrack->resetCallbacks();
        videoTrack.reset();
    }
    if (m_audioTrack) {
        m_audioTrack->resetCallbacks();
        m_audioTrack.reset();
    }
    if (m_peer) {
        m_peer->resetCallbacks();
        try {
            m_peer->close();
        } catch (const std::exception &error) {
            sgct::Log::Warning(std::string("WebRTC: error while closing the peer connection: ")
                               + error.what() + "\n");
        }
        m_peer.reset();
    }
}

void WebRtcSource::stop()
{
    if (!m_whep && !m_peer) {
        return;
    }

    setState(WebRtcStreamState::Stopping);
    m_keyframePending.store(false, std::memory_order_relaxed);

    if (m_whep) {
        m_whep->deleteSession();
        m_whep->deleteLater();
        m_whep = nullptr;
    }

    teardownPeer();
    setState(WebRtcStreamState::Idle);
}
