/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "nodestreamlayer.h"
#include "nodestreamsocket.h"

#include <sgct/opengl.h>
#include <sgct/sgct.h>
#include <algorithm>
#include <chrono>
#include <format>

namespace {

// Not part of the core profile headers.
constexpr GLenum kCompressedRgbS3tcDxt1 = 0x83F0;
constexpr GLenum kCompressedRgbaS3tcDxt5 = 0x83F3;

constexpr int64_t kRetryStartNs = 2'000'000'000;
// Without a complete frame for this long, frames with lost packets are shown anyway.
constexpr int64_t kPartialFallbackNs = 250'000'000;

GLenum glFormat(nodestream::Format format) {
    switch (format) {
    case nodestream::Format::BC1:
        return kCompressedRgbS3tcDxt1;
    case nodestream::Format::BC3:
        return kCompressedRgbaS3tcDxt5;
    default:
        return GL_COMPRESSED_RGBA_BPTC_UNORM;
    }
}

int64_t nowNs() {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

std::string nodeInterfaceAddress() {
    static const std::string address = [] {
        const std::string resolved = NodeStreamSocket::resolveIPv4(sgct::Engine::instance().thisNode().address());
        return NodeStreamSocket::isLoopbackAddress(resolved) ? std::string() : resolved;
    }();
    return address;
}

} // namespace

NodeStreamLayer::NodeStreamLayer() {
    setType(BaseLayer::LayerType::NODESTREAM);
}

NodeStreamLayer::~NodeStreamLayer() {
    cleanup();
}

void NodeStreamLayer::cleanup() {
    if (m_receiver) {
        m_receiver->cleanupGL();
        m_receiver.reset();
    }
    if (m_texture) {
        glDeleteTextures(1, &m_texture);
        m_texture = 0;
    }
    renderData.texId = 0;
    renderData.width = 0;
    renderData.height = 0;
    m_texWidth = 0;
    m_texHeight = 0;
    m_hasFrame = false;
    m_hasLastUploaded = false;
    m_loggedShownWithoutFrame = false;
    m_loggedPrepared = false;
    m_textureExact = false;
    m_activeGroup.clear();
    m_activePort = 0;
}

void NodeStreamLayer::initialize() {
    m_hasInitialized = true;
}

void NodeStreamLayer::ensureReceiver() {
    if (m_group.empty() || m_port <= 0 || m_port > 65535)
        return;

    const bool changed = m_group != m_activeGroup || m_port != m_activePort || m_streamId != m_activeStreamId;
    if (!m_receiver)
        m_receiver = std::make_unique<NodeStreamReceiver>();
    if (!changed && m_receiver->isRunning())
        return;

    const int64_t now = nowNs();
    if (!changed && now - m_lastStartAttemptNs < kRetryStartNs)
        return;
    m_lastStartAttemptNs = now;

    m_activeGroup = m_group;
    m_activePort = m_port;
    m_activeStreamId = m_streamId;
    m_receiverStartNs = now;
    m_receiver->start(m_group, static_cast<uint16_t>(m_port), nodeInterfaceAddress(), m_streamId);
}

void NodeStreamLayer::update(bool) {
    ensureReceiver();
    if (!m_receiver || !m_receiver->isRunning())
        return;

    if (!m_hasFrame && alpha() > 0.f && !m_loggedShownWithoutFrame) {
        m_loggedShownWithoutFrame = true;
        sgct::Log::Info(std::format("NodeStreamLayer {}: shown without a frame, {:.0f} ms after the receiver started (master sending: {}, session {:08x}, target frame {})",
                                    identifier(), static_cast<double>(nowNs() - m_receiverStartNs) / 1.0e6,
                                    m_masterSending, m_sessionId, m_targetFrameId));
    }

    prepareForNextFrame();
    m_receiver->serviceGL();

    std::vector<NodeStreamReceiver::Frame> frames;
    const bool hasLast = m_hasLastUploaded && m_lastUploadedSession == m_sessionId;
    m_textureExact = hasLast && m_textureExact;
    const int64_t now = nowNs();
    const bool allowPartial = m_allowPartial || (m_hasFrame && now - m_lastCompleteUploadNs > kPartialFallbackNs);
    // Without the partial setting, deltas wait for a frame they can be applied to exactly.
    const bool allowMissingBase = m_allowPartial;
    if (m_syncMode == static_cast<uint8_t>(nodestream::SyncMode::FrameLocked)) {
        if (m_masterSending)
            frames = m_receiver->acquireFrameLocked(m_sessionId, m_targetFrameId, m_maxWaitMs, hasLast,
                                                    m_lastUploadedFrameId, m_textureExact, allowPartial,
                                                    allowMissingBase);
    } else {
        frames = m_receiver->acquireNewest(hasLast, m_lastUploadedFrameId, m_textureExact, allowPartial,
                                           allowMissingBase);
    }

    for (const NodeStreamReceiver::Frame &frame : frames) {
        const bool uploaded = upload(frame);
        m_textureExact = uploaded && frame.keepsExact && (frame.baseFrameId == 0 || m_textureExact);
        if (uploaded && frame.complete && m_textureExact)
            m_lastCompleteUploadNs = now;
        m_receiver->finishUpload(frame);
        m_hasLastUploaded = true;
        m_lastUploadedSession = frame.sessionId;
        m_lastUploadedFrameId = frame.frameId;
    }
}

bool NodeStreamLayer::upload(const NodeStreamReceiver::Frame &frame) {
    const GLenum internalFormat = glFormat(frame.format);
    const bool resized = frame.width != m_texWidth || frame.height != m_texHeight;
    if (!m_texture || resized || frame.format != m_texFormat) {
        // A partial frame or a delta on a fresh texture would show uninitialized blocks.
        if (!frame.complete || frame.baseFrameId != 0)
            return false;
        allocateTexture(frame.format, frame.width, frame.height);
        glBindTexture(GL_TEXTURE_2D, m_texture);
    } else {
        // A texture allocated ahead (see prepareForNextFrame()) has no content until a keyframe.
        if (!m_hasFrame && (!frame.complete || frame.baseFrameId != 0))
            return false;
        glBindTexture(GL_TEXTURE_2D, m_texture);
    }

    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, frame.pbo);
    if (frame.complete && frame.baseFrameId == 0) {
        glCompressedTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, frame.width, frame.height, internalFormat,
                                  static_cast<GLsizei>(nodestream::frameBytes(frame.format, frame.width, frame.height)), nullptr);
    } else {
        const uint32_t blockSize = nodestream::blockBytes(frame.format);
        const uint32_t rowBytes = nodestream::blocksAcross(frame.width) * blockSize;
        auto uploadRect = [&](uint32_t offset, uint32_t length, int x, int y, int w, int h) {
            w = std::min(w, frame.width - x);
            h = std::min(h, frame.height - y);
            if (w > 0 && h > 0)
                glCompressedTexSubImage2D(GL_TEXTURE_2D, 0, x, y, w, h, internalFormat, static_cast<GLsizei>(length),
                                          reinterpret_cast<const void *>(static_cast<uintptr_t>(offset)));
        };
        // Each merged range is split into a leading row segment, whole rows and a trailing row segment.
        for (const auto &[rangeOffset, rangeLength] : frame.ranges) {
            uint32_t offset = rangeOffset;
            uint32_t end = rangeOffset + rangeLength;
            if (offset % rowBytes != 0) {
                const uint32_t rowEnd = std::min(end, (offset / rowBytes + 1) * rowBytes);
                const uint32_t blocks = (rowEnd - offset) / blockSize;
                uploadRect(offset, rowEnd - offset, static_cast<int>((offset % rowBytes) / blockSize) * 4,
                           static_cast<int>(offset / rowBytes) * 4, static_cast<int>(blocks) * 4, 4);
                offset = rowEnd;
            }
            const uint32_t wholeRows = (end - offset) / rowBytes;
            if (wholeRows > 0) {
                uploadRect(offset, wholeRows * rowBytes, 0, static_cast<int>(offset / rowBytes) * 4, frame.width,
                           static_cast<int>(wholeRows) * 4);
                offset += wholeRows * rowBytes;
            }
            if (offset < end) {
                uploadRect(offset, end - offset, 0, static_cast<int>(offset / rowBytes) * 4,
                           static_cast<int>((end - offset) / blockSize) * 4, 4);
            }
        }
    }
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    glBindTexture(GL_TEXTURE_2D, 0);

    publishTextureFence();
    renderData.texId = m_texture;
    renderData.width = m_texWidth;
    renderData.height = m_texHeight;
    if (!m_hasFrame) {
        sgct::Log::Info(std::format("NodeStreamLayer {}: first frame {} ({}x{}, {}) {:.0f} ms after the receiver started, {}",
                                    identifier(), frame.frameId, frame.width, frame.height,
                                    frame.baseFrameId == 0 ? "keyframe" : "delta",
                                    static_cast<double>(nowNs() - m_receiverStartNs) / 1.0e6,
                                    alpha() > 0.f ? "while shown" : "while hidden (preload)"));
    }
    if (!m_hasFrame || resized) {
        m_hasFrame = true;
        if (gridMode() == BaseLayer::GridMode::Plane)
            updatePlane();
    }
    return true;
}

void NodeStreamLayer::allocateTexture(nodestream::Format format, int width, int height) {
    if (m_texture)
        glDeleteTextures(1, &m_texture);
    glGenTextures(1, &m_texture);
    glBindTexture(GL_TEXTURE_2D, m_texture);
    glTexStorage2D(GL_TEXTURE_2D, 1, glFormat(format), width, height);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_BASE_LEVEL, 0);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_2D, 0);
    m_texFormat = format;
    m_texWidth = width;
    m_texHeight = height;
}

void NodeStreamLayer::prepareForNextFrame() {
    if (!nodestream::isConcreteFormat(m_nextFormat) || m_nextWidth <= 0 || m_nextHeight <= 0
        || m_nextWidth > nodestream::kMaxDimension || m_nextHeight > nodestream::kMaxDimension)
        return;
    const auto format = static_cast<nodestream::Format>(m_nextFormat);
    m_receiver->reserve(nodestream::frameBytes(format, m_nextWidth, m_nextHeight));
    if (m_hasFrame || (m_texture && format == m_texFormat && m_nextWidth == m_texWidth && m_nextHeight == m_texHeight))
        return;
    allocateTexture(format, m_nextWidth, m_nextHeight);
    if (!m_loggedPrepared) {
        m_loggedPrepared = true;
        sgct::Log::Info(std::format("NodeStreamLayer {}: prepared for {}x{} {:.0f} ms after the receiver started, {}",
                                    identifier(), m_nextWidth, m_nextHeight,
                                    static_cast<double>(nowNs() - m_receiverStartNs) / 1.0e6,
                                    alpha() > 0.f ? "while shown" : "while hidden (preload)"));
    }
}

bool NodeStreamLayer::ready() const {
    return m_texture != 0 && m_hasFrame;
}

bool NodeStreamLayer::hasTexture() const {
    return ready();
}

void NodeStreamLayer::collectLoadStatus() {
    const std::string error = m_receiver ? m_receiver->lastError() : std::string();
    if (error.empty())
        clearLoadError();
    else
        setLoadError(std::format("{}:{}", m_group, m_port), error);
}

void NodeStreamLayer::decodeTypeCore(const std::vector<std::byte> &data, unsigned int &pos) {
    sgct::deserializeObject(data, pos, m_group);
    sgct::deserializeObject(data, pos, m_port);
    sgct::deserializeObject(data, pos, m_syncMode);
    sgct::deserializeObject(data, pos, m_maxWaitMs);
    sgct::deserializeObject(data, pos, m_streamId);
    sgct::deserializeObject(data, pos, m_allowPartial);
}

void NodeStreamLayer::decodeTypeAlways(const std::vector<std::byte> &data, unsigned int &pos) {
    sgct::deserializeObject(data, pos, m_sessionId);
    sgct::deserializeObject(data, pos, m_targetFrameId);
    sgct::deserializeObject(data, pos, m_masterSending);
    sgct::deserializeObject(data, pos, m_nextFormat);
    sgct::deserializeObject(data, pos, m_nextWidth);
    sgct::deserializeObject(data, pos, m_nextHeight);
}

void NodeStreamLayer::decodeTypeProperties(const std::vector<std::byte> &, unsigned int &) {
}
