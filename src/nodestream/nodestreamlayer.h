/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef NODESTREAMLAYER_H
#define NODESTREAMLAYER_H

#include <layers/baselayer.h>
#include "nodestreamprotocol.h"
#include "nodestreamreceiver.h"

#include <memory>
#include <string>

// Node-only layer that shows the texture a master layer streams with "Send to nodes".
class NodeStreamLayer : public BaseLayer {
public:
    NodeStreamLayer();
    ~NodeStreamLayer();

    void cleanup() override;
    void initialize() override;
    void update(bool updateRendering = true) override;
    bool ready() const override;
    bool hasTexture() const override;
    void collectLoadStatus() override;

    void decodeTypeCore(const std::vector<std::byte> &data, unsigned int &pos) override;
    void decodeTypeAlways(const std::vector<std::byte> &data, unsigned int &pos) override;
    void decodeTypeProperties(const std::vector<std::byte> &data, unsigned int &pos) override;

private:
    void ensureReceiver();
    bool upload(const NodeStreamReceiver::Frame &frame);
    void allocateTexture(nodestream::Format format, int width, int height);
    // Allocates the receive buffers and the texture for the master's next frame while hidden.
    void prepareForNextFrame();

    std::unique_ptr<NodeStreamReceiver> m_receiver;

    // Synced from the master.
    std::string m_group;
    int m_port = 0;
    uint8_t m_syncMode = static_cast<uint8_t>(nodestream::SyncMode::FrameLocked);
    int m_maxWaitMs = 2;
    uint32_t m_streamId = 0;
    bool m_allowPartial = false;
    uint32_t m_sessionId = 0;
    uint32_t m_targetFrameId = 0;
    bool m_masterSending = false;
    // The format and size of the master's next frame (0 when unknown), to allocate ahead.
    uint8_t m_nextFormat = 0;
    int m_nextWidth = 0;
    int m_nextHeight = 0;


    // Receiver state.
    std::string m_activeGroup;
    int m_activePort = 0;
    uint32_t m_activeStreamId = 0;
    int64_t m_lastStartAttemptNs = 0;

    // Texture state.
    unsigned int m_texture = 0;
    nodestream::Format m_texFormat = nodestream::Format::BC1;
    int m_texWidth = 0;
    int m_texHeight = 0;
    bool m_hasFrame = false;
    bool m_hasLastUploaded = false;
    // True when the texture holds the last uploaded frame exactly, so that deltas can be applied.
    bool m_textureExact = false;
    uint32_t m_lastUploadedSession = 0;
    uint32_t m_lastUploadedFrameId = 0;
    int64_t m_lastCompleteUploadNs = 0;
    // Diagnostics: when the receiver was started, and whether "shown without a frame" was logged.
    int64_t m_receiverStartNs = 0;
    bool m_loggedShownWithoutFrame = false;
    bool m_loggedPrepared = false;
};

#endif // NODESTREAMLAYER_H
