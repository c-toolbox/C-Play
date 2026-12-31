/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "vulkanvideolayer.h"
#include <utils/backgroundtasks.h>

#include <vkengine/vkengineloader.h>
#include <sgct/opengl.h>
#include <sgct/sgct.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <format>

namespace vk = cplay::vkengine;
namespace gli = cplay::glinterop;

namespace {

struct GLFormat {
    unsigned int internalFormat;
    unsigned int type;
};

GLFormat glFormatFor(int pixelFormat) {
    switch (pixelFormat) {
    case CPVK_FMT_RGBA16:
        return {GL_RGBA16, GL_UNSIGNED_SHORT};
    case CPVK_FMT_RGBAF16:
        return {GL_RGBA16F, GL_HALF_FLOAT};
    case CPVK_FMT_RGB10A2:
        return {GL_RGB10_A2, GL_UNSIGNED_INT_2_10_10_10_REV};
    default:
        return {GL_RGBA8, GL_UNSIGNED_BYTE};
    }
}

// The 2 alpha bits of RGB10A2 frames are opaque padding: sampled as 1 in any case.
void setVideoSwizzle(int pixelFormat) {
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_A, pixelFormat == CPVK_FMT_RGB10A2 ? GL_ONE : GL_ALPHA);
}

constexpr unsigned int kReadLayout = gli::LAYOUT_SHADER_READ_ONLY;

} // namespace

VulkanVideoLayer::VulkanVideoLayer(gl_adress_func_v1 opa, bool allowDirectRendering, bool loggingOn, std::string logLevel,
                                   MpvLayer::onFileLoadedCallback flc)
    : VideoLayer(opa, allowDirectRendering, loggingOn, logLevel, flc) {
    m_status.struct_size = sizeof(m_status);
}

VulkanVideoLayer::~VulkanVideoLayer() {
    // GL first: held frames go back to the engine and the mapped buffers are detached from it.
    releaseGLResources();
    destroyPlayer();
}

bool VulkanVideoLayer::usingVulkanEngine() const {
    return m_useVulkan;
}

bool VulkanVideoLayer::usingGpuInterop() const {
    return m_useVulkan && m_interopMode;
}

bool VulkanVideoLayer::telemetryEngineSample(TelemetryEngineSample &sample) const {
    if (!m_useVulkan || !m_player)
        return false;
    sample.framesPresented = m_status.frames_presented;
    sample.framesDropped = m_status.frames_dropped;
    sample.bytesRead = m_status.bytes_read;
    sample.hwDecoding = m_status.hw_decoding != 0;
    sample.gpuInterop = m_interopMode;
    sample.codec = std::string(m_status.codec, strnlen(m_status.codec, sizeof(m_status.codec)));
    sample.width = m_status.width;
    sample.height = m_status.height;
    sample.nominalFps = m_status.fps;
    switch (m_status.pixel_format) {
    case CPVK_FMT_RGBA8: sample.outputFormat = "rgba8"; break;
    case CPVK_FMT_RGBA16: sample.outputFormat = "rgba16"; break;
    case CPVK_FMT_RGBAF16: sample.outputFormat = "rgbaf16"; break;
    case CPVK_FMT_RGB10A2: sample.outputFormat = "rgb10a2"; break;
    default: break;
    }
    {
        std::lock_guard<std::mutex> lock(m_routeMutex);
        sample.file = m_routedPath;
    }
    return true;
}

// --- direct drive -----------------------------------------------------------------------------

void VulkanVideoLayer::initializeAndLoad(std::string filePath) {
    // Starts mpv (render context included) without a file; the routing decides who loads it.
    VideoLayer::initializeAndLoad("");
    loadFile(filePath);
}

void VulkanVideoLayer::loadFile(std::string filePath, bool reload) {
    m_direct = true;
    if (filePath.empty() || (filePath == m_requestedPath && !reload))
        return;
    m_requestedPath = filePath;
    m_reloadPending = m_reloadPending || reload;
}

MpvLayer::LoadProgress VulkanVideoLayer::loadProgress() {
    {
        std::lock_guard<std::mutex> lock(m_routeMutex);
        if (m_routePending || (m_direct && m_requestedPath != m_routedPath))
            return LoadProgress::Loading;
    }
    if (m_useVulkan)
        return m_vkFailed ? LoadProgress::Failed : (m_vkReady ? LoadProgress::Ready : LoadProgress::Loading);
    return MpvLayer::loadProgress();
}

std::string VulkanVideoLayer::requestedPath() const {
    return m_direct ? m_requestedPath : mediaPath();
}

std::string VulkanVideoLayer::effectiveFilePath() const {
    std::lock_guard<std::mutex> lock(m_routeMutex);
    // While the routing is decided m_useVulkan is false, so mpv opens the file already (most
    // files stay on mpv). Once the Vulkan engine takes the video, mpv plays only its audio (or
    // nothing).
    if (m_useVulkan)
        return m_companionPath;
    return VideoLayer::effectiveFilePath();
}

std::vector<std::string> VulkanVideoLayer::loadFileOptions(const std::string &filePath) const {
    if (m_useVulkan && !m_companionPath.empty() && filePath == m_companionPath) {
        if (filePath == m_data.audioFile.get())
            return {}; // the separate audio file itself
        // The video file for its audio: embedded tracks and the audio-file-auto files.
        return {"vid=no"};
    }
    return VideoLayer::loadFileOptions(filePath);
}

// --- routing ----------------------------------------------------------------------------------

void VulkanVideoLayer::tick() {
    const std::string path = requestedPath();
    bool decided = false;
    bool speculate = false;
    Decision immediate;
    {
        std::lock_guard<std::mutex> lock(m_routeMutex);
        const bool reload = m_reloadPending;
        m_reloadPending = false;
        if (path != m_routedPath || reload) {
            m_routedPath = path;
            m_engineOpened = false;
            m_routePending = false;
            m_companionPath.clear();
            m_companionApplied = false;
            m_speculativePath.clear();
            immediate.path = path;
            if (m_useVulkan) {
                // Stop the previous file at once; the GL resources are kept in case the next
                // file plays on the engine too (applyDecision() frees them otherwise).
                m_useVulkan = false;
                if (m_player)
                    vk::api()->close(m_player);
            }
            m_vkReady = false;
            m_vkFailed = false;
            if (path.empty() || path == m_failedPath || !vk::enabled()) {
                decided = true; // mpv (or nothing)
            } else {
                // Reads the container header and loads the engine if the file needs it; slow
                // storage and the DLL load must not stall the render loop, so on a worker. A
                // check that still runs for the file before is left alone.
                m_routePending = true;
                auto result = std::make_shared<std::promise<Decision>>();
                m_routeFuture = result->get_future();
                runInBackground("Vulkan engine check", [path, result] {
                    Decision d;
                    d.path = path;
                    try {
                        d.vulkan = vk::shouldUseVulkanEngine(path, d.codec);
                    } catch (const std::exception &e) {
                        sgct::Log::Warning(std::format("Could not check {} for the Vulkan engine: {}", path, e.what()));
                    }
                    result->set_value(std::move(d));
                });
                // Meanwhile mpv opens the file, as most files play on it. Slide layers: the
                // update() that follows loads effectiveFilePath(), which is this file now.
                speculate = m_direct;
            }
        } else if (m_routePending && m_routeFuture.valid()
                   && m_routeFuture.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
            immediate = m_routeFuture.get();
            m_routePending = false;
            decided = immediate.path == m_routedPath;
        }
    }
    if (speculate) {
        // m_useVulkan is false: loaded with mpv's own options (video included).
        MpvLayer::loadFile(path, true);
        m_speculativePath = path;
    }
    if (decided)
        applyDecision(immediate);

    if (!m_useVulkan)
        return;

    const vk::Api *api = vk::api();
    if (!m_player && !createPlayer()) {
        switchToMpv("could not create a player");
        return;
    }
    if (!m_engineOpened) {
        api->open(m_player, m_routedPath.c_str());
        api->set_eof_mode(m_player, m_data.eofMode < 0 ? CPVK_EOF_LOOP : m_data.eofMode.load());
        api->set_loop_range(m_player, m_data.loopTimeA, m_data.loopTimeB,
                            m_data.loopTimeEnabled && m_data.eofMode == CPVK_EOF_LOOP);
        api->set_paused(m_player, m_data.mediaIsPaused ? 1 : 0);
        m_engineOpened = true;
        m_lastEnginePos = 0.0;
    }

    api->get_status(m_player, &m_status);
    if (m_status.failed) {
        m_vkFailed = true;
        if (vk::config().fallbackToMpv) {
            switchToMpv(m_status.error);
            return;
        }
    }
    m_position = m_status.position;
    m_duration = m_status.duration;
    m_vkReady = m_status.opened != 0;
    // Pause at end of file (eof mode 0), as mpv's keep-open does; the companion audio too.
    if (m_status.paused && !m_data.mediaIsPaused) {
        if (!m_companionPath.empty())
            VideoLayer::setTimePause(true, false);
        else
            m_data.mediaIsPaused = true;
    }
    updateCompanion();
}

void VulkanVideoLayer::applyDecision(const Decision &decision) {
    // mpv opened this file while the routing was decided (direct drive).
    const bool mpvHasIt = !decision.path.empty() && m_speculativePath == decision.path
                          && MpvLayer::loadedFile() == decision.path;
    m_speculativePath.clear();
    if (decision.vulkan) {
        sgct::Log::Info(std::format("Video layer {}: {} ({}) plays on the Vulkan engine", identifier(),
                                    decision.path, decision.codec));
        // updateCompanion() (in tick()) turns mpv into the audio companion, or unloads it.
        m_useVulkan = true;
        m_catchUp.cancel(); // the engine follows the master's clock by itself
        return;
    }
    // This file plays on mpv: stop the engine and free its GL resources (large for 8K).
    m_useVulkan = false;
    if (m_player)
        vk::api()->close(m_player);
    releaseGLResources();
    {
        std::lock_guard<std::mutex> lock(m_routeMutex);
        m_companionPath.clear();
        m_companionApplied = false;
    }
    // Direct drive: mpv loads it now, unless it is loading it already. Reload, as mpv may hold
    // this file as audio-only companion.
    if (m_direct && !decision.path.empty() && !mpvHasIt)
        MpvLayer::loadFile(decision.path, true);
}

void VulkanVideoLayer::switchToMpv(const std::string &reason) {
    std::string path;
    {
        std::lock_guard<std::mutex> lock(m_routeMutex);
        path = m_routedPath;
        m_failedPath = path;
        m_companionPath.clear();
        m_companionApplied = false;
    }
    sgct::Log::Warning(std::format("Video layer {}: Vulkan engine failed on {} ({}), playing it on mpv", identifier(),
                                   path, reason));
    if (m_player)
        vk::api()->close(m_player);
    releaseGLResources();
    m_useVulkan = false;
    m_vkReady = false;
    m_vkFailed = false;
    unload(); // mpv may hold the file as audio-only companion (vid=no)
    if (m_direct && !path.empty())
        MpvLayer::loadFile(path, true);
}

bool VulkanVideoLayer::createPlayer() {
    const vk::Api *api = vk::api();
    if (!api)
        return false;
    cpvk_config config = vk::playerConfig();
    config.external_buffers = 1; // host fallback: frames go straight into our pixel unpack buffers
    if (vk::config().gpuInterop) {
        if (!m_glInteropLoaded) {
            m_gl.getIntegerv = reinterpret_cast<decltype(m_gl.getIntegerv)>(glGetIntegerv);
            auto procAddress = m_openglProcAdr;
            m_glInteropLoaded = procAddress && m_gl.load([procAddress](const char *name) { return procAddress(nullptr, name); });
            if (!m_glInteropLoaded)
                sgct::Log::Warning("Vulkan engine: no GL_EXT_memory_object_win32/GL_EXT_semaphore_win32, frames go through host memory");
        }
        if (m_glInteropLoaded) {
            config.gpu_interop = m_glInteropFailed ? 0 : 1;
            m_gl.deviceUuid(config.device_uuid); // selects the OpenGL GPU, also without interop
        }
    }
    m_player = api->create(&config);
    return m_player != nullptr;
}

void VulkanVideoLayer::destroyPlayer() {
    if (m_player) {
        vk::api()->destroy(m_player);
        m_player = nullptr;
    }
    m_lastFramePts = -1.0;
}

// --- companion mpv (audio) and clocks ---------------------------------------------------------

std::string VulkanVideoLayer::companionTarget() const {
    if (!m_data.audioEnabled)
        return {};
    if (!m_data.audioFile.empty())
        return m_data.audioFile;
    if (m_data.loadAudioInVidFolder || vk::config().embeddedAudio)
        return m_routedPath;
    return {};
}

void VulkanVideoLayer::updateCompanion() {
    const std::string target = companionTarget();
    // The first call for a file always applies: mpv opened the file with its video while the
    // routing was decided.
    if (m_companionApplied && target == m_companionPath)
        return;
    {
        std::lock_guard<std::mutex> lock(m_routeMutex);
        m_companionPath = target;
        m_companionApplied = true;
    }
    if (target.empty())
        sgct::Log::Info(std::format("Video layer {}: no audio next to the Vulkan engine, mpv idle", identifier()));
    else
        sgct::Log::Info(std::format("Video layer {}: mpv plays the audio ({}) next to the Vulkan engine", identifier(), target));
    if (m_direct) {
        if (target.empty()) {
            unload();
        } else {
            MpvLayer::loadFile(target, true);
            VideoLayer::setTimePosition(m_status.position, true);
        }
    } else if (!target.empty() && target == MpvLayer::loadedFile()) {
        // Slide layers: MpvLayer::update() loads effectiveFilePath() itself, but not a file mpv
        // has already, which it opened with video while the routing was decided: vid=no now.
        MpvLayer::loadFile(target, true);
    }
}

double VulkanVideoLayer::loopLength() const {
    if (m_data.loopTimeEnabled && m_data.loopTimeB > m_data.loopTimeA)
        return m_data.loopTimeB - m_data.loopTimeA;
    return m_status.duration;
}

void VulkanVideoLayer::syncEngineToMaster(double target, bool dirty, bool paused) {
    const vk::Api *api = vk::api();
    if (!m_player)
        return;
    if (dirty) {
        api->seek(m_player, target);
        m_lastEnginePos = target;
        return;
    }
    if (!m_status.opened || m_status.eof)
        return;
    if (paused) {
        // A paused clock cannot be nudged: show the master's frame by seeking to it, so a
        // seek while paused is followed even when it did not arrive as a dirty time (the
        // engine ignores repeats of the same paused target).
        const double halfFrame = m_status.fps > 0.0 ? 0.5 / m_status.fps : 0.02;
        if (std::abs(target - m_status.position) > halfFrame) {
            api->seek(m_player, target);
            m_lastEnginePos = target;
        }
        return;
    }
    double drift = target - m_status.position;
    // Across a loop restart the two clocks are a loop length apart, not out of sync.
    const double length = loopLength();
    if (m_data.eofMode == CPVK_EOF_LOOP && length > 0.0) {
        while (drift > length / 2.0)
            drift -= length;
        while (drift < -length / 2.0)
            drift += length;
    }
    const vk::Config &config = vk::config();
    if (std::abs(drift) > config.syncSeekThreshold)
        api->seek(m_player, target);
    else if (std::abs(drift) > config.syncDriftThreshold)
        api->adjust_clock(m_player, drift);
}

// The engine clock runs on wall time and clock nudges keep a node's position near the master's
// even while no frame comes out, so a stalled engine never drifts far enough to be seeked. A
// seek restarts the timeline (queued frames, loop generations, a decoder waiting at the end).
void VulkanVideoLayer::checkEngineStall(double target, bool seeked) {
    const auto now = std::chrono::steady_clock::now();
    const double timeout = vk::config().stallTimeout;
    const bool progressed = m_status.frames_presented != m_stallPresented;
    m_stallPresented = m_status.frames_presented;
    if (progressed)
        m_stallBackoff = 1.0;
    // Frames are expected only while playing before the end, and taken only while rendering.
    const bool expecting = timeout > 0.0 && m_player && m_status.opened && !m_status.paused && !m_status.eof
                           && !m_data.mediaIsPaused && now - m_lastRenderAttempt < std::chrono::milliseconds(250);
    if (seeked || progressed || !expecting) {
        m_stallSince = now;
        return;
    }
    const double frameDur = m_status.fps > 0.0 ? 1.0 / m_status.fps : 0.04;
    const double limit = std::max(timeout, 4.0 * frameDur) * m_stallBackoff;
    if (std::chrono::duration<double>(now - m_stallSince).count() < limit)
        return;
    sgct::Log::Warning(std::format("Video layer {}: Vulkan engine stalled ({:.1f} s without a new frame, {} dropped "
                                   "so far), restarting at {:.3f} s",
                                   identifier(), limit, m_status.frames_dropped, target));
    vk::api()->seek(m_player, target);
    m_lastEnginePos = target;
    m_stallSince = now;
    // A restart that brings no frame either (e.g. a slow first frame) waits longer next time.
    m_stallBackoff = std::min(m_stallBackoff * 2.0, 8.0);
}

void VulkanVideoLayer::syncCompanionClock() {
    if (m_companionPath.empty() || !m_player || !m_status.opened || MpvLayer::loadProgress() != LoadProgress::Ready)
        return;
    const double enginePos = m_status.position;
    // The video restarted its loop: the audio restarts with it (it may be longer or shorter).
    const bool wrapped = m_data.eofMode == CPVK_EOF_LOOP && enginePos + 0.5 < m_lastEnginePos;
    m_lastEnginePos = enginePos;
    const auto now = std::chrono::steady_clock::now();
    if (wrapped) {
        VideoLayer::setTimePosition(enginePos, true);
        m_lastCompanionSync = now;
        return;
    }
    if (m_data.mediaIsPaused || now - m_lastCompanionSync < std::chrono::milliseconds(250))
        return;
    m_lastCompanionSync = now;

    const double audioPos = VideoLayer::position();
    const double audioDuration = VideoLayer::duration();
    if (audioDuration > 0.0 && audioPos >= audioDuration - 0.1)
        return; // the audio ended before the video
    double drift = audioPos - enginePos;
    const double length = loopLength();
    if (m_data.eofMode == CPVK_EOF_LOOP && length > 0.0) {
        while (drift > length / 2.0)
            drift -= length;
        while (drift < -length / 2.0)
            drift += length;
    }
    const vk::Config &config = vk::config();
    if (std::abs(drift) > config.syncSeekThreshold) {
        VideoLayer::setTimePosition(enginePos, true);
    } else if (isMaster() && std::abs(drift) > config.syncDriftThreshold) {
        // Master: the video follows the audio clock. Nodes follow the master instead.
        vk::api()->adjust_clock(m_player, drift);
    }
}

// --- lifecycle --------------------------------------------------------------------------------

void VulkanVideoLayer::cleanup() {
    releaseGLResources();
    destroyPlayer();
    VideoLayer::cleanup();
}

void VulkanVideoLayer::closeSlowParts() {
    destroyPlayer(); // closeForRelease() has taken the OpenGL parts from it
    VideoLayer::closeSlowParts();
}

void VulkanVideoLayer::closeForRelease() {
    releaseGLResources();
    {
        // tick() decides again which engine plays the file.
        std::lock_guard<std::mutex> lock(m_routeMutex);
        m_useVulkan = false;
        m_vkReady = false;
        m_vkFailed = false;
        m_routePending = false;
        m_engineOpened = false;
        m_companionPath.clear();
        m_companionApplied = false;
        m_reloadPending = true;
        if (m_player)
            vk::api()->close(m_player);
    }
    VideoLayer::closeForRelease();
}

void VulkanVideoLayer::update(bool updateRendering) {
    tick();
    if (!m_useVulkan) {
        VideoLayer::update(updateRendering);
        return;
    }

    // Nodes: the decoded master state, before MpvLayer::update() consumes it.
    const bool node = !isMaster();
    const bool dirty = node && m_data.timeIsDirty;
    const double target = m_data.timeToSet;
    const bool shouldPause = m_data.mediaShouldPause;

    // mpv: the companion audio (or idle), the synced layer properties and the pause state,
    // which reach the engine through setTimePause()/setEOFMode()/setLoopTime(). Seeks of the
    // engine are applied below, once.
    m_suppressEngineSeek = true;
    VideoLayer::update(false);
    m_suppressEngineSeek = false;

    if (node)
        syncEngineToMaster(target, dirty, shouldPause);
    syncCompanionClock();
    checkEngineStall(node ? target : m_status.position, dirty);

    if (updateRendering)
        updateFrame();
}

void VulkanVideoLayer::updateFrame() {
    if (m_direct) {
        // Direct drive: no update() calls; the setters already applied this frame's state.
        tick();
        if (m_useVulkan) {
            if (!isMaster() && !m_data.freeRunning)
                syncEngineToMaster(m_data.timePos, false, m_data.mediaIsPaused);
            syncCompanionClock();
            checkEngineStall(isMaster() ? m_status.position : m_data.timePos.load(), false);
        }
    }
    if (!m_useVulkan) {
        VideoLayer::updateFrame();
        return;
    }
    renderVulkanFrame();
}

bool VulkanVideoLayer::ready() const {
    if (m_useVulkan)
        return m_vkReady;
    {
        std::lock_guard<std::mutex> lock(m_routeMutex);
        if (m_routePending)
            return false;
    }
    return VideoLayer::ready();
}

bool VulkanVideoLayer::renderingIsOn() const {
    if (m_useVulkan)
        return true;
    return VideoLayer::renderingIsOn();
}

void VulkanVideoLayer::collectLoadStatus() {
    {
        // mpv may be opening a file the Vulkan engine takes over (and mpv may not decode it):
        // no verdict until the routing is decided.
        std::lock_guard<std::mutex> lock(m_routeMutex);
        if (m_routePending)
            return;
    }
    if (!m_useVulkan) {
        VideoLayer::collectLoadStatus();
        return;
    }
    std::string path;
    {
        std::lock_guard<std::mutex> lock(m_routeMutex);
        path = m_routedPath;
    }
    if (m_status.failed)
        setLoadError(path, std::string("Vulkan engine: ") + m_status.error);
    else if (m_status.opened)
        clearLoadError();
}

// --- playback state ---------------------------------------------------------------------------

double VulkanVideoLayer::position() {
    if (m_useVulkan)
        return m_position;
    return VideoLayer::position();
}

std::optional<double> VulkanVideoLayer::leadOverMaster() {
    // The engine follows the master's clock, on every node.
    return m_useVulkan ? std::nullopt : VideoLayer::leadOverMaster();
}

cplay::sync::VideoTiming VulkanVideoLayer::videoTiming() const {
    if (m_useVulkan)
        return { m_status.duration, m_status.fps };
    return VideoLayer::videoTiming();
}

double VulkanVideoLayer::duration() {
    if (m_useVulkan)
        return m_duration;
    return VideoLayer::duration();
}

double VulkanVideoLayer::remaining() {
    if (m_useVulkan)
        return std::max(0.0, m_duration - m_position);
    return VideoLayer::remaining();
}

bool VulkanVideoLayer::hasAudio() const {
    if (m_useVulkan) {
        // May be called from the GUI thread while the render thread changes the companion.
        std::lock_guard<std::mutex> lock(m_routeMutex);
        if (m_companionPath.empty())
            return false; // the Vulkan engine plays video only
    }
    return VideoLayer::hasAudio();
}

void VulkanVideoLayer::setEOFMode(int eofMode) {
    VideoLayer::setEOFMode(eofMode); // mpv (companion) and m_data
    if (m_useVulkan && m_player) {
        vk::api()->set_eof_mode(m_player, eofMode < 0 ? CPVK_EOF_LOOP : eofMode);
        vk::api()->set_loop_range(m_player, m_data.loopTimeA, m_data.loopTimeB,
                                  m_data.loopTimeEnabled && eofMode == CPVK_EOF_LOOP);
    }
}

void VulkanVideoLayer::setTimePause(bool paused, bool updateTime) {
    if (!m_useVulkan) {
        VideoLayer::setTimePause(paused, updateTime);
        return;
    }
    const bool changed = paused != m_data.mediaIsPaused;
    if (!m_companionPath.empty())
        VideoLayer::setTimePause(paused, updateTime); // the audio
    else
        m_data.mediaIsPaused = paused;
    if (!changed || !m_player)
        return; // a new file opens with the current state
    vk::api()->set_paused(m_player, paused ? 1 : 0);
    if (paused) {
        sgct::Log::Info("Media paused (Vulkan engine).");
        if (updateTime && !m_suppressEngineSeek)
            vk::api()->seek(m_player, m_data.timePos);
    } else {
        sgct::Log::Info("Media playing (Vulkan engine)...");
    }
}

void VulkanVideoLayer::setTimePosition(double timePos, bool updateTime) {
    if (!m_useVulkan) {
        VideoLayer::setTimePosition(timePos, updateTime);
        return;
    }
    if (!m_companionPath.empty())
        VideoLayer::setTimePosition(timePos, updateTime); // the audio
    else
        m_data.timePos = timePos;
    if (updateTime && m_player && !m_suppressEngineSeek) {
        vk::api()->seek(m_player, timePos);
        m_lastEnginePos = timePos;
    }
}

bool VulkanVideoLayer::seekSettledAt(double target) {
    if (!m_useVulkan)
        return VideoLayer::seekSettledAt(target);
    if (!m_player || !m_status.opened || m_status.failed)
        return true;
    if (m_status.duration > 0.0)
        target = std::min(target, m_status.duration);
    return m_lastFramePts >= 0.0 && std::abs(m_lastFramePts - target) <= kSeekSettledTolerance;
}

void VulkanVideoLayer::setLoopTime(double A, double B, bool enabled) {
    VideoLayer::setLoopTime(A, B, enabled);
    if (m_useVulkan && m_player)
        vk::api()->set_loop_range(m_player, A, B, enabled && m_data.eofMode == CPVK_EOF_LOOP);
}

// --- texture ----------------------------------------------------------------------------------

bool VulkanVideoLayer::vulkanTextureActive() const {
    return m_useVulkan && m_front >= 0 && !masterPlaceholderEnabled() && !noSignalImageEnabled();
}

int VulkanVideoLayer::textureIndex(unsigned int texId) const {
    if (texId == 0)
        return -1;
    for (size_t i = 0; i < m_textures.size(); ++i) {
        if (m_textures[i] == texId)
            return static_cast<int>(i);
    }
    return -1;
}

unsigned int VulkanVideoLayer::textureId() const {
    if (vulkanTextureActive()) {
        std::lock_guard<std::mutex> lock(m_vkReadMutex);
        const int front = m_front;
        if (front >= 0 && front < static_cast<int>(m_textures.size()))
            return m_textures[static_cast<size_t>(front)];
    }
    return VideoLayer::textureId();
}

void VulkanVideoLayer::waitForTexture() {
    // Both paths publish through BaseLayer's texture fence.
    VideoLayer::waitForTexture();
}

unsigned int VulkanVideoLayer::acquireTextureForRead() {
    if (!vulkanTextureActive())
        return VideoLayer::acquireTextureForRead();
    std::lock_guard<std::mutex> lock(m_vkReadMutex);
    const int index = m_front;
    if (index < 0 || index >= static_cast<int>(m_textures.size()))
        return VideoLayer::acquireTextureForRead();
    waitForTexture();
    m_vkReadHolds[static_cast<size_t>(index)]++;
    return m_textures[static_cast<size_t>(index)];
}

void VulkanVideoLayer::releaseTextureForRead(unsigned int texId) {
    {
        std::lock_guard<std::mutex> lock(m_vkReadMutex);
        const int i = textureIndex(texId);
        if (i >= 0 && m_vkReadHolds[static_cast<size_t>(i)] > 0) {
            auto &fences = m_vkReadFences[static_cast<size_t>(i)];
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
            m_vkReadHolds[static_cast<size_t>(i)]--;
            return;
        }
    }
    VideoLayer::releaseTextureForRead(texId);
}

unsigned int VulkanVideoLayer::textureInternalFormat() const {
    if (vulkanTextureActive())
        return m_glInternalFormat;
    return VideoLayer::textureInternalFormat();
}

int VulkanVideoLayer::width() const {
    if (vulkanTextureActive())
        return m_texWidth;
    return VideoLayer::width();
}

int VulkanVideoLayer::height() const {
    if (vulkanTextureActive())
        return m_texHeight;
    return VideoLayer::height();
}

// --- GL: shared -------------------------------------------------------------------------------

void VulkanVideoLayer::renderVulkanFrame() {
    std::lock_guard<std::mutex> lock(m_updateFrameMutex);
    if (!m_player)
        return;
    cpvk_status status{};
    status.struct_size = sizeof(status);
    vk::api()->get_status(m_player, &status);
    if (status.width <= 0 || status.height <= 0)
        return; // not opened yet
    m_lastRenderAttempt = std::chrono::steady_clock::now();

    if (status.interop) {
        if (ensureInteropResources(status))
            presentInteropFrame();
    } else {
        if (m_interopMode)
            releaseGLResources();
        serviceHostUploads(false);
        if (status.stride > 0 && ensureHostResources(status))
            uploadHostFrame();
    }
}

void VulkanVideoLayer::deleteTextures() {
    std::lock_guard<std::mutex> lock(m_vkReadMutex);
    for (auto &fences : m_vkReadFences) {
        for (GLsync fence : fences)
            glDeleteSync(fence);
    }
    m_vkReadFences.clear();
    m_vkReadHolds.clear();
    if (!m_textures.empty())
        glDeleteTextures(static_cast<GLsizei>(m_textures.size()), m_textures.data());
    m_textures.clear();
    for (InteropImage &im : m_interopImages) {
        if (im.memory)
            m_gl.deleteMemoryObjects(1, &im.memory);
        if (im.ready)
            m_gl.deleteSemaphores(1, &im.ready);
        if (im.done)
            m_gl.deleteSemaphores(1, &im.done);
    }
    m_interopImages.clear();
    m_interopMode = false;
    m_front = -1;
    m_frontSlot = -1;
    m_pendingReleases.clear();
    m_texWidth = 0;
    m_texHeight = 0;
    m_texFormat = 0;
}

void VulkanVideoLayer::releaseGLResources() {
    if (m_interopMode)
        releaseInteropFrames();
    if (!m_slots.empty()) {
        if (m_player) {
            serviceHostUploads(true);
            // Detach the mapped buffers from the engine before they go away.
            vk::api()->set_output_buffers(m_player, 0, nullptr, 0);
        }
        for (UploadSlot &slot : m_slots) {
            if (slot.fence)
                glDeleteSync(slot.fence);
            if (slot.pbo) {
                glBindBuffer(GL_PIXEL_UNPACK_BUFFER, slot.pbo);
                glUnmapBuffer(GL_PIXEL_UNPACK_BUFFER);
                glDeleteBuffers(1, &slot.pbo);
            }
        }
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
        m_slots.clear();
        m_slotBytes = 0;
    }
    deleteTextures();
}

// --- GL: zero-copy interop --------------------------------------------------------------------

bool VulkanVideoLayer::ensureInteropResources(const cpvk_status &status) {
    if (m_interopMode && status.interop_generation == m_interopGeneration)
        return true;
    // New images (first file, new filter graph, other size).
    return importInteropImages() && m_interopMode;
}

// Imports the engine's images not imported yet. The engine adds images within a generation
// (libplacebo's output frames, as it first uses them); a new generation replaces them all, and
// what we hold of the old one is handed back first. False when the import failed: the player
// is then restarted without interop.
bool VulkanVideoLayer::importInteropImages() {
    cpvk_interop_image images[32];
    uint32_t generation = 0;
    int w = 0;
    int h = 0;
    int format = 0;
    const int count = vk::api()->get_interop_images(m_player, &generation, &w, &h, &format, images, 32);
    if (!m_interopMode || generation != m_interopGeneration) {
        releaseGLResources();
        m_interopMode = true;
        m_interopGeneration = generation;
    }
    const int first = static_cast<int>(m_textures.size());
    if (count <= first)
        return true;

    const GLFormat glFormat = glFormatFor(format);
    {
        std::lock_guard<std::mutex> lock(m_vkReadMutex);
        while (glGetError() != GL_NO_ERROR) {
        }
        for (int i = first; i < count; ++i) {
            unsigned int tex = 0;
            InteropImage im;
            glGenTextures(1, &tex);
            m_gl.createMemoryObjects(1, &im.memory);
            const int dedicated = images[i].dedicated ? 1 : 0;
            m_gl.memoryObjectParameteriv(im.memory, gli::DEDICATED_MEMORY_OBJECT, &dedicated);
            m_gl.importMemoryWin32Handle(im.memory, images[i].memory_size, gli::HANDLE_TYPE_OPAQUE_WIN32,
                                         images[i].memory_handle);
            glBindTexture(GL_TEXTURE_2D, tex);
            glTexParameteri(GL_TEXTURE_2D, gli::TEXTURE_TILING, gli::OPTIMAL_TILING);
            m_gl.texStorageMem2D(GL_TEXTURE_2D, 1, glFormat.internalFormat, w, h, im.memory, 0);
            setVideoSwizzle(format);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            m_gl.genSemaphores(1, &im.ready);
            m_gl.importSemaphoreWin32Handle(im.ready, gli::HANDLE_TYPE_OPAQUE_WIN32, images[i].ready_semaphore);
            m_gl.genSemaphores(1, &im.done);
            m_gl.importSemaphoreWin32Handle(im.done, gli::HANDLE_TYPE_OPAQUE_WIN32, images[i].done_semaphore);
            m_textures.push_back(tex);
            m_interopImages.push_back(im);
            m_vkReadHolds.push_back(0);
            m_vkReadFences.emplace_back();
        }
        glBindTexture(GL_TEXTURE_2D, 0);
    }
    const GLenum error = glGetError();
    if (error != GL_NO_ERROR) {
        sgct::Log::Error(std::format("Vulkan engine: OpenGL import of the interop images failed (0x{:x}), "
                                     "restarting the file with host memory frames", error));
        deleteTextures();
        // A new player without interop; the file reopens on the next tick.
        m_glInteropFailed = true;
        destroyPlayer();
        m_engineOpened = false;
        return false;
    }
    m_texWidth = w;
    m_texHeight = h;
    m_texFormat = format;
    m_glInternalFormat = glFormat.internalFormat;
    if (first == 0)
        sgct::Log::Info(std::format("Vulkan engine: {}x{} frames shared with OpenGL in video memory (generation {})", w,
                                    h, generation));
    return true;
}

void VulkanVideoLayer::presentInteropFrame() {
    serviceInteropReleases();
    const vk::Api *api = vk::api();
    cpvk_frame frame{};
    if (!api->acquire_frame(m_player, &frame))
        return;
    const int index = frame.interop_image;
    // A frame of an image added since (or of a new generation): import first. A frame of the
    // current generation must not be released unshown: the engine takes its image back only
    // once OpenGL signaled done.
    if (static_cast<uint32_t>(frame.slot >> 8) != (m_interopGeneration & 0x7FFFFFu)
        || index >= static_cast<int>(m_textures.size())) {
        if (!importInteropImages())
            return; // the player is gone, and the frame with it
    }
    if (index < 0 || index >= static_cast<int>(m_textures.size())
        || static_cast<uint32_t>(frame.slot >> 8) != (m_interopGeneration & 0x7FFFFFu)) {
        api->release_frame(m_player, frame.slot); // of replaced images: ignored by the engine
        return;
    }
    {
        std::lock_guard<std::mutex> lock(m_vkReadMutex);
        InteropImage &im = m_interopImages[static_cast<size_t>(index)];
        unsigned int tex = m_textures[static_cast<size_t>(index)];
        // The GPU waits until the engine handed the image over (shared or blitted).
        m_gl.waitSemaphore(im.ready, 0, nullptr, 1, &tex, &kReadLayout);
        const int previous = m_front;
        if (previous >= 0 && previous != index)
            m_pendingReleases.push_back({previous, m_frontSlot});
        m_front = index;
        m_frontSlot = frame.slot;
        m_lastFramePts = frame.pts;
        publishTextureFence();
    }
    serviceInteropReleases();
}

void VulkanVideoLayer::serviceInteropReleases() {
    std::vector<int> released;
    {
        std::lock_guard<std::mutex> lock(m_vkReadMutex);
        std::erase_if(m_pendingReleases, [&](const PendingRelease &pending) {
            const size_t i = static_cast<size_t>(pending.image);
            if (i >= m_textures.size())
                return true;
            if (m_vkReadHolds[i] > 0)
                return false; // a LayerView still samples it
            // Reads from other windows' contexts finish before the engine writes again.
            for (GLsync fence : m_vkReadFences[i]) {
                glWaitSync(fence, 0, GL_TIMEOUT_IGNORED);
                glDeleteSync(fence);
            }
            m_vkReadFences[i].clear();
            unsigned int tex = m_textures[i];
            m_gl.signalSemaphore(m_interopImages[i].done, 0, nullptr, 1, &tex, &kReadLayout);
            released.push_back(pending.slot);
            return true;
        });
    }
    if (released.empty())
        return;
    glFlush(); // the signals must reach the GPU before the engine submits its waits
    for (int slot : released)
        vk::api()->release_frame(m_player, slot);
}

void VulkanVideoLayer::releaseInteropFrames() {
    if (!m_player)
        return;
    {
        std::lock_guard<std::mutex> lock(m_vkReadMutex);
        if (m_front >= 0)
            m_pendingReleases.push_back({m_front, m_frontSlot});
        m_front = -1;
        m_frontSlot = -1;
        for (int &holds : m_vkReadHolds)
            holds = 0; // the textures go away; late releases find no index
    }
    serviceInteropReleases();
}

// --- GL: host memory fallback -----------------------------------------------------------------

bool VulkanVideoLayer::ensureHostResources(const cpvk_status &status) {
    const size_t bytes = static_cast<size_t>(status.stride) * static_cast<size_t>(status.height);
    const size_t slotCount = static_cast<size_t>(vk::config().queueFrames);
    const bool texturesMatch = !m_textures.empty() && !m_interopMode && m_texWidth == status.width
                               && m_texHeight == status.height && m_texFormat == status.pixel_format;
    const bool slotsMatch = m_slots.size() == slotCount && m_slotBytes >= bytes;
    if (texturesMatch && slotsMatch)
        return true;

    // No frame of the engine may be held while its memory changes.
    serviceHostUploads(true);

    if (!texturesMatch) {
        deleteTextures();
        int maxTexSize = 0;
        glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maxTexSize);
        if (status.width > maxTexSize || status.height > maxTexSize) {
            sgct::Log::Error(std::format("Vulkan engine: {}x{} exceeds GL_MAX_TEXTURE_SIZE {} (set max_width/max_height)",
                                         status.width, status.height, maxTexSize));
            return false;
        }
        const GLFormat format = glFormatFor(status.pixel_format);
        std::lock_guard<std::mutex> lock(m_vkReadMutex);
        m_textures.assign(2, 0);
        m_vkReadHolds.assign(2, 0);
        m_vkReadFences.assign(2, {});
        glGenTextures(2, m_textures.data());
        for (unsigned int tex : m_textures) {
            glBindTexture(GL_TEXTURE_2D, tex);
            glTexImage2D(GL_TEXTURE_2D, 0, format.internalFormat, status.width, status.height, 0, GL_RGBA, format.type, nullptr);
            setVideoSwizzle(status.pixel_format);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_BASE_LEVEL, 0);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        }
        glBindTexture(GL_TEXTURE_2D, 0);
        m_front = -1;
        m_texWidth = status.width;
        m_texHeight = status.height;
        m_texFormat = status.pixel_format;
        m_glInternalFormat = format.internalFormat;
        sgct::Log::Info(std::format("Vulkan engine textures {}x{} (host memory upload)", status.width, status.height));
    }

    if (!slotsMatch) {
        // Persistently mapped pixel unpack buffers: the engine thread writes the frames into
        // them, the render thread only starts the GPU copy into the texture.
        std::vector<UploadSlot> slots(slotCount);
        std::vector<void *> pointers(slotCount, nullptr);
        const GLbitfield flags = GL_MAP_WRITE_BIT | GL_MAP_PERSISTENT_BIT | GL_MAP_COHERENT_BIT;
        bool ok = true;
        for (size_t i = 0; i < slotCount && ok; ++i) {
            glGenBuffers(1, &slots[i].pbo);
            glBindBuffer(GL_PIXEL_UNPACK_BUFFER, slots[i].pbo);
            glBufferStorage(GL_PIXEL_UNPACK_BUFFER, static_cast<GLsizeiptr>(bytes), nullptr, flags);
            slots[i].mapped = glMapBufferRange(GL_PIXEL_UNPACK_BUFFER, 0, static_cast<GLsizeiptr>(bytes), flags);
            pointers[i] = slots[i].mapped;
            ok = slots[i].mapped != nullptr;
        }
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
        if (!ok) {
            for (UploadSlot &slot : slots) {
                if (slot.pbo) {
                    if (slot.mapped) {
                        glBindBuffer(GL_PIXEL_UNPACK_BUFFER, slot.pbo);
                        glUnmapBuffer(GL_PIXEL_UNPACK_BUFFER);
                    }
                    glDeleteBuffers(1, &slot.pbo);
                }
            }
            glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
            sgct::Log::Error(std::format("Vulkan engine: could not map {} upload buffers of {} MB", slotCount,
                                         bytes / (1024 * 1024)));
            return false;
        }

        // Swap the engine over first (it waits for a frame being written), then free the old.
        vk::api()->set_output_buffers(m_player, static_cast<int>(slotCount), pointers.data(), bytes);
        std::swap(m_slots, slots);
        m_slotBytes = bytes;
        for (UploadSlot &slot : slots) {
            glBindBuffer(GL_PIXEL_UNPACK_BUFFER, slot.pbo);
            glUnmapBuffer(GL_PIXEL_UNPACK_BUFFER);
            glDeleteBuffers(1, &slot.pbo);
        }
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    }
    return true;
}

void VulkanVideoLayer::serviceHostUploads(bool waitAll) {
    for (UploadSlot &slot : m_slots) {
        if (!slot.fence)
            continue;
        const GLenum result = waitAll ? glClientWaitSync(slot.fence, GL_SYNC_FLUSH_COMMANDS_BIT, 1000000000ull)
                                      : glClientWaitSync(slot.fence, 0, 0);
        if (waitAll || result == GL_ALREADY_SIGNALED || result == GL_CONDITION_SATISFIED) {
            glDeleteSync(slot.fence);
            slot.fence = nullptr;
            if (m_player && slot.acquiredSlot >= 0)
                vk::api()->release_frame(m_player, slot.acquiredSlot);
            slot.acquiredSlot = -1;
        }
    }
}

void VulkanVideoLayer::uploadHostFrame() {
    const vk::Api *api = vk::api();
    cpvk_frame frame{};
    if (!api->acquire_frame(m_player, &frame))
        return;
    if (!frame.data || frame.slot < 0 || frame.slot >= static_cast<int>(m_slots.size()) || frame.width != m_texWidth
        || frame.height != m_texHeight || frame.pixel_format != m_texFormat || m_slots[static_cast<size_t>(frame.slot)].fence) {
        api->release_frame(m_player, frame.slot);
        return;
    }

    // Held while uploading and flipping, so another window never acquires the texture being
    // written, nor a texture id that does not match the published fence.
    std::lock_guard<std::mutex> lock(m_vkReadMutex);
    const int back = m_front < 0 ? 0 : 1 - m_front;
    if (m_vkReadHolds[static_cast<size_t>(back)] > 0) {
        // A LayerView samples the back texture right now: skip this frame.
        api->release_frame(m_player, frame.slot);
        return;
    }
    // Earlier samples of the back texture from other windows must finish first.
    for (GLsync fence : m_vkReadFences[static_cast<size_t>(back)]) {
        glWaitSync(fence, 0, GL_TIMEOUT_IGNORED);
        glDeleteSync(fence);
    }
    m_vkReadFences[static_cast<size_t>(back)].clear();

    UploadSlot &slot = m_slots[static_cast<size_t>(frame.slot)];
    const GLFormat format = glFormatFor(frame.pixel_format);
    GLint alignment = 4;
    glGetIntegerv(GL_UNPACK_ALIGNMENT, &alignment);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, slot.pbo);
    glBindTexture(GL_TEXTURE_2D, m_textures[static_cast<size_t>(back)]);
    // Rows are bottom-up already, like mpv's flipped FBO rendering.
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, frame.width, frame.height, GL_RGBA, format.type, nullptr);
    glBindTexture(GL_TEXTURE_2D, 0);
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    glPixelStorei(GL_UNPACK_ALIGNMENT, alignment);

    // The engine may reuse the slot memory once the GPU has read it (see serviceHostUploads()).
    slot.fence = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    slot.acquiredSlot = frame.slot;
    m_front = back;
    m_lastFramePts = frame.pts;
    publishTextureFence();
}
