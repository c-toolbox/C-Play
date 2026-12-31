/*
 * SPDX-FileCopyrightText:
 * 2024-2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "videolayer.h"
#include <layers/layergraveyard.h>
#include "application.h"
#include "audiosettings.h"
#include "playbacksettings.h"
#include "track.h"
#include "qthelper.h"
#include <sgct/opengl.h>
#include <sgct/sgct.h>
#include <cstdlib>
#include <mutex>
#include <string>

namespace {

// mpv expects the OpenGL state at the GL defaults when it renders, and sets little of it itself
// (see "OpenGL state" in mpv/render_gl.h). On the master, layers render inside Qt's frame (3D
// view, slides, layer views), so the state Qt and the 3D view leave set reaches mpv. Newer mpv
// renders with more passes and with filter and dither textures by default (--dither-depth=auto,
// --cscale=lanczos, --linear-downscaling, ...), which such state corrupts: seen with mpv 0.38
// and newer, never on the nodes, which render outside Qt.
// While alive, the state mpv relies on is at its defaults; the caller's state is restored after.
// It only does so where needed (see needed()), as every query can stall a threaded GL driver.
class MpvGlDefaultState {
public:
    explicit MpvGlDefaultState(bool isMaster) : m_active(needed(isMaster)) {
        if (!m_active)
            return;
        std::string differs;
        const auto note = [&differs](const std::string& entry) {
            if (!differs.empty())
                differs += ", ";
            differs += entry;
        };

        for (Capability& c : m_caps) {
            c.wasEnabled = glIsEnabled(c.cap) == GL_TRUE;
            if (c.wasEnabled) {
                note(c.name);
                glDisable(c.cap);
            }
        }
        for (PixelStore& p : m_pixelStore) {
            glGetIntegerv(p.name, &p.value);
            if (p.value != p.defaultValue) {
                note(std::format("{}={}", p.label, p.value));
                glPixelStorei(p.name, p.defaultValue);
            }
        }
        glGetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING, &m_unpackBuffer);
        if (m_unpackBuffer != 0) {
            note(std::format("GL_PIXEL_UNPACK_BUFFER={}", m_unpackBuffer));
            glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
        }
        glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING, &m_packBuffer);
        if (m_packBuffer != 0) {
            note(std::format("GL_PIXEL_PACK_BUFFER={}", m_packBuffer));
            glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
        }
        glGetBooleanv(GL_COLOR_WRITEMASK, m_colorMask);
        if (!m_colorMask[0] || !m_colorMask[1] || !m_colorMask[2] || !m_colorMask[3]) {
            note(std::format("GL_COLOR_WRITEMASK={}{}{}{}", int(m_colorMask[0]), int(m_colorMask[1]), int(m_colorMask[2]), int(m_colorMask[3])));
            glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        }
        // Sampler objects override the parameters mpv sets on its textures.
        glGetIntegerv(GL_ACTIVE_TEXTURE, &m_activeTexture);
        for (GLuint unit = 0; unit < kSamplerUnits; ++unit) {
            glActiveTexture(GL_TEXTURE0 + unit);
            glGetIntegerv(GL_SAMPLER_BINDING, &m_samplers[unit]);
            if (m_samplers[unit] != 0) {
                note(std::format("GL_SAMPLER_BINDING[{}]={}", unit, m_samplers[unit]));
                glBindSampler(unit, 0);
            }
        }
        glActiveTexture(static_cast<GLenum>(m_activeTexture));

        report(differs);
    }

    ~MpvGlDefaultState() {
        if (!m_active)
            return;
        for (GLuint unit = 0; unit < kSamplerUnits; ++unit) {
            if (m_samplers[unit] != 0)
                glBindSampler(unit, static_cast<GLuint>(m_samplers[unit]));
        }
        glActiveTexture(static_cast<GLenum>(m_activeTexture));
        glColorMask(m_colorMask[0], m_colorMask[1], m_colorMask[2], m_colorMask[3]);
        glBindBuffer(GL_PIXEL_PACK_BUFFER, static_cast<GLuint>(m_packBuffer));
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER, static_cast<GLuint>(m_unpackBuffer));
        for (const PixelStore& p : m_pixelStore) {
            if (p.value != p.defaultValue)
                glPixelStorei(p.name, p.value);
        }
        // mpv leaves GL_BLEND and GL_SCISSOR_TEST disabled, so set every capability back.
        for (const Capability& c : m_caps) {
            if (c.wasEnabled)
                glEnable(c.cap);
            else
                glDisable(c.cap);
        }
    }

    MpvGlDefaultState(const MpvGlDefaultState&) = delete;
    MpvGlDefaultState& operator=(const MpvGlDefaultState&) = delete;

private:
    // On the master with mpv 0.38 (client API 2.3) and newer. CPLAY_MPV_GL_DEFAULTS=0 turns it
    // off, and =1 on everywhere (nodes and older mpv too).
    static bool needed(bool isMaster) {
        static const int forced = [] {
            const char* env = std::getenv("CPLAY_MPV_GL_DEFAULTS");
            if (env && env[0] == '0')
                return 0;
            if (env && env[0] == '1')
                return 1;
            return -1;
        }();
        if (forced >= 0)
            return forced == 1;
        // The runtime library, not the headers C-Play was compiled against.
        static const bool affectedMpv = mpv_client_api_version() >= MPV_MAKE_VERSION(2, 3);
        return isMaster && affectedMpv;
    }

    // Logs the state that was not at its defaults whenever it changes.
    static void report(const std::string& differs) {
        static std::mutex mutex;
        static std::string lastReported;
        std::lock_guard<std::mutex> lock(mutex);
        if (differs == lastReported)
            return;
        lastReported = differs;
        if (differs.empty())
            sgct::Log::Info("VideoLayer: OpenGL state at its defaults when rendering with mpv");
        else
            sgct::Log::Info(std::format("VideoLayer: OpenGL state not at its defaults when rendering with mpv (reset for mpv): {}", differs));
    }

    struct Capability {
        GLenum cap;
        const char* name;
        bool wasEnabled = false;
    };
    struct PixelStore {
        GLenum name;
        const char* label;
        GLint defaultValue;
        GLint value = 0;
    };

    static constexpr GLuint kSamplerUnits = 8;

    Capability m_caps[12] = {
        {GL_BLEND, "GL_BLEND"},
        {GL_COLOR_LOGIC_OP, "GL_COLOR_LOGIC_OP"},
        {GL_CULL_FACE, "GL_CULL_FACE"},
        {GL_DEPTH_TEST, "GL_DEPTH_TEST"},
        {GL_FRAMEBUFFER_SRGB, "GL_FRAMEBUFFER_SRGB"},
        {GL_POLYGON_OFFSET_FILL, "GL_POLYGON_OFFSET_FILL"},
        {GL_RASTERIZER_DISCARD, "GL_RASTERIZER_DISCARD"},
        {GL_SAMPLE_ALPHA_TO_COVERAGE, "GL_SAMPLE_ALPHA_TO_COVERAGE"},
        {GL_SAMPLE_COVERAGE, "GL_SAMPLE_COVERAGE"},
        {GL_SAMPLE_MASK, "GL_SAMPLE_MASK"},
        {GL_SCISSOR_TEST, "GL_SCISSOR_TEST"},
        {GL_STENCIL_TEST, "GL_STENCIL_TEST"},
    };
    PixelStore m_pixelStore[16] = {
        {GL_UNPACK_SWAP_BYTES, "GL_UNPACK_SWAP_BYTES", GL_FALSE},
        {GL_UNPACK_LSB_FIRST, "GL_UNPACK_LSB_FIRST", GL_FALSE},
        {GL_UNPACK_ROW_LENGTH, "GL_UNPACK_ROW_LENGTH", 0},
        {GL_UNPACK_IMAGE_HEIGHT, "GL_UNPACK_IMAGE_HEIGHT", 0},
        {GL_UNPACK_SKIP_ROWS, "GL_UNPACK_SKIP_ROWS", 0},
        {GL_UNPACK_SKIP_PIXELS, "GL_UNPACK_SKIP_PIXELS", 0},
        {GL_UNPACK_SKIP_IMAGES, "GL_UNPACK_SKIP_IMAGES", 0},
        {GL_UNPACK_ALIGNMENT, "GL_UNPACK_ALIGNMENT", 4},
        {GL_PACK_SWAP_BYTES, "GL_PACK_SWAP_BYTES", GL_FALSE},
        {GL_PACK_LSB_FIRST, "GL_PACK_LSB_FIRST", GL_FALSE},
        {GL_PACK_ROW_LENGTH, "GL_PACK_ROW_LENGTH", 0},
        {GL_PACK_IMAGE_HEIGHT, "GL_PACK_IMAGE_HEIGHT", 0},
        {GL_PACK_SKIP_ROWS, "GL_PACK_SKIP_ROWS", 0},
        {GL_PACK_SKIP_PIXELS, "GL_PACK_SKIP_PIXELS", 0},
        {GL_PACK_SKIP_IMAGES, "GL_PACK_SKIP_IMAGES", 0},
        {GL_PACK_ALIGNMENT, "GL_PACK_ALIGNMENT", 4},
    };
    GLint m_unpackBuffer = 0;
    GLint m_packBuffer = 0;
    GLboolean m_colorMask[4] = {GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE};
    GLint m_activeTexture = GL_TEXTURE0;
    GLint m_samplers[kSamplerUnits] = {};
    const bool m_active;
};

} // namespace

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

bool VideoLayer::readyForGL() {
    const GpuPlayerSlot::Answer answer = m_playerSlot.ask(false);
    m_noPlayerSlot = answer == GpuPlayerSlot::Answer::No;
    if (!m_noPlayerSlot)
        return answer == GpuPlayerSlot::Answer::Yes;
    // Layers of slides far away may be about to free one. A layer that is shown can only wait for
    // those of layers that were removed.
    const auto now = std::chrono::steady_clock::now();
    if (m_waitingForSlotSince == std::chrono::steady_clock::time_point{})
        m_waitingForSlotSince = now;
    return (shouldUpdate() && !LayerGraveyard::closesPlayers()) || now - m_waitingForSlotSince > std::chrono::seconds(4);
}

void VideoLayer::initializeGL() {
    m_waitingForSlotSince = {};
    const bool hasSlot = !std::exchange(m_noPlayerSlot, false) && m_playerSlot.acquire(m_mainVideo);
    const bool wasOnCpuOnly = m_data.decodeOnCpuOnly.exchange(!hasSlot);
    if (m_data.decodeOnCpuOnly != wasOnCpuOnly)
        mpv::qt::set_property(m_data.handle, QStringLiteral("gpu-hwdec-interop"),
                              wasOnCpuOnly ? QStringLiteral("auto") : QStringLiteral("no"), m_data.loggingOn);
    if (m_data.decodeOnCpuOnly) {
        mpv::qt::set_property(m_data.handle, QStringLiteral("hwdec"), QStringLiteral("no"), m_data.loggingOn);
        sgct::Log::Warning(std::format("Too many videos are loaded on this computer for the graphics driver. '{}' is "
            "decoded on the CPU. Turn off preloading of all layers, or use fewer videos per slide.", filepath()));
    }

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
    int created;
    {
        MpvGlDefaultState defaultState(isMaster());
        created = mpv_render_context_create(&m_data.renderContext, m_data.handle, params);
    }
    m_playerSlot.created();
    if (created < 0) {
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
        // Stop while the video output is still valid. Detaching a playing VO
        // makes mpv try to reinitialize it and report a spurious load failure.
        if (m_data.mpvInitialized && m_data.handle) {
            m_data.intentionalStop = true;
            const char *stop[] = { "stop", nullptr };
            mpv_command(m_data.handle, stop);
        }
        mpv_render_context_set_update_callback(m_data.renderContext, nullptr, nullptr);
        {
            MpvGlSync::FreeScope fenceScope(m_mpvFences);
            mpv_render_context_free(m_data.renderContext);
        }
        m_data.renderContext = nullptr;
    }
    m_playerSlot.release();

    // End Mpv running on separate thread
    MpvLayer::cleanup();
    deleteVideoTextures();
}

void VideoLayer::deleteVideoTextures() {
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

void VideoLayer::releaseGL() {
    if (!m_data.mpvInitializedGL)
        return;
    const std::lock_guard<std::mutex> updateLock(m_updateMutex);
    const std::lock_guard<std::mutex> frameLock(m_updateFrameMutex);
    m_data.mpvInitializedGL = false;
    mpv_render_context_set_update_callback(m_data.renderContext, nullptr, nullptr);
    {
        MpvGlSync::FreeScope fenceScope(m_mpvFences);
        mpv_render_context_free(m_data.renderContext);
    }
    m_data.renderContext = nullptr;
    m_playerSlot.release();
    deleteVideoTextures();
    // The next file gets new textures, also if it has the same size.
    m_data.fboWidth = 0;
    m_data.fboHeight = 0;
}

void VideoLayer::releasePlayer() {
    using namespace std::chrono_literals;
    // Another window still shows it.
    if (!m_data.mpvInitializedGL || shouldUpdateFrame())
        return;
    const auto now = std::chrono::steady_clock::now();
    if (m_releaseAskedAt == std::chrono::steady_clock::time_point{}) {
        m_releaseAskedAt = now;
        m_releaseUnloadedAt = {};
        return;
    }
    // Not during the slide change that asked for it.
    if (now - m_releaseAskedAt < 1s)
        return;
    if (m_releaseUnloadedAt == std::chrono::steady_clock::time_point{}) {
        closeForRelease();
        m_releaseUnloadedAt = now;
        return;
    }
    if (!readyToReleaseGL(m_releaseUnloadedAt, 100ms))
        return;
    releaseGL();
    m_releaseAskedAt = {};
    sgct::Log::Info(std::format("Released the video player of '{}' ({:.1f} ms)", filepath(),
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - now).count()));
}

bool VideoLayer::readyToReleaseGL(std::chrono::steady_clock::time_point closedAt, std::chrono::milliseconds gap) {
    using namespace std::chrono_literals;
    // Closing the file takes mpv up to 0.6 s, as its video output still waits for the last frames
    // to be drawn. The render thread must not wait for that, so look again on the next frame. One
    // player at a time, so that releasing many never holds up the picture.
    static std::chrono::steady_clock::time_point lastRelease{};
    const auto now = std::chrono::steady_clock::now();
    if ((!m_data.playerIdle && now - closedAt < 3s) || now - lastRelease < gap)
        return false;
    {
        const std::lock_guard<std::mutex> lock(m_readMutex);
        if (m_readHolds[0] > 0 || m_readHolds[1] > 0)
            return false;
    }
    lastRelease = now;
    return true;
}

bool VideoLayer::readyToClose() {
    using namespace std::chrono_literals;
    if (m_closeAskedAt == std::chrono::steady_clock::time_point{}) {
        m_closeAskedAt = std::chrono::steady_clock::now();
        closeForRelease();
    }
    if (!m_data.mpvInitializedGL)
        return true;
    // Quicker one after the other than in releasePlayer(): new layers can wait for the players.
    if (!readyToReleaseGL(m_closeAskedAt, 30ms))
        return false;
    releaseGL();
    return true;
}

void VideoLayer::releaseGraphics() {
    MpvLayer::releaseGraphics();
    if (!m_data.mpvInitializedGL)
        return;
    // Streams have no position to continue from.
    if (!m_data.isStream && !m_data.loadedFile.empty())
        m_resume = {m_data.loadedFile, position()};
    closeForRelease();
    releaseGL();
    m_releaseAskedAt = {};
}

void VideoLayer::update(bool updateRendering) {
    m_releaseAskedAt = {};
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
        int block = 0; // see mpv::qt::set_frame_timing()

        mpv_render_param params[] = {
            {MPV_RENDER_PARAM_OPENGL_FBO, &mpfbo},
            {MPV_RENDER_PARAM_BLOCK_FOR_TARGET_TIME, &block},
            {MPV_RENDER_PARAM_FLIP_Y, &flip_y},
            {MPV_RENDER_PARAM_INVALID, nullptr}};
        // Check before rendering. A seek completing during this draw cannot
        // make a texture of the previous picture ready to show.
        const bool publish = m_renderedLoadCount == m_data.loadCount || m_data.rejoinPicture.canPublish();
        {
            MpvGlDefaultState defaultState(isMaster());
            MpvGlSync::RenderScope fenceScope(m_mpvFences);
            mpv_render_context_render(m_data.renderContext, params);
        }
        m_redrawNeeded = false;
        if (publish)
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
