/*
 * SPDX-FileCopyrightText:
 * 2024-2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef VIDEOLAYER_H
#define VIDEOLAYER_H

#include <layers/mpvlayer.h>
#include <utils/gpuplayerslots.h>
#include <utils/mpvglsync.h>
#include <chrono>
#include <mutex>
#include <vector>

class VideoLayer : public MpvLayer {
public:
    VideoLayer(gl_adress_func_v1 opa,
             bool allowDirectRendering = false,
             bool loggingOn = false,
             std::string logLevel = "info",
             MpvLayer::onFileLoadedCallback flc = nullptr);
    ~VideoLayer();

    virtual void initialize();
    void initializeGL();
    void cleanup();
    bool readyToClose() override;
    void update(bool updateRendering = true) override;
    void updateFrame();
    virtual bool ready() const;
    bool holdsPlayer() const override { return m_data.mpvInitializedGL; }
    void releasePlayer() override;
    void releaseGraphics() override;

    unsigned int textureInternalFormat() const override;
    unsigned int acquireTextureForRead() override;
    void releaseTextureForRead(unsigned int texId) override;

    void updateFbo();

protected:
    // True on the master. On a node: a frame of the current load was drawn into the FBO.
    // Part of ready() on the nodes, whose render loop stops preloading a ready layer: a
    // preloaded layer then has its FBO and first frame before it fades up, so the fade-up
    // frame does not have to allocate the FBO and set up mpv's renderer.
    bool nodeFrameReady() const;

    bool readyForGL() override;
    // Render thread: frees mpv's drawing context and the textures. The mpv handle stays, as the
    // GUI thread can be using it.
    void releaseGL();
    // The file was closed at that time: can releaseGL() go through without a wait?
    bool readyToReleaseGL(std::chrono::steady_clock::time_point closedAt, std::chrono::milliseconds gap);
    // releasePlayer(): closes the file. It opens again with the next update().
    virtual void closeForRelease() { unload(); }

private:
    // Index of texId among the primary (0) and ping-pong (1) textures, or -1. Needs m_readMutex.
    int bufferIndex(unsigned int texId) const;
    // Render thread: makes this context's GPU wait for all reads of the buffer. Needs m_readMutex.
    void waitForBufferReads(int index);
    void deleteReadFences();
    void deleteVideoTextures();

    void applyPendingVideoSize();
    void checkNeededMpvFboResize();
    void createMpvFBO(int width, int height);
    void generateTexture(unsigned int &id, int width, int height);

    // Primary FBO texture (always tracks the texture attached to m_data.fboId)
    unsigned int m_primaryTexId = 0;

    // MpvData::loadCount of the last frame drawn into the FBO, -1 = none (see nodeFrameReady()).
    int m_renderedLoadCount = -1;

    // Ping-pong resources (master only)
    unsigned int m_pingPongFboId = 0;
    unsigned int m_pingPongTexId = 0;
    bool m_pingPongCreated = false;
    bool m_renderingToPingPong = false; // true => MPV renders to ping-pong FBO, display reads primary; false => vice-versa
    bool m_redrawNeeded = true; // The display buffer lacks the current frame, so render even without a new one

    GpuPlayerSlot m_playerSlot;
    bool m_noPlayerSlot = false; // the last answer for m_playerSlot was No
    std::chrono::steady_clock::time_point m_waitingForSlotSince{};
    // releasePlayer(): since when it is asked for, and when the file was closed.
    std::chrono::steady_clock::time_point m_releaseAskedAt{};
    std::chrono::steady_clock::time_point m_releaseUnloadedAt{};
    std::chrono::steady_clock::time_point m_closeAskedAt{};

    // Reads of the buffers from other windows' contexts (LayerView), so mpv never renders into a
    // buffer that is still being sampled: a held buffer is skipped, and the GPU waits for the
    // fences of finished reads before writing.
    std::mutex m_readMutex;
    int m_readHolds[2] = {0, 0};
    std::vector<struct __GLsync *> m_readFences[2];

    // mpv's per-frame vsync fences, which libmpv never deletes itself (see utils/mpvglsync.h).
    MpvGlSync::FenceTracker m_mpvFences;
};

#endif // VIDEOLAYER_H
