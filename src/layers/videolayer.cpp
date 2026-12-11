/*
 * SPDX-FileCopyrightText:
 * 2024-2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "videolayer.h"
#include "application.h"
#include "audiosettings.h"
#include "playbacksettings.h"
#include "track.h"
#include "qthelper.h"
#include <sgct/opengl.h>
#include <sgct/sgct.h>

void on_mpv_render_update(void* ctx) {
    // mpv calls this from its own threads (e.g. the VO thread), where no OpenGL context is
    // current, and render.h forbids rendering or OpenGL calls here. The FBO is resized on the
    // render thread instead: updateFrame() calls updateFbo() before every render. (Calling
    // updateFbo() here crashed in glGetIntegerv on Linux/GLX when a YouTube layer started.)
    (void)ctx;
}

VideoLayer::VideoLayer(gl_adress_func_v1 opa,
    bool allowDirectRendering,
    bool loggingOn,
    std::string logLevel,
    MpvLayer::onFileLoadedCallback flc) : MpvLayer(opa, allowDirectRendering, loggingOn, logLevel, flc) {
    setType(BaseLayer::LayerType::VIDEO);
}

VideoLayer::~VideoLayer() {
    cleanup();
}

void VideoLayer::initialize() {
    MpvLayer::initialize();
}

void VideoLayer::initializeGL() {
    // Setup OpenGL MPV settings
    // On libmpv versions that leak their vsync fences, the GL lookup is wrapped so C-Play can
    // delete them (see utils/mpvglsync.h); otherwise mpv gets m_openglProcAdr unchanged.
    MpvGlSync::InitContext glInit{m_openglProcAdr, nullptr};
    mpv_opengl_init_params gl_init_params[1] = {MpvGlSync::initParams(m_mpvFences, glInit)};
    const char* renderApiType = MPV_RENDER_API_TYPE_OPENGL;
#ifdef MPV_RENDER_API_TYPE_OPENGL_NEXT
    if (PlaybackSettings::renderApiType() == 1) {
        renderApiType = MPV_RENDER_API_TYPE_OPENGL_NEXT;
    }
#endif
    mpv_render_param params[]{
        {MPV_RENDER_PARAM_API_TYPE, const_cast<char *>(renderApiType)},
        {MPV_RENDER_PARAM_OPENGL_INIT_PARAMS, &gl_init_params},
        // Tell libmpv that you will call mpv_render_context_update() on render
        // context update callbacks, and that you will _not_ block on the core
        // ever (see <libmpv/render.h> "Threading" section for what libmpv
        // functions you can call at all when this is active).
        // In particular, this means you must call e.g. mpv_command_async()
        // instead of mpv_command().
        // If you want to use synchronous calls, either make them on a separate
        // thread, or remove the option below (this will disable features like
        // DR and is not recommended anyway).
        {MPV_RENDER_PARAM_ADVANCED_CONTROL, &m_data.advancedControl},
        {MPV_RENDER_PARAM_INVALID, nullptr}};

    // This makes mpv use the currently set GL context. It will use the callback
    // (passed via params) to resolve GL builtin functions, as well as extensions.
    if (mpv_render_context_create(&m_data.renderContext, m_data.handle, params) < 0) {
        sgct::Log::Error("failed to initialize mpv GL context");
        return;
    }

    // When there is a need to call mpv_render_context_update(), which can
    // request a new frame to be rendered.
    // (Separate from the normal event handling mechanism for the sake of
    //  users which run OpenGL on a different thread.)
    mpv_render_context_set_update_callback(m_data.renderContext, on_mpv_render_update, reinterpret_cast<void *>(this));

    m_data.mpvInitializedGL = true;
}

void VideoLayer::cleanup() {
    // Destroy the GL renderer and all of the GL objects it allocated. If video
    // is still running, the video track will be deselected.
    if (m_data.mpvInitializedGL) {
        m_data.mpvInitializedGL = false;
        mpv_render_context_set_update_callback(m_data.renderContext, nullptr, nullptr);
        {
            MpvGlSync::FreeScope fenceScope(m_mpvFences);
            mpv_render_context_free(m_data.renderContext);
        }
        m_data.renderContext = nullptr;
    }

    // End Mpv running on separate thread
    MpvLayer::cleanup();

    releaseTextureFence();

    std::lock_guard<std::mutex> readLock(m_readMutex);
    deleteReadFences();

    if (m_data.fboCreated) {
        m_data.fboCreated = false;
        glDeleteFramebuffers(1, &m_data.fboId);
        glDeleteTextures(1, &m_primaryTexId);
        m_primaryTexId = 0;
        renderData.texId = 0;
    }
    m_renderedLoadCount = -1;

    if (m_pingPongCreated) {
        m_pingPongCreated = false;
        glDeleteFramebuffers(1, &m_pingPongFboId);
        glDeleteTextures(1, &m_pingPongTexId);
        m_pingPongTexId = 0;
    }
}

void VideoLayer::update(bool updateRendering) {
    MpvLayer::update(updateRendering);

    if (!updateRendering) {
        {
            std::lock_guard<std::mutex> lock(m_updateFrameMutex);
            applyPendingVideoSize();
        }
        // Nodes: once mpv has the first video frame, draw it so the layer is warmed up
        // (see nodeFrameReady()). Virtual, so Stream/YouTube filter it like any frame.
        if (!isMaster() && !m_data.loadedFile.empty() && m_data.updateRendering && !nodeFrameReady())
            updateFrame();
    }
}

bool VideoLayer::nodeFrameReady() const {
    return isMaster() || m_renderedLoadCount == m_data.loadCount;
}

void VideoLayer::updateFrame() {
    std::lock_guard<std::mutex> lock(m_updateFrameMutex);

    if (!m_data.mpvInitializedGL)
        return;

    applyPendingVideoSize();

    updateFbo();

    // See render_gl.h on what OpenGL environment mpv expects, and
    // other API details.
    if (m_data.updateRendering) {
        const bool pingPong = m_isMaster && m_pingPongCreated;

        // The 3D view and the slides update both call this each frame while a LayerView is open.
        // Only a new frame may flip the buffers, or the texture the LayerView is about to show
        // is overwritten right away.
        if (pingPong && !m_redrawNeeded
            && !(mpv_render_context_update(m_data.renderContext) & MPV_RENDER_UPDATE_FRAME)) {
            return;
        }

        // Held while rendering and flipping, so another window never acquires the buffer
        // that mpv writes into, nor a texture id that does not match the published fence.
        std::unique_lock<std::mutex> readLock(m_readMutex, std::defer_lock);

        // On master with ping-pong enabled, render MPV into the back buffer and
        // expose the previously completed front buffer for display.
        unsigned int renderTargetFbo = m_data.fboId;
        if (pingPong) {
            const int target = m_renderingToPingPong ? 1 : 0;
            readLock.lock();
            if (m_readHolds[target] > 0) {
                // A LayerView is sampling the back buffer right now. Keep the frame for the next call.
                m_redrawNeeded = true;
                return;
            }
            // Earlier samples of the back buffer from other windows must finish before mpv overwrites it.
            waitForBufferReads(target);
            renderTargetFbo = target == 1 ? m_pingPongFboId : m_data.fboId;
        }

        mpv_opengl_fbo mpfbo{static_cast<int>(renderTargetFbo), m_data.fboWidth, m_data.fboHeight, GL_RGBA16F};
        int flip_y{1};

        mpv_render_param params[] = {
            {MPV_RENDER_PARAM_OPENGL_FBO, &mpfbo},
            {MPV_RENDER_PARAM_FLIP_Y, &flip_y},
            {MPV_RENDER_PARAM_INVALID, nullptr}};
        {
            MpvGlSync::RenderScope fenceScope(m_mpvFences);
            mpv_render_context_render(m_data.renderContext, params);
        }
        m_redrawNeeded = false;
        m_renderedLoadCount = m_data.loadCount;

        // Swap ping-pong buffers: the just-rendered buffer becomes the display
        // buffer and the previously displayed buffer becomes the next render target.
        if (pingPong) {
            publishTextureFence();
            if (m_renderingToPingPong) {
                renderData.texId = m_pingPongTexId;
            } else {
                renderData.texId = m_primaryTexId;
            }
            m_renderingToPingPong = !m_renderingToPingPong;
        } else {
            renderData.texId = m_primaryTexId;
        }
    } else {
        int skip_rendering{1};
        mpv_render_param params[] = {
            {MPV_RENDER_PARAM_SKIP_RENDERING, &skip_rendering},
            {MPV_RENDER_PARAM_INVALID, nullptr}};
        mpv_render_context_render(m_data.renderContext, params);
        // The skipped frame is gone from mpv, and a paused layer gets no new one.
        m_redrawNeeded = true;
    }
}

unsigned int VideoLayer::acquireTextureForRead() {
    std::lock_guard<std::mutex> lock(m_readMutex);
    const unsigned int texId = BaseLayer::acquireTextureForRead();
    const int index = bufferIndex(texId);
    if (index >= 0)
        m_readHolds[index]++;
    return texId;
}

void VideoLayer::releaseTextureForRead(unsigned int texId) {
    std::lock_guard<std::mutex> lock(m_readMutex);
    const int index = bufferIndex(texId);
    if (index < 0 || m_readHolds[index] == 0)
        return;

    auto& fences = m_readFences[index];
    // Reads that are already done need no wait, which also bounds the list while mpv is paused.
    std::erase_if(fences, [](GLsync fence) {
        const GLenum status = glClientWaitSync(fence, 0, 0);
        if (status == GL_ALREADY_SIGNALED || status == GL_CONDITION_SATISFIED) {
            glDeleteSync(fence);
            return true;
        }
        return false;
    });

    // The flush makes the fence visible to the render thread's context.
    fences.push_back(glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0));
    glFlush();
    m_readHolds[index]--;
}

int VideoLayer::bufferIndex(unsigned int texId) const {
    if (texId == 0)
        return -1;
    if (texId == m_primaryTexId)
        return 0;
    if (m_pingPongCreated && texId == m_pingPongTexId)
        return 1;
    return -1;
}

void VideoLayer::waitForBufferReads(int index) {
    for (GLsync fence : m_readFences[index]) {
        glWaitSync(fence, 0, GL_TIMEOUT_IGNORED);
        glDeleteSync(fence); // Deferred by OpenGL until the wait is done
    }
    m_readFences[index].clear();
}

void VideoLayer::deleteReadFences() {
    for (auto& fences : m_readFences) {
        for (GLsync fence : fences)
            glDeleteSync(fence);
        fences.clear();
    }
    // Holds on the old textures are released against ids that no longer match.
    m_readHolds[0] = 0;
    m_readHolds[1] = 0;
}

void VideoLayer::applyPendingVideoSize() {
    if (m_data.pendingWidth > 0 && m_data.pendingHeight > 0) {
        renderData.width = m_data.pendingWidth;
        renderData.height = m_data.pendingHeight;
        m_data.pendingWidth = 0;
        m_data.pendingHeight = 0;
    }
}

bool VideoLayer::ready() const {
    return !m_data.loadedFile.empty() && m_data.updateRendering && nodeFrameReady();
}

unsigned int VideoLayer::textureInternalFormat() const {
    return masterPlaceholderEnabled() ? GL_RGBA8 : GL_RGBA16F;
}

void VideoLayer::updateFbo() {
    checkNeededMpvFboResize();
}

void VideoLayer::checkNeededMpvFboResize() {
    if (m_data.fboWidth == renderData.width && m_data.fboHeight == renderData.height)
        return;

    int maxTexSize;
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maxTexSize);
    if (renderData.width <= 0 || renderData.height <= 0 || renderData.width > maxTexSize || renderData.height > maxTexSize)
        return;

    sgct::Log::Info(std::format("New MPV FBO width:{} and height:{}", renderData.width, renderData.height));

    createMpvFBO(renderData.width, renderData.height);
}

void VideoLayer::createMpvFBO(int width, int height) {
    // Another window may be acquiring the current textures.
    std::lock_guard<std::mutex> readLock(m_readMutex);
    deleteReadFences();

    if (m_data.fboCreated) {
        glDeleteFramebuffers(1, &m_data.fboId);
        glDeleteTextures(1, &m_primaryTexId);
        m_primaryTexId = 0;
    }

    // Delete ping-pong resources if they exist (will be re-created below for master)
    if (m_pingPongCreated) {
        glDeleteFramebuffers(1, &m_pingPongFboId);
        glDeleteTextures(1, &m_pingPongTexId);
        m_pingPongTexId = 0;
        m_pingPongCreated = false;
    }

    m_data.fboWidth = width;
    m_data.fboHeight = height;
    m_redrawNeeded = true;

    // Primary FBO
    glGenFramebuffers(1, &m_data.fboId);
    glBindFramebuffer(GL_FRAMEBUFFER, m_data.fboId);

    generateTexture(m_primaryTexId, width, height);

    glFramebufferTexture2D(
        GL_FRAMEBUFFER,
        GL_COLOR_ATTACHMENT0,
        GL_TEXTURE_2D,
        m_primaryTexId,
        0);

    m_data.fboCreated = true;
    renderData.texId = m_primaryTexId;

    glBindFramebuffer(GL_FRAMEBUFFER, 0);

    // Ping-pong FBO (master only)
    if (m_isMaster) {
        glGenFramebuffers(1, &m_pingPongFboId);
        glBindFramebuffer(GL_FRAMEBUFFER, m_pingPongFboId);

        generateTexture(m_pingPongTexId, width, height);

        glFramebufferTexture2D(
            GL_FRAMEBUFFER,
            GL_COLOR_ATTACHMENT0,
            GL_TEXTURE_2D,
            m_pingPongTexId,
            0);

        m_pingPongCreated = true;
        m_renderingToPingPong = false;

        glBindFramebuffer(GL_FRAMEBUFFER, 0);

        sgct::Log::Info("Ping-pong FBO created for master VideoLayer");
    }
}

void VideoLayer::generateTexture(unsigned int &id, int width, int height) {
    glGenTextures(1, &id);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);

    glBindTexture(GL_TEXTURE_2D, id);

    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, width, height, 0, GL_RGBA, GL_FLOAT, nullptr);

    // Disable mipmaps
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_BASE_LEVEL, 0);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);

    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
}
