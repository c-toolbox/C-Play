/*
 * SPDX-FileCopyrightText:
 * 2021-2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <sgct/opengl.h>
#include <sgct/sgct.h>
#define GLFW_INCLUDE_NONE
#include "application.h"
#include "audio/jackroutemirror.h"
#include "gridsettings.h"
#include <GLFW/glfw3.h>
#ifdef WIN32
#include <Windows.h>
#include <shellapi.h>
#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3native.h>
#endif // WIN32
#include <glm/glm.hpp>
#include <locale>
#include <layersrenderer.h>
#include <layers/baselayer.h>
#include <layers/imagelayer.h>
#include <layers/videolayer.h>
#ifdef VULKAN_ENGINE_SUPPORT
#include <layers/vulkanvideolayer.h>
#endif
#include <layers/textlayer.h>
#include <layers/texturelayer.h>
#ifdef DIRECTSHOW_LAYER
#include <layers/directshowlayer.h>
#endif
#ifdef CAPTURE_LAYER
#include <capture/capturelayer.h>
#endif
#include <capture/nodecaptureinventory.h>
#include <nodeaudio/clusterclock.h>
#include <nodeaudio/nodeaudioprotocol.h>
#include "audiosettings.h"
#include <layersmodel.h>
#include <QCoreApplication>
#ifdef WEB_LAYER
#include <QGuiApplication>
#include <QQuickWindow>
#include <QSurfaceFormat>
#include <QtWebEngineQuick/qtwebenginequickglobal.h>
#endif
#include <QFileInfo>
#include <QImage>
#include <KConfig>
#include <KConfigGroup>
#include <algorithm>
#include <cstring>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <memory>
#include <mutex>
#include <thread>
#include <slidesmodel.h>
#include <telemetry/nodetelemetry.h>
#include <telemetry/nodeloaderverifier.h>
#include <telemetry/nodeshutdowncoordinator.h>
#include <utils/logfilewriter.h>
#include <utils/nodeidentityconfig.h>
#include <utils/nodemediafolder.h>
#include <utils/synctestpattern.h>
#include <configmodel.h>

#ifdef MDK_SUPPORT
#include <mdk/global.h>
#endif

#ifdef MULTI_VIDEO_LAYER
#include <layers/multivideolayer.h>
#endif

#ifdef NDI_SUPPORT
#include <ndi/ndilayer.h>
#endif

#ifdef SPOUT_SUPPORT
#include <layers/spoutlayer.h>
#endif

#ifdef OMT_SUPPORT
#include <omt/omtlayer.h>
#endif

namespace {

bool allowDirectRendering = false;

std::string logFilePath = "";
std::string logLevel = "";
int nodeGeneralLogFileId = -1;
bool nodeGeneralLoggingApplied = false;
bool nodeGeneralLoggingInitialized = false;
std::string startupFile = "";
// Master: send its mpv configuration folder (the saved startup choice) to the nodes once.
bool mpvConfFolderNeedSync = false;

// The cluster configuration of this process, stored at file scope so the preWindow callback
// (a plain function pointer) can inspect which of this node's windows are fullscreen right
// before SGCT creates the windows. Fully qualified because "using namespace sgct;" appears
// later in this file.
sgct::config::Cluster clusterConfig;

// Framebuffer transparency is a creation-time choice. Keep the active mode separate
// from the master's requested mode, which is persisted on nodes for their next start.
bool nodeWindowContentBased = false;
// Set in postSyncPreDraw(): the background color fills the viewport in draw().
bool nodeBackgroundColorShown = false;
bool savedWindowContentBased = false;

// Node windows hidden by "hide instead of fading", indexed like thisNode().windows(), so
// fading up or leaving that mode shows exactly those again (the cluster configuration can
// hide windows too).
struct FadeHiddenWindow {
    bool hidden = false;
    bool renderWhileHidden = false; // the window's own setting, restored when it is shown
};
std::vector<FadeHiddenWindow> fadeHiddenWindows;
// Every node window is hidden by that mode (see throttleWhileHidden()).
bool nodeWindowsAllHidden = false;
float nodeDisplayRefreshRate = 60.f;
// Node: sync test pattern (see SyncTestPattern) and the late frames counted while it is on.
SyncTestPattern syncTestPattern;
uint32_t syncTestLateFrames = 0;
// Shows the pattern rendered for the background image, placed as that image.
std::shared_ptr<TextureLayer> syncTestLayer;

struct PendingLayerPacket {
    uint32_t id = 0;
    bool fullSync = false;
    int layerType = -1;
    std::vector<std::byte> payload;
};

std::mutex pendingLayerPacketsMutex;
std::vector<PendingLayerPacket> pendingLayerPackets;
bool pendingLayerPacketsAvailable = false;
bool pendingLayerPacketsFullSync = false;
bool pendingPreLoadLayers = false;
std::atomic_bool shuttingDown = false;

std::vector<std::shared_ptr<BaseLayer>> primaryLayers;
std::shared_ptr<ImageLayer> backgroundImageLayer;
std::shared_ptr<ImageLayer> foregroundImageLayer;
std::shared_ptr<ImageLayer> overlayImageLayer;
#ifdef MULTI_VIDEO_LAYER
std::shared_ptr<MultiVideoLayer> mainVideoLayer;
#elif defined(VULKAN_ENGINE_SUPPORT)
// Nodes: ProRes/ProRes RAW/APV on the Vulkan engine (the master UI keeps mpv).
std::shared_ptr<VulkanVideoLayer> mainVideoLayer;
#else
std::shared_ptr<VideoLayer> mainVideoLayer;
#endif
decltype(mainVideoLayer) secondVideoLayer;
int preparedVideoId = 0;
bool dissolving = false;
// Id of the master's main video load that mainVideoLayer opened last (0: none yet).
int mainVideoLoadId = 0;
// Id of the master's last waited-for seek this node reported as done (0: none yet), and the
// seek it checks now with the time it arrived: checked for at most 30 s (the master waits less).
int mainSeekReportedId = 0;
int mainSeekCheckedId = 0;
std::chrono::steady_clock::time_point mainSeekCheckStart{};

// What this node opens for the master's main video, resolved from the node media folder map
// (NodeMediaFolder) whenever loadedFile or the map changes.
struct NodeMainVideo {
    std::string loadedFile;   // the master's loadedFile this was resolved for
    std::string nodeMediaMap; // and its node media folder map
    std::string path;         // file to open on this node
    bool fromFolder = false;  // this node has an entry (own folder or default/) in the map
    std::vector<std::string> audioFiles; // the entry's audio files; empty = no audio on this node
    bool videoDisabled = false;          // the entry has no video (audio-only node)
};
NodeMainVideo nodeMainVideo;
// In loose sync several packets can arrive between draws. Keep one-shot
// Prepare and Take commands until the render thread consumes them, while
// letting the blend follow the most recent packet.
struct PendingMainVideo {
    std::mutex mutex;
    SyncHelper::MainVideoMix mix;
    bool updated = false;
    bool paused = true;
    double timePosition = 0.;
    bool timeDirty = false;
    bool load = false;
    int loadId = 0;
    int takeId = 0;
    std::string file, mediaMap;

    void consume() {
        std::lock_guard lock(mutex);
        auto &sync = SyncHelper::instance();
        sync.variables.timeDirty = false;
        if (!updated)
            return;
        updated = false;
        sync.variables.paused = paused;
        sync.variables.timePosition = timePosition;
        sync.variables.timeDirty = timeDirty;
        timeDirty = false;
        if (mix.dirty) {
            sync.mix = mix;
            mix.dirty = false;
        } else {
            sync.mix.prepareId = mix.prepareId;
            sync.mix.progress = mix.progress;
        }
        if (load) {
            sync.mix.takeId = takeId;
            sync.variables.loadFile = true;
            sync.variables.loadFileId = loadId;
            sync.variables.loadedFile = std::move(file);
            sync.variables.nodeMediaMap = std::move(mediaMap);
            load = false;
        }
    }
} pendingMainVideo;
std::shared_ptr<TextLayer> mainSubtitleLayer;


bool updateLayers = false;
bool preLoadLayers = false;
std::vector<std::shared_ptr<BaseLayer>> secondaryLayers;
std::vector<std::shared_ptr<BaseLayer>> secondaryLayersToKeep;

#ifdef NDI_SUPPORT
// Receives the NDI stream the master publishes, shown alone on the nodes when requested.
std::shared_ptr<NdiLayer> masterNdiLayer;
#endif

std::shared_ptr<LayersRenderer> layerRender;

} // namespace

using namespace sgct;

static void *get_proc_address_glfw_v1(void*, const char *name) {
    return reinterpret_cast<void *>(glfwGetProcAddress(name));
}
static void* get_proc_address_glfw_v2(const char* name, void*) {
    return reinterpret_cast<void*>(glfwGetProcAddress(name));
}

// This node's key in node media folders: its id in data/nodes.json, else its IP address.
static const std::string& thisNodeMediaId() {
    static const std::string id = [] {
        NodeIdentityConfig identity;
        const std::string nodesPath = NodeIdentityConfig::findDefaultFilePath();
        if (!nodesPath.empty())
            identity.loadFromFile(nodesPath);
        std::string nodeId = identity.thisNodeId();
        if (nodeId.empty()) {
            try {
                nodeId = Engine::instance().thisNode().address();
            } catch (...) {}
            Log::Warning(std::format("Node media folders: this node is not in data/nodes.json, "
                "so only a folder named '{}' (or default) matches it", nodeId));
        }
        return nodeId;
    }();
    return id;
}

// Resolves what this node opens for the master's main video (see NodeMainVideo).
template <typename Source>
static const NodeMainVideo& resolveNodeMainVideo(NodeMainVideo &nodeMainVideo, const Source &vars) {
    if (nodeMainVideo.loadedFile == vars.loadedFile && nodeMainVideo.nodeMediaMap == vars.nodeMediaMap)
        return nodeMainVideo;

    NodeMainVideo r;
    r.loadedFile = vars.loadedFile;
    r.nodeMediaMap = vars.nodeMediaMap;
    r.path = vars.loadedFile;
    if (!vars.loadedFile.empty() && !vars.nodeMediaMap.empty()) {
        const std::string& nodeId = thisNodeMediaId();
        if (auto entry = NodeMediaFolder::entryForNode(vars.nodeMediaMap, nodeId)) {
            r.fromFolder = true;
            r.audioFiles = entry->audio;
            r.videoDisabled = entry->video.empty();
            r.path = r.videoDisabled ? entry->audio.front() : entry->video;
            Log::Info(std::format("Node media folder: node '{}' plays {}{}", nodeId,
                r.videoDisabled ? "audio only from " : (r.audioFiles.empty() ? "video only from " : "video + audio from "),
                r.path));
            if (!r.audioFiles.empty() && !SyncHelper::instance().variables.enableAudioOnNodes)
                Log::Warning("Node media folder: audio on nodes is off in the master's audio settings, so this node stays silent");
        } else {
            Log::Info(std::format("Node media folder: no folder for node '{}', playing '{}'", nodeId, r.path));
        }
    }
    nodeMainVideo = std::move(r);
    return nodeMainVideo;
}

#ifdef WIN32
static void keepNodeWindowsComposed(bool startup);
#endif // WIN32

static void initOGL(GLFWwindow *) {
    if (Engine::instance().isMaster())
        return;

#ifdef WIN32
    // The windows exist and have their configured position and size now.
    keepNodeWindowsComposed(true);
#endif // WIN32

    // Frame rate cap while every node window is hidden (see throttleWhileHidden()).
    // No monitor at all in a disconnected remote session: glfwGetVideoMode must not get NULL.
    if (GLFWmonitor* primaryMonitor = glfwGetPrimaryMonitor()) {
        if (const GLFWvidmode* mode = glfwGetVideoMode(primaryMonitor); mode && mode->refreshRate > 0)
            nodeDisplayRefreshRate = static_cast<float>(mode->refreshRate);
    }

    // Create standard layers
    backgroundImageLayer = std::make_shared<ImageLayer>("background");
    primaryLayers.push_back(backgroundImageLayer);

#ifdef MULTI_VIDEO_LAYER
    mainVideoLayer = std::make_shared<MultiVideoLayer>(get_proc_address_glfw_v1, allowDirectRendering, !logFilePath.empty() || !logLevel.empty(), logLevel);
#elif defined(VULKAN_ENGINE_SUPPORT)
    mainVideoLayer = std::make_shared<VulkanVideoLayer>(get_proc_address_glfw_v1, allowDirectRendering, !logFilePath.empty() || !logLevel.empty(), logLevel);
#else
    mainVideoLayer = std::make_shared<VideoLayer>(get_proc_address_glfw_v1, allowDirectRendering, !logFilePath.empty() || !logLevel.empty(), logLevel);
#endif
    mainVideoLayer->setJackName("cplay-main");
    mainVideoLayer->initializeAndLoad(SyncHelper::instance().variables.loadedFile);
    primaryLayers.push_back(mainVideoLayer);

    overlayImageLayer = std::make_shared<ImageLayer>("overlay");
    primaryLayers.push_back(overlayImageLayer);

    foregroundImageLayer = std::make_shared<ImageLayer>("foreground");
    primaryLayers.push_back(foregroundImageLayer);

    mainSubtitleLayer = std::make_shared<TextLayer>();

    layerRender = std::make_shared<LayersRenderer>();
    layerRender->initializeGL(SyncHelper::instance().variables.radius, SyncHelper::instance().variables.fov);

    // Set up backface culling
    glCullFace(GL_BACK);
    // our polygon winding is clockwise since we are inside of the dome
    glFrontFace(GL_CW);
}

static void preSync() {
    if (!Engine::instance().isMaster()) {
        // SGCT calls preSync right after the swap: the time the last frame became visible, from
        // which audio to master measures the latency of the node's video.
        nodeaudio::ClusterClock::instance().onSwap();
        // Qt events may render web pages (Web layers rendered on the node) with their own
        // OpenGL context on this thread, so SGCT's context is made current again afterwards.
#ifdef WEB_LAYER
        GLFWwindow *current = glfwGetCurrentContext();
#endif
        QCoreApplication::processEvents();
#ifdef WEB_LAYER
        // GLFW still believes its context is current, so this always rebinds it.
        if (current)
            glfwMakeContextCurrent(current);
#endif
    }
}

// The main video's fisheye crop as the master synced it.
static BaseLayer::FisheyeCrop mainVideoFisheyeCrop() {
    const auto &v = SyncHelper::instance().variables;
    BaseLayer::FisheyeCrop c;
    c.enabled = v.fisheyeCropEnabled;
    c.fov = v.fisheyeCropFov;
    c.orientation = glm::vec3(v.fisheyeCropYaw, v.fisheyeCropPitch, v.fisheyeCropRoll);
    c.crop = glm::vec4(v.fisheyeCropLeft, v.fisheyeCropRight, v.fisheyeCropBottom, v.fisheyeCropTop);
    return c;
}

static std::vector<std::byte> encode() {
    std::vector<std::byte> data;

    serializeObject(data, SyncHelper::instance().variables.syncOn);
    serializeObject(data, SyncHelper::instance().variables.terminateNodes);

    if (SyncHelper::instance().variables.terminateNodes) {
        return data;
    }

    // Audio to master: the master's steady clock when the frame is sent, from which the nodes
    // derive their clock offset (see ClusterClock), and the UDP port the master receives node
    // audio on. The clock is filled in last, so the time spent serializing the rest of the frame
    // does not count as network delay (which would make the audio play early on the master).
    const size_t masterClockPos = data.size();
    serializeObject(data, int64_t{0});
    serializeObject(data, static_cast<uint16_t>(std::clamp(AudioSettings::nodeAudioPort(), 1, 65535)));

    // Runs on the render thread while the GUI thread may set the strings it sends.
    std::lock_guard<std::recursive_mutex> stringsLock(SyncHelper::instance().stringsMutex);

    // Logging follows the master even when playback synchronization is disabled.
    const bool generalLoggingEnabled = SyncHelper::instance().variables.generalLoggingEnabled.load();
    serializeObject(data, generalLoggingEnabled);

    serializeObject(data, SyncHelper::instance().variables.alpha);
    serializeObject(data, SyncHelper::instance().variables.alphaBg);
    serializeObject(data, SyncHelper::instance().variables.alphaFg);
    serializeObject(data, SyncHelper::instance().variables.blackFade);

    // Startup mpv configuration folder, independent of playback synchronization.
    serializeObject(data, mpvConfFolderNeedSync);
    if (mpvConfFolderNeedSync) {
        serializeObject(data, SyncHelper::instance().configuration.mpvConfFolder);
        mpvConfFolderNeedSync = false;
    }

    // Sync test pattern, independent of playback synchronization: the mode and, while it is
    // on, the master's frame counter, which restarts at 0 each time the pattern is turned on.
    static int lastSyncTestMode = SyncTestPattern::Off;
    const int syncTestMode = SyncHelper::instance().variables.syncTestMode.load();
    serializeObject(data, syncTestMode);
    if (syncTestMode != SyncTestPattern::Off) {
        if (lastSyncTestMode == SyncTestPattern::Off)
            SyncHelper::instance().variables.syncTestFrame = 0;
        serializeObject(data, SyncHelper::instance().variables.syncTestFrame.fetch_add(1));
    }
    lastSyncTestMode = syncTestMode;

    const bool windowOnTop = SyncHelper::instance().variables.windowOnTop.load();
    if (SyncHelper::instance().variables.syncOn) {
        auto &mix = SyncHelper::instance().mix;
        serializeObject(data, mix.prepareId);
        serializeObject(data, mix.takeId);
        serializeObject(data, mix.progress);
        serializeObject(data, mix.dirty);
        if (mix.dirty) {
            serializeObject(data, mix.seekFromId);
            serializeObject(data, mix.loadedFile);
            serializeObject(data, mix.nodeMediaMap);
            serializeObject(data, mix.position);
            serializeObject(data, mix.audioId);
            serializeObject(data, mix.audioTrackFile);
            mix.dirty = false;
        }

        // Always sync time-related variables
        serializeObject(data, SyncHelper::instance().variables.timePosition);
        serializeObject(data, SyncHelper::instance().variables.timeDirty);
        SyncHelper::instance().variables.timeDirty = false;
        serializeObject(data, SyncHelper::instance().variables.seekId);
        serializeObject(data, SyncHelper::instance().variables.seekTarget);

        // Time threshold - only sync when dirty to save bandwidth
        serializeObject(data, SyncHelper::instance().variables.timeThresholdDirty);
        if (SyncHelper::instance().variables.timeThresholdDirty) {
            serializeObject(data, SyncHelper::instance().variables.timeThreshold);
            SyncHelper::instance().variables.timeThresholdDirty = false;
        }

        serializeObject(data, SyncHelper::instance().variables.paused);

        // The grid settings below go with the MpvObject variables; a change sends them.
        if (SyncHelper::instance().variables.autoAspectRoi != GridSettings::autoAspectRoi())
            SyncHelper::instance().variables.mpvNeedSync = true;

        // MpvObject variables - only sync when dirty
        bool mpvSync = SyncHelper::instance().variables.mpvNeedSync;
        serializeObject(data, mpvSync);
        if (mpvSync) {
            serializeObject(data, SyncHelper::instance().variables.timeThresholdSetSkips);
            serializeObject(data, SyncHelper::instance().variables.timeThresholdEnabled);
            serializeObject(data, SyncHelper::instance().variables.timeThresholdOnLoopOnly);

            // Frame sync - only sync when dirty to save bandwidth
            serializeObject(data, SyncHelper::instance().variables.frameSyncDirty);
            if (SyncHelper::instance().variables.frameSyncDirty) {
                serializeObject(data, SyncHelper::instance().variables.frameSyncEnabled);
                serializeObject(data, SyncHelper::instance().variables.frameSyncSeekThreshold);
                serializeObject(data, SyncHelper::instance().variables.frameSyncSpeedAdjustThreshold);
                serializeObject(data, SyncHelper::instance().variables.frameSyncMaxSpeedAdjust);
                serializeObject(data, SyncHelper::instance().variables.frameSyncInitialOffset);
                SyncHelper::instance().variables.frameSyncDirty = false;
            }
            serializeObject(data, SyncHelper::instance().variables.enableAudioOnNodes);
            if (SyncHelper::instance().variables.enableAudioOnNodes) {
                serializeObject(data, SyncHelper::instance().variables.loadAudioInVidFolder);
                serializeObject(data, SyncHelper::instance().variables.audioId);
                serializeObject(data, SyncHelper::instance().variables.audioTrackFile);
            }
            // Volume and mute are always sent: multi-video compositions can play audio on
            // nodes even when "audio on nodes" is off in the settings.
            serializeObject(data, SyncHelper::instance().variables.volume);
            serializeObject(data, SyncHelper::instance().variables.volumeMute);
            serializeObject(data, SyncHelper::instance().variables.gridToMapOn);
            serializeObject(data, SyncHelper::instance().variables.stereoscopicMode);
            serializeObject(data, SyncHelper::instance().variables.eofMode);
            serializeObject(data, SyncHelper::instance().variables.radius);
            serializeObject(data, SyncHelper::instance().variables.fov);
            serializeObject(data, SyncHelper::instance().variables.angle);
            serializeObject(data, SyncHelper::instance().variables.rotateX);
            serializeObject(data, SyncHelper::instance().variables.rotateY);
            serializeObject(data, SyncHelper::instance().variables.rotateZ);
            serializeObject(data, SyncHelper::instance().variables.translateX);
            serializeObject(data, SyncHelper::instance().variables.translateY);
            serializeObject(data, SyncHelper::instance().variables.translateZ);
            serializeObject(data, SyncHelper::instance().variables.planeWidth);
            serializeObject(data, SyncHelper::instance().variables.planeHeight);
            serializeObject(data, SyncHelper::instance().variables.planeElevation);
            serializeObject(data, SyncHelper::instance().variables.planeDistance);
            serializeObject(data, SyncHelper::instance().variables.planeAzimuth);
            serializeObject(data, SyncHelper::instance().variables.planeHorizontal);
            serializeObject(data, SyncHelper::instance().variables.planeVertical);
            serializeObject(data, SyncHelper::instance().variables.planeConsiderAspectRatio);
            serializeObject(data, SyncHelper::instance().variables.fisheyeCropEnabled);
            if (SyncHelper::instance().variables.fisheyeCropEnabled) {
                serializeObject(data, SyncHelper::instance().variables.fisheyeCropFov);
                serializeObject(data, SyncHelper::instance().variables.fisheyeCropYaw);
                serializeObject(data, SyncHelper::instance().variables.fisheyeCropPitch);
                serializeObject(data, SyncHelper::instance().variables.fisheyeCropRoll);
                serializeObject(data, SyncHelper::instance().variables.fisheyeCropLeft);
                serializeObject(data, SyncHelper::instance().variables.fisheyeCropRight);
                serializeObject(data, SyncHelper::instance().variables.fisheyeCropBottom);
                serializeObject(data, SyncHelper::instance().variables.fisheyeCropTop);
            }

            SyncHelper::instance().variables.circularEnabled = GridSettings::circularEnabled();
            serializeObject(data, SyncHelper::instance().variables.circularEnabled);
            if(SyncHelper::instance().variables.circularEnabled) {
                SyncHelper::instance().variables.circularSurfaceWidthCM = GridSettings::circularSurfaceWidthCM();
                serializeObject(data, SyncHelper::instance().variables.circularSurfaceWidthCM);
                SyncHelper::instance().variables.circularSeamDegrees = GridSettings::circularSeamDegrees();
                serializeObject(data, SyncHelper::instance().variables.circularSeamDegrees);
                SyncHelper::instance().variables.circularClockwise = GridSettings::circularClockwise();
                serializeObject(data, SyncHelper::instance().variables.circularClockwise);
            }
            SyncHelper::instance().variables.autoAspectRoi = GridSettings::autoAspectRoi();
            serializeObject(data, SyncHelper::instance().variables.autoAspectRoi);

            // Looptime
            serializeObject(data, SyncHelper::instance().variables.loopTimeDirty);
            if (SyncHelper::instance().variables.loopTimeDirty) {
                serializeObject(data, SyncHelper::instance().variables.loopTimeEnabled);
                serializeObject(data, SyncHelper::instance().variables.loopTimeA);
                serializeObject(data, SyncHelper::instance().variables.loopTimeB);
            }

            // Speed
            serializeObject(data, SyncHelper::instance().variables.speedDirty);
            if (SyncHelper::instance().variables.speedDirty) {
                serializeObject(data, SyncHelper::instance().variables.playbackSpeed);
            }

            // Eq
            serializeObject(data, SyncHelper::instance().variables.eqDirty);
            if (SyncHelper::instance().variables.eqDirty) {
                serializeObject(data, SyncHelper::instance().variables.eqContrast);
                serializeObject(data, SyncHelper::instance().variables.eqBrightness);
                serializeObject(data, SyncHelper::instance().variables.eqGamma);
                serializeObject(data, SyncHelper::instance().variables.eqSaturation);
            }

            // Reset flags every frame cycle
            SyncHelper::instance().variables.mpvNeedSync = false;
            SyncHelper::instance().variables.eqDirty = false;
            SyncHelper::instance().variables.loopTimeDirty = false;
            SyncHelper::instance().variables.speedDirty = false;
        }

        // PlayerController variables - only sync when dirty
        bool pcSync = SyncHelper::instance().variables.playerControllerNeedSync;
        serializeObject(data, pcSync);
        if (pcSync) {
            serializeObject(data, SyncHelper::instance().variables.gridToMapOnBg);
            serializeObject(data, SyncHelper::instance().variables.gridToMapOnFg);
            serializeObject(data, SyncHelper::instance().variables.stereoscopicModeBg);
            serializeObject(data, SyncHelper::instance().variables.stereoscopicModeFg);
            serializeObject(data, SyncHelper::instance().variables.backgroundMode);
            serializeObject(data, SyncHelper::instance().variables.bgColor);
            serializeObject(data, SyncHelper::instance().variables.viewMode);
            serializeObject(data, SyncHelper::instance().variables.masterNdiOnNodes);
            if (SyncHelper::instance().variables.masterNdiOnNodes > 0) {
                serializeObject(data, SyncHelper::instance().variables.masterNdiName);
            }
            serializeObject(data, windowOnTop);
            serializeObject(data, SyncHelper::instance().variables.windowOpacity);
            serializeObject(data, SyncHelper::instance().variables.windowOpacityContentBased);
            serializeObject(data, SyncHelper::instance().variables.windowHideInsteadOfFade);

            // Screenshot
            serializeObject(data, SyncHelper::instance().variables.takeScreenshot);
            if (SyncHelper::instance().variables.takeScreenshot) {
                serializeObject(data, SyncHelper::instance().variables.screenshotPath);
                serializeObject(data, SyncHelper::instance().variables.captureBackBuffer);
                SyncHelper::instance().variables.takeScreenshot = false;
            }

            SyncHelper::instance().variables.playerControllerNeedSync = false;
        }

        // As strings can be quiet long.
        // Saving connection load, to only send one URL at a time.
        if (SyncHelper::instance().variables.loadFile) { // ID: 0 = mpv media file
            serializeObject(data, 0);
            serializeObject(data, SyncHelper::instance().variables.loadFile);
            serializeObject(data, SyncHelper::instance().variables.loadedFile);
            serializeObject(data, SyncHelper::instance().variables.loadFileId);
            serializeObject(data, SyncHelper::instance().variables.nodeMediaMap);
            SyncHelper::instance().variables.loadFile = false;
            mix.takeId = 0;
        } else if (SyncHelper::instance().variables.overlayFileDirty) { // ID: 1 = overlay image file
            serializeObject(data, 1);
            serializeObject(data, SyncHelper::instance().variables.overlayFileDirty);
            serializeObject(data, SyncHelper::instance().variables.overlayFile);
            SyncHelper::instance().variables.overlayFileDirty = false;
        } else if (SyncHelper::instance().variables.bgImageFileDirty) { // ID: 2 = background image file
            serializeObject(data, 2);
            serializeObject(data, SyncHelper::instance().variables.bgImageFileDirty);
            serializeObject(data, SyncHelper::instance().variables.bgImageFile);
            SyncHelper::instance().variables.bgImageFileDirty = false;
        } else if (SyncHelper::instance().variables.fgImageFileDirty) { // ID: 3 = foreground image file
            serializeObject(data, 3);
            serializeObject(data, SyncHelper::instance().variables.fgImageFileDirty);
            serializeObject(data, SyncHelper::instance().variables.fgImageFile);
            SyncHelper::instance().variables.fgImageFileDirty = false;
#ifdef MULTI_VIDEO_LAYER
        } else if (SyncHelper::instance().variables.multiVideoConfigDirty) { // ID: 4 = multi-video composition JSON
            serializeObject(data, 4);
            serializeObject(data, SyncHelper::instance().variables.multiVideoEnabled);
            serializeObject(data, SyncHelper::instance().variables.multiVideoConfig);
            SyncHelper::instance().variables.multiVideoConfigDirty = false;
#endif
#ifdef CAPTURE_SUPPORT
        } else if (SyncHelper::instance().variables.noSignalImageCaptureDirty) { // ID: 5 = capture no-signal image file
            serializeObject(data, 5);
            serializeObject(data, SyncHelper::instance().variables.noSignalImageCapture);
            SyncHelper::instance().variables.noSignalImageCaptureDirty = false;
#endif
#ifdef DIRECTSHOW_SUPPORT
        } else if (SyncHelper::instance().variables.noSignalImageDirectShowDirty) { // ID: 6 = DirectShow no-signal image file
            serializeObject(data, 6);
            serializeObject(data, SyncHelper::instance().variables.noSignalImageDirectShow);
            SyncHelper::instance().variables.noSignalImageDirectShowDirty = false;
#endif
        } else { // Sending no URL
            serializeObject(data, -1);
        }

        // Subtitle sync
        if (SyncHelper::instance().variables.subtitleText) {
            serializeObject(data, true);
            if (SyncHelper::instance().variables.subtitleText->needSync()) {
                serializeObject(data, true); // Full sync
                SyncHelper::instance().variables.subtitleText->encodeFull(data);
                SyncHelper::instance().variables.subtitleText->setHasSynced();
            }
            else {
                serializeObject(data, false); // Just always
                SyncHelper::instance().variables.subtitleText->encodeAlways(data);
            }
        }
        else { // No subtitle layer to sync
            serializeObject(data, false);
        }

        // Sync scheme
        // 1. Check if slides needs sync, if yes, sync all slides and layers (except layers with "existOnMasterOnly" flag) with full information
        // 2. If sync is needed, only sync those layers with full information, and for the rest of the layers, perform a simpler "always" sync which contains update only
        // 3. If sync is not needed, perform a simpler "always" sync for all layers which contains update only

        // Take a thread-safe snapshot of the slide list so we iterate over a stable copy
        // even if the GUI thread modifies slides concurrently.
        // Use try-lock to avoid deadlocking if the UI thread holds the mutex (e.g. during clearSlides).
        QList<QSharedPointer<LayersModel>> slidesSnapshot;
        bool gotSnapshot = Application::instance().slidesModel()->trySnapshotSlides(slidesSnapshot);
        LayersModel* masterSlidePtr = Application::instance().slidesModel()->masterSlide();

        // If we couldn't get the snapshot, send an empty layer sync to avoid stalling clients
        if (!gotSnapshot) {
            serializeObject(data, false); // needLayerSync = false
            serializeObject(data, Application::instance().slidesModel()->preLoadLayers());
            serializeObject(data, 0); // totalLayersToSync = 0
        } else {
            // Build the list of slides to sync: all snapshot slides (back to front) + master (-1)
            std::vector<std::pair<int, LayersModel*>> slidesToSync;
            for (int i = static_cast<int>(slidesSnapshot.size()) - 1; i >= 0; i--) {
                if (slidesSnapshot[i])
                    slidesToSync.push_back(std::make_pair(i, slidesSnapshot[i].data()));
            }
            if (masterSlidePtr)
                slidesToSync.push_back(std::make_pair(-1, masterSlidePtr));

            // Layers top to bottom: master FRONT layers, the slide render stack reversed (it
            // follows the render order of the triggered slide, see SlidesModel::buildRenderStack),
            // then master BACK layers.
            std::vector<std::shared_ptr<BaseLayer>> layersToSync;
            std::vector<std::shared_ptr<BaseLayer>> masterBackLayers;
            if (masterSlidePtr) {
                int numLayers = masterSlidePtr->numberOfLayers();
                for (int l = 0; l < numLayers; l++) {
                    std::shared_ptr<BaseLayer> masterLayer = masterSlidePtr->layerShared(l);
                    if (masterLayer && masterLayer->hierarchy() == BaseLayer::LayerHierarchy::FRONT)
                        layersToSync.push_back(masterLayer);
                    else
                        masterBackLayers.push_back(masterLayer);
                }
            }
            std::vector<std::shared_ptr<BaseLayer>> slideStack = Application::instance().slidesModel()->buildRenderStack(slidesSnapshot);
            layersToSync.insert(layersToSync.end(), slideStack.rbegin(), slideStack.rend());
            layersToSync.insert(layersToSync.end(), masterBackLayers.begin(), masterBackLayers.end());

            // Check if model says sync needed. A slide's own needSync flag is set by
            // structural changes (add/remove/move layers) which reorder the layer list;
            int totalLayersToSync = 0;
            bool needLayerSync = Application::instance().slidesModel()->needsSync();
            for (auto& sp : slidesToSync) {
                if (sp.second->needsSync()) {
                    needLayerSync = true;
                }
            }
            for (const auto& layerPtr : layersToSync) {
                BaseLayer* layer = layerPtr.get();
                if (layer && layer->syncToNodes()) {
                    totalLayersToSync++;
                    if(layer->needSync()) {
                        needLayerSync = true;
                    }
                }
            }

            serializeObject(data, needLayerSync);
            serializeObject(data, Application::instance().slidesModel()->preLoadLayers());
            // Layers sync...
            // Orders is top to bottom in the list = (first to last in the vector)
            // Sync only complete layer information when needed
            serializeObject(data, totalLayersToSync);
            if (needLayerSync) {
                for (const auto& layerPtr : layersToSync) {
                    BaseLayer *nextLayer = layerPtr.get();
                    if(nextLayer && nextLayer->syncToNodes()) {
                        serializeObject(data, nextLayer->identifier()); // ID
                        bool needSync = nextLayer->needSync();
                        serializeObject(data, needSync);   // Check needs sync
                        serializeObject(data, nextLayer->syncTypeForNodes()); // Type

                        std::vector<std::byte> layerData;
                        if (needSync) {
                            nextLayer->encodeFullForNodes(layerData);
                            nextLayer->setHasSynced();
                        }
                        else {
                            nextLayer->encodeAlwaysForNodes(layerData);
                        }
                        int layerDataSize = static_cast<int>(layerData.size());
                        serializeObject(data, layerDataSize);
                        data.insert(data.end(), layerData.begin(), layerData.end());
                    }
                }
                for (auto& sp : slidesToSync) {
                    sp.second->setHasSynced();
                }
                Application::instance().slidesModel()->setHasSynced();
            }
            else {
                // Perform a simpler "always" sync which contains update only
                // Should never remove layers, but only update existing ones, so no need to send layer count or ID
                for (const auto& layerPtr : layersToSync) {
                    BaseLayer *nextLayer = layerPtr.get();
                    if(nextLayer && nextLayer->syncToNodes()) {
                        serializeObject(data, nextLayer->identifier()); // ID
                        // Encode always data with a size prefix so clients can skip if layer not found
                        std::vector<std::byte> alwaysData;
                        nextLayer->encodeAlwaysForNodes(alwaysData);
                        int alwaysSize = static_cast<int>(alwaysData.size());
                        serializeObject(data, alwaysSize);
                        data.insert(data.end(), alwaysData.begin(), alwaysData.end());
                    }
                }
            }
        }
    }

    // Send the current window policy to newly connected nodes on their first frame,
    // including while playback sync is paused. Keep the original field for older nodes.
    data.push_back(windowOnTop ? std::byte{1} : std::byte{0});

    const int64_t masterClockNs = nodeaudio::steadyNowNs();
    std::memcpy(data.data() + masterClockPos, &masterClockNs, sizeof(masterClockNs));
    return data;
}

static bool mpvConfFolderExists(const std::string &folder) {
    return !folder.empty() &&
           QFileInfo::exists(QString::fromStdString("./data/mpv-conf/" + folder + "/all.json"));
}

// Node: use the master's startup mpv configuration folder, unless this node was started with
// its own --mpvconf (the command line always wins). Layers pick the new configuration files
// up on their next file load, which re-applies the global configuration.
static void applyMasterMpvConfFolder(const std::string &folder) {
    if (!ConfigModel::instance().mpvConfFolder().isEmpty()) {
        Log::Info(std::format("Keeping mpv configuration '{}' from --mpvconf (master uses '{}')",
                              ConfigModel::instance().mpvConfFolder().toStdString(), folder));
        return;
    }
    if (folder == SyncHelper::instance().configurationSnapshot().mpvConfFolder)
        return;
    if (!mpvConfFolderExists(folder)) {
        Log::Warning(std::format("Master mpv configuration '{}' not found in ./data/mpv-conf - keeping '{}'",
                                 folder, SyncHelper::instance().configurationSnapshot().mpvConfFolder));
        return;
    }
    Log::Info(std::format("Using mpv configuration '{}' from master", folder));
    SyncHelper::instance().setMpvConfFolder(folder);
}

static void decode(const std::vector<std::byte> &data) {
    unsigned int pos = 0;

    // Helper to check if there's enough data remaining before deserializing.
    // Returns false and logs an error if the buffer is exhausted.
    auto safeToRead = [&data, &pos](size_t minBytesNeeded = 1) -> bool {
        if (pos + minBytesNeeded > data.size()) {
            Log::Error("Decode: buffer exhausted at pos " + std::to_string(pos) +
                       " (need " + std::to_string(minBytesNeeded) +
                       ", have " + std::to_string(data.size()) + ")");
            return false;
        }
        return true;
    };

    if (!safeToRead(2 * sizeof(bool))) return;
    deserializeObject(data, pos, SyncHelper::instance().variables.syncOn);
    deserializeObject(data, pos, SyncHelper::instance().variables.terminateNodes);

    if (SyncHelper::instance().variables.terminateNodes) {
        return;
    }

    // Audio to master clock reference (decode runs on SGCT's network thread as the data arrives).
    if (!safeToRead(sizeof(int64_t) + sizeof(uint16_t))) return;
    int64_t masterClockNs = 0;
    uint16_t nodeAudioPort = 0;
    deserializeObject(data, pos, masterClockNs);
    deserializeObject(data, pos, nodeAudioPort);
    nodeaudio::ClusterClock::instance().onMasterStamp(masterClockNs, nodeAudioPort);

    if (!safeToRead(sizeof(bool) + 4 * sizeof(float))) return;
    bool generalLoggingEnabled = false;
    deserializeObject(data, pos, generalLoggingEnabled);
    SyncHelper::instance().variables.generalLoggingEnabled = generalLoggingEnabled;
    deserializeObject(data, pos, SyncHelper::instance().variables.alpha);
    deserializeObject(data, pos, SyncHelper::instance().variables.alphaBg);
    deserializeObject(data, pos, SyncHelper::instance().variables.alphaFg);
    deserializeObject(data, pos, SyncHelper::instance().variables.blackFade);

    if (!safeToRead()) return;
    bool mpvConfFolderSync = false;
    deserializeObject(data, pos, mpvConfFolderSync);
    if (mpvConfFolderSync) {
        if (!safeToRead()) return;
        std::string mpvConfFolder;
        deserializeObject(data, pos, mpvConfFolder);
        applyMasterMpvConfFolder(mpvConfFolder);
    }

    if (!safeToRead(sizeof(int))) return;
    int syncTestMode = SyncTestPattern::Off;
    deserializeObject(data, pos, syncTestMode);
    if (syncTestMode != SyncTestPattern::Off) {
        if (!safeToRead(sizeof(uint32_t))) return;
        uint32_t syncTestFrame = 0;
        deserializeObject(data, pos, syncTestFrame);
        SyncHelper::instance().variables.syncTestFrame = syncTestFrame;
    }
    SyncHelper::instance().variables.syncTestMode = std::clamp(syncTestMode, 0, 2);

    if (SyncHelper::instance().variables.syncOn) {
        // Always synced time-related variables
        SyncHelper::MainVideoMix mix;
        deserializeObject(data, pos, mix.prepareId);
        deserializeObject(data, pos, mix.takeId);
        deserializeObject(data, pos, mix.progress);
        deserializeObject(data, pos, mix.dirty);
        if (mix.dirty) {
            deserializeObject(data, pos, mix.seekFromId);
            deserializeObject(data, pos, mix.loadedFile);
            deserializeObject(data, pos, mix.nodeMediaMap);
            deserializeObject(data, pos, mix.position);
            deserializeObject(data, pos, mix.audioId);
            deserializeObject(data, pos, mix.audioTrackFile);
        }
        double timePosition = 0.;
        bool timeDirty = false;
        deserializeObject(data, pos, timePosition);
        deserializeObject(data, pos, timeDirty);
        if (!safeToRead()) return;
        deserializeObject(data, pos, SyncHelper::instance().variables.seekId);
        deserializeObject(data, pos, SyncHelper::instance().variables.seekTarget);

        // Time threshold - only sync when dirty to save bandwidth
        if (!safeToRead()) return;
        bool currentTimeThresholdDirty = false;
        deserializeObject(data, pos, currentTimeThresholdDirty);
        if (currentTimeThresholdDirty) {
            if (!safeToRead()) return;
            deserializeObject(data, pos, SyncHelper::instance().variables.timeThreshold);
        }

        bool paused = false;
        deserializeObject(data, pos, paused);

        // MpvObject variables - conditionally synced
        bool mpvSync = false;
        deserializeObject(data, pos, mpvSync);
        if (mpvSync) {
            if (!safeToRead()) return;
            deserializeObject(data, pos, SyncHelper::instance().variables.timeThresholdSetSkips);
            deserializeObject(data, pos, SyncHelper::instance().variables.timeThresholdEnabled);
            deserializeObject(data, pos, SyncHelper::instance().variables.timeThresholdOnLoopOnly);

            // Frame sync - only sync when dirty to save bandwidth
            if (!safeToRead()) return;
            bool cFrameSyncDirty = false;
            deserializeObject(data, pos, cFrameSyncDirty);
            if (cFrameSyncDirty) {
                if (!safeToRead()) return;
                deserializeObject(data, pos, SyncHelper::instance().variables.frameSyncEnabled);
                deserializeObject(data, pos, SyncHelper::instance().variables.frameSyncSeekThreshold);
                deserializeObject(data, pos, SyncHelper::instance().variables.frameSyncSpeedAdjustThreshold);
                deserializeObject(data, pos, SyncHelper::instance().variables.frameSyncMaxSpeedAdjust);
                deserializeObject(data, pos, SyncHelper::instance().variables.frameSyncInitialOffset);
            }
            deserializeObject(data, pos, SyncHelper::instance().variables.enableAudioOnNodes);

            if (SyncHelper::instance().variables.enableAudioOnNodes) {
                if (!safeToRead()) return;
                deserializeObject(data, pos, SyncHelper::instance().variables.loadAudioInVidFolder);
                deserializeObject(data, pos, SyncHelper::instance().variables.audioId);
                deserializeObject(data, pos, SyncHelper::instance().variables.audioTrackFile);
            }
            if (!safeToRead()) return;
            deserializeObject(data, pos, SyncHelper::instance().variables.volume);
            deserializeObject(data, pos, SyncHelper::instance().variables.volumeMute);

            if (!safeToRead()) return;
            deserializeObject(data, pos, SyncHelper::instance().variables.gridToMapOn);
            deserializeObject(data, pos, SyncHelper::instance().variables.stereoscopicMode);
            deserializeObject(data, pos, SyncHelper::instance().variables.eofMode);
            deserializeObject(data, pos, SyncHelper::instance().variables.radius);
            deserializeObject(data, pos, SyncHelper::instance().variables.fov);
            deserializeObject(data, pos, SyncHelper::instance().variables.angle);
            deserializeObject(data, pos, SyncHelper::instance().variables.rotateX);
            deserializeObject(data, pos, SyncHelper::instance().variables.rotateY);
            deserializeObject(data, pos, SyncHelper::instance().variables.rotateZ);
            deserializeObject(data, pos, SyncHelper::instance().variables.translateX);
            deserializeObject(data, pos, SyncHelper::instance().variables.translateY);
            deserializeObject(data, pos, SyncHelper::instance().variables.translateZ);
            deserializeObject(data, pos, SyncHelper::instance().variables.planeWidth);
            deserializeObject(data, pos, SyncHelper::instance().variables.planeHeight);
            deserializeObject(data, pos, SyncHelper::instance().variables.planeElevation);
            deserializeObject(data, pos, SyncHelper::instance().variables.planeDistance);
            deserializeObject(data, pos, SyncHelper::instance().variables.planeAzimuth);
            deserializeObject(data, pos, SyncHelper::instance().variables.planeHorizontal);
            deserializeObject(data, pos, SyncHelper::instance().variables.planeVertical);
            deserializeObject(data, pos, SyncHelper::instance().variables.planeConsiderAspectRatio);
            deserializeObject(data, pos, SyncHelper::instance().variables.fisheyeCropEnabled);
            if (SyncHelper::instance().variables.fisheyeCropEnabled) {
                if (!safeToRead(8 * sizeof(float))) return;
                deserializeObject(data, pos, SyncHelper::instance().variables.fisheyeCropFov);
                deserializeObject(data, pos, SyncHelper::instance().variables.fisheyeCropYaw);
                deserializeObject(data, pos, SyncHelper::instance().variables.fisheyeCropPitch);
                deserializeObject(data, pos, SyncHelper::instance().variables.fisheyeCropRoll);
                deserializeObject(data, pos, SyncHelper::instance().variables.fisheyeCropLeft);
                deserializeObject(data, pos, SyncHelper::instance().variables.fisheyeCropRight);
                deserializeObject(data, pos, SyncHelper::instance().variables.fisheyeCropBottom);
                deserializeObject(data, pos, SyncHelper::instance().variables.fisheyeCropTop);
            }

            deserializeObject(data, pos, SyncHelper::instance().variables.circularEnabled);
            if (SyncHelper::instance().variables.circularEnabled) {
                if (!safeToRead(sizeof(bool) + 2 * sizeof(double))) return;
                deserializeObject(data, pos, SyncHelper::instance().variables.circularSurfaceWidthCM);
                deserializeObject(data, pos, SyncHelper::instance().variables.circularSeamDegrees);
                deserializeObject(data, pos, SyncHelper::instance().variables.circularClockwise);
            }
            if (!safeToRead()) return;
            deserializeObject(data, pos, SyncHelper::instance().variables.autoAspectRoi);

            // Looptime
            if (!safeToRead()) return;
            deserializeObject(data, pos, SyncHelper::instance().variables.loopTimeDirty);
            if (SyncHelper::instance().variables.loopTimeDirty) {
                if (!safeToRead()) return;
                deserializeObject(data, pos, SyncHelper::instance().variables.loopTimeEnabled);
                deserializeObject(data, pos, SyncHelper::instance().variables.loopTimeA);
                deserializeObject(data, pos, SyncHelper::instance().variables.loopTimeB);
            }

            // Speed
            if (!safeToRead()) return;
            deserializeObject(data, pos, SyncHelper::instance().variables.speedDirty);
            if (SyncHelper::instance().variables.speedDirty) {
                if (!safeToRead()) return;
                deserializeObject(data, pos, SyncHelper::instance().variables.playbackSpeed);
            }

            // Eq
            if (!safeToRead()) return;
            deserializeObject(data, pos, SyncHelper::instance().variables.eqDirty);
            if (SyncHelper::instance().variables.eqDirty) {
                if (!safeToRead()) return;
                deserializeObject(data, pos, SyncHelper::instance().variables.eqContrast);
                deserializeObject(data, pos, SyncHelper::instance().variables.eqBrightness);
                deserializeObject(data, pos, SyncHelper::instance().variables.eqGamma);
                deserializeObject(data, pos, SyncHelper::instance().variables.eqSaturation);
            }
        }

        // PlayerController variables - conditionally synced
        if (!safeToRead()) return;
        bool pcSync = false;
        deserializeObject(data, pos, pcSync);
        if (pcSync) {
            if (!safeToRead()) return;
            deserializeObject(data, pos, SyncHelper::instance().variables.gridToMapOnBg);
            deserializeObject(data, pos, SyncHelper::instance().variables.gridToMapOnFg);
            deserializeObject(data, pos, SyncHelper::instance().variables.stereoscopicModeBg);
            deserializeObject(data, pos, SyncHelper::instance().variables.stereoscopicModeFg);
            deserializeObject(data, pos, SyncHelper::instance().variables.backgroundMode);
            deserializeObject(data, pos, SyncHelper::instance().variables.bgColor);
            deserializeObject(data, pos, SyncHelper::instance().variables.viewMode);
            deserializeObject(data, pos, SyncHelper::instance().variables.masterNdiOnNodes);
            if (SyncHelper::instance().variables.masterNdiOnNodes > 0) {
                if (!safeToRead()) return;
                deserializeObject(data, pos, SyncHelper::instance().variables.masterNdiName);
            }
            bool windowOnTop = false;
            deserializeObject(data, pos, windowOnTop);
            SyncHelper::instance().variables.windowOnTop.store(windowOnTop);
            deserializeObject(data, pos, SyncHelper::instance().variables.windowOpacity);
            deserializeObject(data, pos, SyncHelper::instance().variables.windowOpacityContentBased);
            deserializeObject(data, pos, SyncHelper::instance().variables.windowHideInsteadOfFade);

            // Screenshot
            if (!safeToRead()) return;
            bool screenshotIsRequested = false;
            deserializeObject(data, pos, screenshotIsRequested);
            SyncHelper::instance().variables.takeScreenshot = screenshotIsRequested;
            if (screenshotIsRequested) {
                if (!safeToRead()) return;
                deserializeObject(data, pos, SyncHelper::instance().variables.screenshotPath);
                deserializeObject(data, pos, SyncHelper::instance().variables.captureBackBuffer);
            }
        }

        // Strings
        if (!safeToRead()) return;
        int transferedImageId = -1;
        deserializeObject(data, pos, transferedImageId);

        {
            auto &pending = pendingMainVideo;
            std::lock_guard lock(pending.mutex);
            pending.updated = true;
            pending.paused = paused;
            pending.timePosition = timePosition;
            pending.timeDirty = timeDirty || (pending.timeDirty && transferedImageId != 0);
            if (transferedImageId == 0) {
                if (!safeToRead()) return;
                deserializeObject(data, pos, pending.load);
                deserializeObject(data, pos, pending.file);
                deserializeObject(data, pos, pending.loadId);
                deserializeObject(data, pos, pending.mediaMap);
                pending.takeId = mix.takeId;
#ifdef MULTI_VIDEO_LAYER
                SyncHelper::instance().variables.multiVideoEnabled = false;
#endif
            }
            if (mix.dirty)
                pending.mix = std::move(mix);
            else {
                if (pending.mix.prepareId != mix.prepareId)
                    pending.mix.dirty = false;
                pending.mix.prepareId = mix.prepareId;
                pending.mix.progress = mix.progress;
            }
        }
        if (transferedImageId == 1) {
            if (!safeToRead()) return;
            deserializeObject(data, pos, SyncHelper::instance().variables.overlayFileDirty);
            deserializeObject(data, pos, SyncHelper::instance().variables.overlayFile);
        } else if (transferedImageId == 2) {
            if (!safeToRead()) return;
            deserializeObject(data, pos, SyncHelper::instance().variables.bgImageFileDirty);
            deserializeObject(data, pos, SyncHelper::instance().variables.bgImageFile);
        } else if (transferedImageId == 3) {
            if (!safeToRead()) return;
            deserializeObject(data, pos, SyncHelper::instance().variables.fgImageFileDirty);
            deserializeObject(data, pos, SyncHelper::instance().variables.fgImageFile);
#ifdef MULTI_VIDEO_LAYER
        } else if (transferedImageId == 4) {
            if (!safeToRead()) return;
            deserializeObject(data, pos, SyncHelper::instance().variables.multiVideoEnabled);
            deserializeObject(data, pos, SyncHelper::instance().variables.multiVideoConfig);
            SyncHelper::instance().variables.multiVideoConfigDirty = true;
#endif
#ifdef CAPTURE_SUPPORT
        } else if (transferedImageId == 5) {
            if (!safeToRead()) return;
            deserializeObject(data, pos, SyncHelper::instance().variables.noSignalImageCapture);
            BaseLayer::setNoSignalImageFile(BaseLayer::CAPTURE, SyncHelper::instance().variables.noSignalImageCapture);
#endif
#ifdef DIRECTSHOW_SUPPORT
        } else if (transferedImageId == 6) {
            if (!safeToRead()) return;
            deserializeObject(data, pos, SyncHelper::instance().variables.noSignalImageDirectShow);
            BaseLayer::setNoSignalImageFile(BaseLayer::DIRECTSHOW, SyncHelper::instance().variables.noSignalImageDirectShow);
#endif
        }

        // Subtitle sync
        if (!safeToRead()) return;
        bool subTitleIsSyncing = false;
        deserializeObject(data, pos, subTitleIsSyncing);
        if (subTitleIsSyncing && mainSubtitleLayer) {
            if (!safeToRead()) return;
            bool subTitleFullSync = false;
            deserializeObject(data, pos, subTitleFullSync);
            if (subTitleFullSync) {
                mainSubtitleLayer->decodeFull(data, pos);
            }
            else {
                mainSubtitleLayer->decodeAlways(data, pos);
            }
        }

        // Layers
        if (!safeToRead()) return;
        bool layerSync = false;
        deserializeObject(data, pos, layerSync);
        bool decodedPreLoadLayers = false;
        deserializeObject(data, pos, decodedPreLoadLayers);
        int numLayers = -1;
        deserializeObject(data, pos, numLayers);

        // Validate numLayers to prevent runaway loops or negative indexing
        if (numLayers < 0 || numLayers > 10000) {
            Log::Warning("Decode: invalid numLayers=" + std::to_string(numLayers) + ", aborting layer sync");
            return;
        }

        std::vector<PendingLayerPacket> decodedLayerPackets;
        decodedLayerPackets.reserve(static_cast<size_t>(numLayers));

        if (layerSync) {
            for (int i = 0; i < numLayers; i++) {
                if (!safeToRead(sizeof(uint32_t) + sizeof(bool) + sizeof(int) + sizeof(int))) return;

                PendingLayerPacket packet;
                deserializeObject(data, pos, packet.id);
                deserializeObject(data, pos, packet.fullSync);
                deserializeObject(data, pos, packet.layerType);

                int payloadSize = 0;
                deserializeObject(data, pos, payloadSize);
                if (payloadSize < 0 || pos + static_cast<unsigned int>(payloadSize) > data.size()) {
                    Log::Warning("Decode: invalid layer payload size for layer " + std::to_string(packet.id));
                    return;
                }

                packet.payload.insert(packet.payload.end(), data.begin() + pos, data.begin() + pos + payloadSize);
                pos += static_cast<unsigned int>(payloadSize);
                decodedLayerPackets.push_back(std::move(packet));
            }
        }
        else {
            for (int i = 0; i < numLayers; i++) {
                if (!safeToRead(sizeof(uint32_t) + sizeof(int))) return;

                PendingLayerPacket packet;
                deserializeObject(data, pos, packet.id);

                int payloadSize = 0;
                deserializeObject(data, pos, payloadSize);
                if (payloadSize < 0 || pos + static_cast<unsigned int>(payloadSize) > data.size()) {
                    Log::Warning("Decode: invalid alwaysSize in always-sync for layer " + std::to_string(packet.id));
                    return;
                }

                packet.payload.insert(packet.payload.end(), data.begin() + pos, data.begin() + pos + payloadSize);
                pos += static_cast<unsigned int>(payloadSize);
                decodedLayerPackets.push_back(std::move(packet));
            }
        }

        {
            std::lock_guard<std::mutex> lock(pendingLayerPacketsMutex);
            pendingLayerPackets = std::move(decodedLayerPackets);
            pendingLayerPacketsFullSync = layerSync;
            pendingPreLoadLayers = decodedPreLoadLayers;
            pendingLayerPacketsAvailable = true;
        }
    }

    // Older masters end the frame at pos and update on-top through the original field.
    if (data.size() == pos + 1) {
        const std::byte windowOnTop = data[pos];
        if (windowOnTop == std::byte{0} || windowOnTop == std::byte{1}) {
            SyncHelper::instance().variables.windowOnTop.store(windowOnTop == std::byte{1});
        }
    }
}

// Applies the synced window features (opacity and on-top) to all node windows.
// This is intentionally decoupled from content rendering so fades and on-top state
// are applied even when no media is playing, in NDI mode, or another app has focus.
static void syncNodeWindowFeatures() {
    const float targetOpacity = SyncHelper::instance().variables.windowOpacity;
    const bool onTop = SyncHelper::instance().variables.windowOnTop.load();

    const bool requestedContentBased =
        SyncHelper::instance().variables.windowOpacityContentBased;
    if (requestedContentBased != savedWindowContentBased) {
        // Each node has its own settings file, including on remote machines. Remember
        // the master's choice locally, but do not change the active window mode here.
        KConfig settings(QStringLiteral("C-Play/cplay.conf"));
        KConfigGroup group(&settings, QStringLiteral("UserInterface"));
        group.writeEntry("WindowOpacityContentBased", requestedContentBased);
        if (!settings.sync()) {
            Log::Error("Could not save node window opacity mode for the next restart");
        }
        savedWindowContentBased = requestedContentBased;
        Log::Info(requestedContentBased == nodeWindowContentBased ?
            "Node window opacity mode matches the active windows" :
            "Node window opacity mode changed; restart this node to apply it");
    }

    // "Hide instead of fading" uses no window transparency, so it works on every system:
    // draw() fades the content to black with the opacity, and the windows are hidden at 0
    // and shown again above it.
    const bool hideInsteadOfFade = SyncHelper::instance().variables.windowHideInsteadOfFade;
    const std::vector<std::unique_ptr<Window>>& windows = Engine::instance().thisNode().windows();
    if (fadeHiddenWindows.size() != windows.size()) {
        fadeHiddenWindows.assign(windows.size(), FadeHiddenWindow{});
    }

    bool anyVisible = false;
    bool anyHiddenByFade = false;
    for (size_t i = 0; i < windows.size(); i++) {
        Window& win = *windows[i];
        GLFWwindow* handle = win.windowHandle();

        // Never apply whole-window opacity to a transparent framebuffer, even if
        // the master requests a different mode while this node is running.
        if (!nodeWindowContentBased && !glfwGetWindowAttrib(handle, GLFW_TRANSPARENT_FRAMEBUFFER)) {
            const float windowOpacity = hideInsteadOfFade ? 1.f : targetOpacity;
            // Compare with a small epsilon: layered window alpha is quantized to 1/255,
            // so an exact float comparison would re-apply the same value every frame.
            const float currentOpacity = glfwGetWindowOpacity(handle);
            const float opacityDiff = currentOpacity - windowOpacity;
            if (opacityDiff > 1.f / 256.f || opacityDiff < -1.f / 256.f) {
                glfwSetWindowOpacity(handle, windowOpacity);
            }
        }

        // Apply the current on-top setting before a fade can show the window again.
        const bool floating = glfwGetWindowAttrib(handle, GLFW_FLOATING) == GLFW_TRUE;
        if (onTop != floating) {
            glfwSetWindowAttrib(handle, GLFW_FLOATING, onTop ? GLFW_TRUE : GLFW_FALSE);
        }

        // GLFW cannot hide fullscreen windows: those fade to black and stay black.
        FadeHiddenWindow& state = fadeHiddenWindows[i];
        const bool hide = hideInsteadOfFade && targetOpacity <= 0.f && !glfwGetWindowMonitor(handle);
        if (hide != state.hidden && (state.hidden || win.isVisible())) {
#ifdef WIN32
            // GLFW can raise a window when showing it, even without taking focus.
            // Change native visibility while SGCT continues rendering and swapping.
            const bool raise = !hide && onTop;
            const UINT flags = SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE |
                               (hide ? SWP_HIDEWINDOW : SWP_SHOWWINDOW) |
                               (raise ? 0 : SWP_NOZORDER);
            if (SetWindowPos(glfwGetWin32Window(handle), raise ? HWND_TOPMOST : nullptr,
                             0, 0, 0, 0, flags)) {
                state.hidden = hide;
            }
#else
            // Keep rendering and swapping while hidden, so frame pacing and video timing
            // stay the same as when the window is shown.
            if (hide) {
                state.renderWhileHidden = win.isRenderingWhileHidden();
                win.setRenderWhileHidden(true);
                win.setVisible(false);
            } else {
                win.setVisible(true);
                win.setRenderWhileHidden(state.renderWhileHidden);
            }
            state.hidden = hide;
#endif // WIN32
        }
        anyVisible = anyVisible || (win.isVisible() && !state.hidden);
        anyHiddenByFade = anyHiddenByFade || state.hidden;
    }
    nodeWindowsAllHidden = anyHiddenByFade && !anyVisible;
}

// With every node window hidden by "hide instead of fading", SGCT still swaps them, but
// whether swapping a hidden window waits for the display depends on the driver (NVIDIA's
// does). If it does not, this node, and the master that waits for it, would render as fast
// as possible: cap the frame rate at the display refresh rate. Frames that already waited
// for the display are left alone.
static void throttleWhileHidden() {
    using Clock = std::chrono::steady_clock;
    static Clock::time_point lastFrame = Clock::now();
    const Clock::time_point now = Clock::now();
    if (nodeWindowsAllHidden) {
        const std::chrono::duration<double> period(1.0 / nodeDisplayRefreshRate);
        const Clock::duration elapsed = now - lastFrame;
        if (elapsed < period / 2) {
            std::this_thread::sleep_for(period - elapsed);
        }
    }
    lastFrame = Clock::now();
}

// Keeps node windows at the very top of the Z-order while they are floating (on-top).
// A non-C-Play window created after us with WS_EX_TOPMOST would otherwise stay above
// us until we are clicked into focus again, which makes opacity fades appear to "not
// work" when C-Play was started before such an app. Re-asserting HWND_TOPMOST without
// activation fixes the Z-order within the topmost band while leaving keyboard/mouse
// focus untouched.
#ifdef WIN32
// True when the window is a GLFW window of a C-Play process (this one or another node
// started on the same machine), compared by executable name.
static bool isCPlayGlfwWindow(HWND window) {
    WCHAR className[64];
    if (GetClassNameW(window, className, 64) <= 0 || lstrcmpW(className, L"GLFW30") != 0)
        return false;

    DWORD pid = 0;
    GetWindowThreadProcessId(window, &pid);
    if (pid == GetCurrentProcessId())
        return true;

    static std::wstring ownExeName = [] {
        WCHAR path[MAX_PATH];
        const DWORD len = GetModuleFileNameW(nullptr, path, MAX_PATH);
        const std::wstring full(path, len);
        return full.substr(full.find_last_of(L"\\/") + 1);
    }();

    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!process)
        return false;
    WCHAR path[MAX_PATH];
    DWORD len = MAX_PATH;
    const bool gotPath = QueryFullProcessImageNameW(process, 0, path, &len) != FALSE;
    CloseHandle(process);
    if (!gotPath)
        return false;
    const std::wstring full(path, len);
    return lstrcmpiW(full.substr(full.find_last_of(L"\\/") + 1).c_str(), ownExeName.c_str()) == 0;
}

static bool nodeWindowNeedsRaise(HWND handle) {
    // GLFW_FLOATING reports the requested setting. Restore the native flag if Windows
    // or another program has changed the window's position in the Z-order.
    if (!(GetWindowLongPtrW(handle, GWL_EXSTYLE) & WS_EX_TOPMOST))
        return true;

    // Look for a visible topmost window above this one. Skip sibling C-Play nodes
    // to avoid Z-order thrashing, but include other GLFW apps such as OpenSpace.
    for (HWND other = GetWindow(handle, GW_HWNDPREV); other; other = GetWindow(other, GW_HWNDPREV)) {
        if ((GetWindowLongPtrW(other, GWL_EXSTYLE) & WS_EX_TOPMOST) &&
            IsWindowVisible(other) && !isCPlayGlfwWindow(other)) {
            return true;
        }
    }
    return false;
}

static void assertNodeWindowsTopmost() {
    static DWORD lastAssertTime = 0;
    static HWND lastForeground = nullptr;
    const DWORD now = GetTickCount();
    const HWND foreground = GetForegroundWindow();

    // Recheck when another app takes focus, and poll for windows shown without activation.
    if (foreground == lastForeground && now - lastAssertTime < 500u)
        return;
    lastForeground = foreground;
    lastAssertTime = now;

    for (const std::unique_ptr<Window>& win : Engine::instance().thisNode().windows()) {
        GLFWwindow* window = win->windowHandle();
        if (!window || glfwGetWindowMonitor(window) || !glfwGetWindowAttrib(window, GLFW_FLOATING))
            continue;

        HWND handle = glfwGetWin32Window(window);
        if (handle && IsWindowVisible(handle) && nodeWindowNeedsRaise(handle)) {
            SetWindowPos(handle, HWND_TOPMOST, 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        }
    }
}

// True when the window's client area is exactly the rectangle of its monitor.
static bool nodeWindowCoversMonitor(HWND handle) {
    RECT client{};
    if (!GetClientRect(handle, &client))
        return false;
    POINT topLeft{client.left, client.top};
    POINT bottomRight{client.right, client.bottom};
    if (!ClientToScreen(handle, &topLeft) || !ClientToScreen(handle, &bottomRight))
        return false;
    MONITORINFO info{};
    info.cbSize = sizeof(info);
    if (!GetMonitorInfoW(MonitorFromWindow(handle, MONITOR_DEFAULTTONEAREST), &info))
        return false;
    return topLeft.x == info.rcMonitor.left && topLeft.y == info.rcMonitor.top &&
           bottomRight.x == info.rcMonitor.right && bottomRight.y == info.rcMonitor.bottom;
}

// GPU drivers stop compositing a window that exactly covers its monitor while it is the
// foreground window: they put its frames on the display directly, so the desktop no longer
// shows through (content-based mode) and window opacity fades have no visible effect
// (complete-window mode). It works again as soon as another window is activated, which is
// why node window transparency looked intermittent. Measured with tools/transparency-probe:
// a covering window that is focused or clicked loses composition, one that cannot be
// activated keeps it, in both modes.
// Windowed node windows that cover their monitor are therefore created without focus (see
// preWindow) and made non-activatable here: clicking them does not activate them, and they
// are not in the taskbar or Alt+Tab. Fullscreen windows keep the normal behaviour, as do
// nodes using NVIDIA swap groups, which rely on that direct presentation. Checked at
// startup and then once per second, in case a window is resized or monitors change.
static void keepNodeWindowsComposed(bool startup) {
    static ULONGLONG lastCheck = 0;
    static HWND reportedFocus = nullptr;
    const ULONGLONG now = GetTickCount64();
    if (!startup && now - lastCheck < 1000u)
        return;
    lastCheck = now;

    const bool swapGroups = Engine::instance().thisNode().isUsingSwapGroups();
    bool coveringWindowFocused = false;
    const std::vector<std::unique_ptr<Window>>& windows = Engine::instance().thisNode().windows();
    for (size_t i = 0; i < windows.size(); i++) {
        GLFWwindow* glfwWindow = windows[i]->windowHandle();
        HWND handle = glfwWindow ? glfwGetWin32Window(glfwWindow) : nullptr;
        if (!handle || glfwGetWindowMonitor(glfwWindow) || !nodeWindowCoversMonitor(handle))
            continue;

        if (swapGroups) {
            if (startup) {
                Log::Warning(std::format(
                    "Node window {} covers its monitor and this node uses swap groups: it keeps the normal "
                    "focus behaviour, so transparency and opacity fades do not show while it has focus", i));
            }
            continue;
        }

        const LONG_PTR exStyle = GetWindowLongPtrW(handle, GWL_EXSTYLE);
        const LONG_PTR wanted = (exStyle | WS_EX_NOACTIVATE) & ~static_cast<LONG_PTR>(WS_EX_APPWINDOW);
        if (exStyle != wanted) {
            // The taskbar and Alt+Tab only pick up the changed style when the window is shown again.
            const bool visible = IsWindowVisible(handle) != FALSE;
            if (visible)
                ShowWindow(handle, SW_HIDE);
            SetWindowLongPtrW(handle, GWL_EXSTYLE, wanted);
            if (visible)
                ShowWindow(handle, SW_SHOWNA);
            Log::Info(std::format(
                "Node window {} covers its monitor: made non-activatable so it stays in desktop composition "
                "(node window transparency and opacity fades)", i));
        }

        // Something can still activate it programmatically; report it once per occurrence.
        if (handle == GetForegroundWindow()) {
            coveringWindowFocused = true;
            if (reportedFocus != handle) {
                reportedFocus = handle;
                Log::Warning(std::format(
                    "Node window {} has the keyboard focus while it covers its monitor: transparency and "
                    "opacity fades may not show until another window is activated", i));
            }
        }
    }
    if (!coveringWindowFocused)
        reportedFocus = nullptr;
}
#endif // WIN32

// For windows that mix 2D and 3D viewports, enables the set of viewports matching
// the content currently being rendered. Window features (opacity/on-top) are handled
// by syncNodeWindowFeatures() so they keep working regardless of what is rendering.
static void applyWindowAndViewportState(bool show2Dcontent, bool show3Dcontent) {
    for (const std::unique_ptr<Window> &win : Engine::instance().thisNode().windows()) {
        bool exist2Dviewports = false;
        bool exist3Dviewports = false;

        for (const std::unique_ptr<Viewport> &vp : win->viewports()) {
            if (vp->eye() == FrustumMode::Mono) {
                exist2Dviewports = true;
            } else if (vp->eye() == FrustumMode::StereoLeft || vp->eye() == FrustumMode::StereoRight) {
                exist3Dviewports = true;
            }
        }

        if (exist2Dviewports && exist3Dviewports) {
            for (const std::unique_ptr<Viewport> &vp : win->viewports()) {
                if (show2Dcontent && (vp->eye() == FrustumMode::Mono)) {
                    vp->setEnabled(true);
                } else if (show3Dcontent && (vp->eye() == FrustumMode::StereoLeft || vp->eye() == FrustumMode::StereoRight)) {
                    vp->setEnabled(true);
                } else {
                    vp->setEnabled(false);
                }
            }
        }
    }
}

// Returns true while this node should show the NDI stream from the master instead of its own
// layer composition. The receiver only exists while that state is on.
static bool updateMasterNdiLayer(const glm::vec3 &rotXYZ, const glm::vec3 &translateXYZ) {
#ifdef NDI_SUPPORT
    const int ndiState = SyncHelper::instance().variables.masterNdiOnNodes;
    const std::string &ndiName = SyncHelper::instance().variables.masterNdiName;

    // Drop the receiver when the state is off or the master publishes under another name.
    if (masterNdiLayer && (ndiState <= 0 || masterNdiLayer->filepath() != ndiName)) {
        masterNdiLayer->stop();
        masterNdiLayer.reset(); // destructor releases the receiver and the GL resources
    }

    if (ndiState <= 0)
        return false;

    // The master sender is not running yet, so there is nothing to receive.
    if (ndiName.empty())
        return true;

    if (!masterNdiLayer) {
        masterNdiLayer = std::make_shared<NdiLayer>();
        masterNdiLayer->setTitle(ndiName);
        masterNdiLayer->setFilePath(ndiName);
        masterNdiLayer->enableAudio(false);
        masterNdiLayer->initialize();
    }

    masterNdiLayer->update();

    if (ndiState == 1) {
        // The master publishes the main video, so map it the way the main video is mapped.
        masterNdiLayer->setAlpha(SyncHelper::instance().variables.alpha);
        masterNdiLayer->setGridMode(static_cast<uint8_t>(SyncHelper::instance().variables.gridToMapOn));
        masterNdiLayer->setStereoMode(static_cast<uint8_t>(SyncHelper::instance().variables.stereoscopicMode));
        masterNdiLayer->setRotate(rotXYZ);
        masterNdiLayer->setTranslate(translateXYZ);
    } else {
        // 3 = the fisheye rendering on the dome; 2 and 4 = the 16:9 perspective respectively
        // sphere view on a plane, all flat.
        masterNdiLayer->setAlpha(1.f);
        masterNdiLayer->setGridMode(static_cast<uint8_t>(ndiState == 3 ? BaseLayer::GridMode::Dome : BaseLayer::GridMode::Plane));
        masterNdiLayer->setStereoMode(static_cast<uint8_t>(BaseLayer::StereoMode::No_2D));
        masterNdiLayer->setRotate(glm::vec3(0.f));
        masterNdiLayer->setTranslate(glm::vec3(0.f));
    }

    masterNdiLayer->setPlaneDistance(SyncHelper::instance().variables.planeDistance);
    masterNdiLayer->setPlaneElevation(SyncHelper::instance().variables.planeElevation);
    masterNdiLayer->setPlaneAzimuth(SyncHelper::instance().variables.planeAzimuth);
    masterNdiLayer->setPlaneHorizontal(SyncHelper::instance().variables.planeHorizontal);
    masterNdiLayer->setPlaneVertical(SyncHelper::instance().variables.planeVertical);
    masterNdiLayer->setPlaneSize(glm::vec2(float(SyncHelper::instance().variables.planeWidth),
                                           float(SyncHelper::instance().variables.planeHeight)),
                                 static_cast<uint8_t>(SyncHelper::instance().variables.planeConsiderAspectRatio));

    if (masterNdiLayer->ready()) {
        layerRender->addLayer(masterNdiLayer);
    }

    const bool show3Dcontent = (masterNdiLayer->stereoMode() > 0) && (SyncHelper::instance().variables.viewMode != 1);
    applyWindowAndViewportState(!show3Dcontent, show3Dcontent);

    return true;
#else
    (void)rotXYZ;
    (void)translateXYZ;
    return false;
#endif
}

static void postSyncPreDraw() {
    // The master asks the nodes to close through the sync frame (terminateNodes) and, when a
    // DataTransfer connection exists, also with a quit command on that channel.
    const bool quitRequested = !Engine::instance().isMaster() && NodeShutdownCoordinator::isReady() &&
                               NodeShutdownCoordinator::instance().quitRequested();
    if (SyncHelper::instance().variables.terminateNodes || quitRequested) {
        if (!Engine::instance().isMaster()) {
            // Tell the master this node is on its way out; "closed" follows from cleanup().
            if (NodeShutdownCoordinator::isReady())
                NodeShutdownCoordinator::instance().reportClosing();
            Engine::instance().terminate();
        }
        return;
    }

    if (shuttingDown)
        return;

    // Apply synced commands
    if (!Engine::instance().isMaster()) {
        const bool generalLoggingEnabled = SyncHelper::instance().variables.generalLoggingEnabled.load();
        if (!nodeGeneralLoggingInitialized || generalLoggingEnabled != nodeGeneralLoggingApplied) {
            nodeGeneralLoggingInitialized = true;
            nodeGeneralLoggingApplied = generalLoggingEnabled;
            if (generalLoggingEnabled) {
                if (nodeGeneralLogFileId < 0) {
                    nodeGeneralLogFileId = LogFileWriter::open("./data/log/cplay_general.log");
                    if (nodeGeneralLogFileId < 0)
                        Log::Error("Could not open node general log file './data/log/cplay_general.log'");
                }
                Log::instance().setNotifyLevel(Log::Level::Debug);
                Log::Info("General logging enabled by master on this node");
            } else {
                if (nodeGeneralLogFileId >= 0) {
                    Log::Info("General logging disabled by master on this node");
                    LogFileWriter::close(nodeGeneralLogFileId);
                    nodeGeneralLogFileId = -1;
                }
                // Preserve command-line logging when the UI setting is disabled.
                auto level = Log::Level::Error;
                if (logLevel == "debug") level = Log::Level::Debug;
                else if (logLevel == "info") level = Log::Level::Info;
                else if (logLevel == "warn") level = Log::Level::Warning;
                Log::instance().setNotifyLevel(level);
            }
        }

        // Keep window features (opacity/on-top) in sync every frame, independent of
        // which layers are rendering. This makes fades work even when no media is
        // playing and keeps the windows on top regardless of focus or start order.
        syncNodeWindowFeatures();

#ifdef WIN32
        keepNodeWindowsComposed(false);
        assertNodeWindowsTopmost();
#endif // WIN32

        if (!backgroundImageLayer || !foregroundImageLayer || !overlayImageLayer
            || !mainVideoLayer || !mainSubtitleLayer || !layerRender) {
            return;
        }

        std::vector<PendingLayerPacket> layerPackets;
        bool hasPendingLayerPackets = false;
        bool hasFullLayerSync = false;
        bool newPreLoadLayers = false;
        {
            std::lock_guard<std::mutex> lock(pendingLayerPacketsMutex);
            if (pendingLayerPacketsAvailable) {
                layerPackets = std::move(pendingLayerPackets);
                hasPendingLayerPackets = true;
                hasFullLayerSync = pendingLayerPacketsFullSync;
                newPreLoadLayers = pendingPreLoadLayers;
                pendingLayerPacketsAvailable = false;
                pendingLayerPacketsFullSync = false;
                pendingPreLoadLayers = false;
            }
        }

        if (hasPendingLayerPackets) {
            preLoadLayers = newPreLoadLayers;

            if (hasFullLayerSync) {
                std::vector<std::shared_ptr<BaseLayer>> layersToKeep;
                layersToKeep.reserve(layerPackets.size());

                for (const PendingLayerPacket& packet : layerPackets) {
                    auto kept = find_if(layersToKeep.begin(), layersToKeep.end(),
                                        [&packet](const std::shared_ptr<BaseLayer>& layer) { return layer && layer->identifier() == packet.id; });

                    std::shared_ptr<BaseLayer> layer;
                    if (kept != layersToKeep.end()) {
                        layer = *kept;
                    }
                    else {
                        auto existing = find_if(secondaryLayers.begin(), secondaryLayers.end(),
                                                [&packet](const std::shared_ptr<BaseLayer>& layer) { return layer && layer->identifier() == packet.id; });
                        // Guard against decoding a payload into a layer of a
                        // different type, which would corrupt the layer state.
                        // The layer is dropped and re-created instead.
                        if (existing != secondaryLayers.end()
                            && static_cast<int>((*existing)->type()) != packet.layerType
                            && packet.fullSync) {
                            existing = secondaryLayers.end();
                        }
                        if (existing != secondaryLayers.end()) {
                            layer = *existing;
                        }
                        else if (packet.fullSync) {
                            BaseLayer* newLayer = BaseLayer::createLayer(false, packet.layerType, get_proc_address_glfw_v1, get_proc_address_glfw_v2, std::to_string(packet.id), packet.id);
                            if (newLayer) {
                                layer = std::shared_ptr<BaseLayer>(newLayer);
                            }
                            else {
                                Log::Warning("Decode: failed to create layer type=" + std::to_string(packet.layerType) + " id=" + std::to_string(packet.id));
                                continue;
                            }
                        }
                    }

                    if (!layer) {
                        continue;
                    }

                    unsigned int packetPos = 0;
                    if (packet.fullSync) {
                        layer->decodeFull(packet.payload, packetPos);
                    }
                    else {
                        layer->decodeAlways(packet.payload, packetPos);
                    }
                    if (packetPos > packet.payload.size()) {
                        Log::Warning("Decode: layer payload overrun for layer " + std::to_string(packet.id));
                        continue;
                    }

                    if (kept == layersToKeep.end()) {
                        layersToKeep.push_back(layer);
                    }
                }

                secondaryLayersToKeep = std::move(layersToKeep);
                updateLayers = true;
            }
            else {
                for (const PendingLayerPacket& packet : layerPackets) {
                    auto existing = find_if(secondaryLayers.begin(), secondaryLayers.end(),
                                            [&packet](const std::shared_ptr<BaseLayer>& layer) { return layer && layer->identifier() == packet.id; });
                    if (existing == secondaryLayers.end()) {
                        continue;
                    }

                    unsigned int packetPos = 0;
                    (*existing)->decodeAlways(packet.payload, packetPos);
                    if (packetPos > packet.payload.size()) {
                        Log::Warning("Decode: always payload overrun for layer " + std::to_string(packet.id));
                    }
                }
            }
        }

        // Handle screenshot request from master
        if (SyncHelper::instance().variables.takeScreenshot) {
            if (!SyncHelper::instance().variables.screenshotPath.empty()) {
                Engine::instance().setCapturePath(SyncHelper::instance().variables.screenshotPath);
            }
            Engine::instance().setCaptureFromBackBuffer(SyncHelper::instance().variables.captureBackBuffer);
            Engine::instance().takeScreenshot();
            SyncHelper::instance().variables.takeScreenshot = false;
        }

        // Delete layers left in old container, and update to new
        // Needs to be done in this function, not in the deserialization.
        if (updateLayers) {
            // Process all layers that will be kept (including newly created ones)
            for (auto& layer : secondaryLayersToKeep) {
                if (layer && layer->needSync()) {
                    if (layer->gridMode() == BaseLayer::GridMode::Plane) {
                        layer->updatePlane();
                    }
                    layer->setHasSynced();
                }
            }
            // Replace old with new; layers no longer referenced are destroyed via shared_ptr
            secondaryLayers = std::move(secondaryLayersToKeep);
            secondaryLayersToKeep.clear();
            updateLayers = false;
#ifdef CAPTURE_LAYER
            CaptureLayer::processPendingGLCleanup();
#endif
        }

        glm::vec3 rotXYZ = glm::vec3(float(SyncHelper::instance().variables.rotateX),
                                     float(SyncHelper::instance().variables.rotateY),
                                     float(SyncHelper::instance().variables.rotateZ));

        glm::vec3 translateXYZ = glm::vec3(float(SyncHelper::instance().variables.translateX) / 100.f,
                                           float(SyncHelper::instance().variables.translateY) / 100.f,
                                           float(SyncHelper::instance().variables.translateZ) / 100.f);

        bool newImage = false;

        // Process background image loading
        newImage = backgroundImageLayer->processImageUpload(SyncHelper::instance().variables.bgImageFile, SyncHelper::instance().variables.bgImageFileDirty);
        if (newImage) {
            backgroundImageLayer->setRotate(rotXYZ);
            backgroundImageLayer->setTranslate(translateXYZ);
        }
        SyncHelper::instance().variables.bgImageFileDirty = false;

        // Process foreground image loading
        newImage = foregroundImageLayer->processImageUpload(SyncHelper::instance().variables.fgImageFile, SyncHelper::instance().variables.fgImageFileDirty);
        if (newImage) {
            foregroundImageLayer->setRotate(rotXYZ);
            foregroundImageLayer->setTranslate(translateXYZ);
        }
        SyncHelper::instance().variables.fgImageFileDirty = false;

        // Process overlay image loading
        newImage = overlayImageLayer->processImageUpload(SyncHelper::instance().variables.overlayFile, SyncHelper::instance().variables.overlayFileDirty);
        SyncHelper::instance().variables.overlayFileDirty = false;

        // If multi-video is being disabled on master, clear sub-players on node first.
        // This must happen BEFORE loading the new file so the parent mpv instance
        // can take over without old sub-players interfering.
#ifdef MULTI_VIDEO_LAYER
        if (!SyncHelper::instance().variables.multiVideoEnabled && mainVideoLayer && mainVideoLayer->hasSubLayers()) {
            mainVideoLayer->disableMultiVideo();
        }
#endif

        pendingMainVideo.consume();
        auto &mix = SyncHelper::instance().mix;
        auto &vars = SyncHelper::instance().variables;
        const bool promote = vars.loadFile && mix.takeId != 0 && mix.takeId == preparedVideoId;
        if (promote) {
            // Keep the outgoing layer's placement and clock. Only the new live layer
            // follows the main transport, plane and section updates below.
            // Routing changed since the cue was ready applies too (worker thread).
            cplay::audio::mirrorJackConnections(mainVideoLayer->jackName(), secondVideoLayer->jackName());
            std::replace(primaryLayers.begin(), primaryLayers.end(),
                         std::shared_ptr<BaseLayer>(mainVideoLayer), std::shared_ptr<BaseLayer>(secondVideoLayer));
            std::swap(mainVideoLayer, secondVideoLayer);
            mainVideoLayer->setLoadStart(0.);
            secondVideoLayer->setFreeRunning(true);
            preparedVideoId = 0;
            dissolving = true;
        }
        // A node that has the previous cue can seek in place. A new or
        // reconnected node still gets the full prepare payload below.
        if (preparedVideoId && mix.dirty && mix.prepareId && mix.seekFromId == preparedVideoId) {
            secondVideoLayer->setTimePosition(mix.position, true);
            preparedVideoId = mix.prepareId;
            mix.dirty = false;
        }
        if (secondVideoLayer && ((dissolving && mix.progress >= 1.f)
            || (preparedVideoId && preparedVideoId != mix.prepareId))) {
            secondVideoLayer->setTimePause(true, false);
            secondVideoLayer->unload();
            secondVideoLayer->setLoadStart(0.);
            secondVideoLayer->setFreeRunning(false);
            dissolving = false;
            preparedVideoId = 0;
        }
        if (mix.prepareId && mix.prepareId != preparedVideoId && mix.dirty && !dissolving) {
            if (!secondVideoLayer) {
                secondVideoLayer = std::make_shared<decltype(mainVideoLayer)::element_type>(
                    get_proc_address_glfw_v1, allowDirectRendering, !logFilePath.empty() || !logLevel.empty(), logLevel);
                secondVideoLayer->setJackName("cplay-main-b");
                secondVideoLayer->initializeAndLoad({});
            }
            NodeMainVideo standby;
            resolveNodeMainVideo(standby, mix);
            preparedVideoId = mix.prepareId;
            secondVideoLayer->setTimePause(true, false);
            secondVideoLayer->setVolume(0);
            secondVideoLayer->setLoopTime(0, 0, false);
            secondVideoLayer->setAudioFiles(standby.audioFiles);
            secondVideoLayer->setVideoDisabled(standby.videoDisabled);
            secondVideoLayer->enableAudio(vars.enableAudioOnNodes && (!standby.fromFolder || !standby.audioFiles.empty()));
            secondVideoLayer->setLoadAudioInVidFolder(vars.loadAudioInVidFolder);
            secondVideoLayer->setAudioId(mix.audioId);
            secondVideoLayer->setAudioTrackByFile(standby.fromFolder, mix.audioTrackFile);
            // A video seeks on VIDEO_RECONFIG. Audio-only nodes need the same
            // start time in the load command because no video event will arrive.
            secondVideoLayer->setLoadStart(standby.videoDisabled ? mix.position : 0.);
            secondVideoLayer->setTimePosition(mix.position, false);
            secondVideoLayer->loadFile(standby.path, true);
            mix.dirty = false;
        }

        const NodeMainVideo& nodeVideo = resolveNodeMainVideo(nodeMainVideo, vars);
        if (!SyncHelper::instance().variables.loadedFile.empty()) {
            // Node media folder: this node's own video and/or audio files, set before the load.
            mainVideoLayer->setAudioFiles(nodeVideo.fromFolder ? nodeVideo.audioFiles : std::vector<std::string>{});
            mainVideoLayer->setVideoDisabled(nodeVideo.fromFolder && nodeVideo.videoDisabled);
            // Load new MPV file (sub-players already cleared if multi-video was active)
            if (!promote)
                mainVideoLayer->loadFile(nodeVideo.path, vars.loadFile);
            if (SyncHelper::instance().variables.loadFile)
                mainVideoLoadId = SyncHelper::instance().variables.loadFileId;
            SyncHelper::instance().variables.loadFile = false;
        }

#ifdef MULTI_VIDEO_LAYER
        // Apply multi-video composition on node when config has changed
        if (SyncHelper::instance().variables.multiVideoConfigDirty) {
            SyncHelper::instance().variables.multiVideoConfigDirty = false;
            if (SyncHelper::instance().variables.multiVideoEnabled &&
                !SyncHelper::instance().variables.multiVideoConfig.empty()) {
                mainVideoLayer->setCompositionJson(SyncHelper::instance().variables.multiVideoConfig);
                mainVideoLayer->applyCompositionOnNode();
            } else {
                mainVideoLayer->disableMultiVideo();
            }
        }
#endif

        layerRender->clearLayers();

        // When the master NDI stream is shown, it is the only thing rendered on this node.
        const bool masterNdiActive = updateMasterNdiLayer(rotXYZ, translateXYZ);

        // Background image layer
        // A fully visible main video hides it, also while a file loads or nothing is loaded,
        // so it never shows through between loads. A plane does not cover the background.
        // In color mode, draw() fills the viewport with the color instead of rendering the image.
        // A dome video with a fisheye crop covers only part of the dome: what is behind it shows.
        const bool mainVideoCropped = SyncHelper::instance().variables.gridToMapOn == 2
            && SyncHelper::instance().variables.fisheyeCropEnabled;
        const bool backgroundShown = !masterNdiActive &&
            (SyncHelper::instance().variables.alpha < 1.f || SyncHelper::instance().variables.gridToMapOn == 1 || mainVideoCropped) &&
            SyncHelper::instance().variables.alphaBg > 0.f;
        nodeBackgroundColorShown = backgroundShown && SyncHelper::instance().variables.backgroundMode == 1;
        if (backgroundShown && SyncHelper::instance().variables.backgroundMode == 0 &&
            backgroundImageLayer->ready()) {
            backgroundImageLayer->setAlpha(SyncHelper::instance().variables.alphaBg);
            backgroundImageLayer->setGridMode(static_cast<uint8_t>(SyncHelper::instance().variables.gridToMapOnBg));
            backgroundImageLayer->setStereoMode(static_cast<uint8_t>(SyncHelper::instance().variables.stereoscopicModeBg));
            layerRender->addLayer(backgroundImageLayer);
        }

        // Custom layers with hierarchy BACK
        // Should stop if mainVideoLayer is full visible
        // Rendered top to bottom, so need to add them the other way around...
        for (auto it = secondaryLayers.rbegin(); !masterNdiActive && it != secondaryLayers.rend(); ++it) {
            std::shared_ptr<BaseLayer> layer = (*it);
            if (!layer)
                continue;
            layer->enableAudio(SyncHelper::instance().variables.enableAudioOnNodes);
            if (layer->hierarchy() == BaseLayer::LayerHierarchy::BACK) {
                layer->updateAudioSpatialSource(); // spatial audio mapping follows the layer
                if (layer->shouldUpdate()) {
                    if (!layer->hasInitialized()) {
                        layer->initialize();
                    }
                    if (!layer->ready()) {
                        layer->update(false);
                    }
                    else if (layer->ready() && (layer->alpha() > 0.f) && (SyncHelper::instance().variables.alpha < 1.f || mainVideoCropped)) {
                        layer->update();
                        layer->setTranslate(translateXYZ);
                        layerRender->addLayer(layer);
                    }
                }
                else if ((preLoadLayers || layer->shouldPreLoad()) && !layer->ready()) {
                    if (!layer->hasInitialized()) {
                        layer->initialize();
                    }
                    layer->update(false);
                }
            }
        }

        // Main video/media layer
        if (!masterNdiActive && mainVideoLayer->renderingIsOn()) {
            if (mainVideoLayer->ready() && SyncHelper::instance().variables.alpha > 0.f) {                
                mainVideoLayer->setAlpha(SyncHelper::instance().variables.alpha);
                mainVideoLayer->setGridMode(static_cast<uint8_t>(SyncHelper::instance().variables.gridToMapOn));
                mainVideoLayer->setStereoMode(static_cast<uint8_t>(SyncHelper::instance().variables.stereoscopicMode));
                mainVideoLayer->setRotate(rotXYZ);
                mainVideoLayer->setTranslate(translateXYZ);
                mainVideoLayer->setFisheyeCrop(mainVideoFisheyeCrop());
                if (dissolving && secondVideoLayer->ready()) {
                    // Source-over: keep the lower picture opaque at full visibility.
                    const float incoming = vars.alpha * mix.progress;
                    secondVideoLayer->setAlpha((vars.alpha - incoming) / (1.f - incoming));
                    layerRender->addLayer(secondVideoLayer);
                    mainVideoLayer->setAlpha(incoming);
                }
                layerRender->addLayer(mainVideoLayer);

                //Add subtitle if exists
                if (mainSubtitleLayer->hasText()) {
                    layerRender->addLayer(mainSubtitleLayer);
                    mainSubtitleLayer->update(true);
                }
            }

            if (overlayImageLayer->ready() && SyncHelper::instance().variables.alpha > 0.f) {
                overlayImageLayer->setAlpha(SyncHelper::instance().variables.alpha);
                overlayImageLayer->setGridMode(static_cast<uint8_t>(SyncHelper::instance().variables.gridToMapOn));
                overlayImageLayer->setStereoMode(static_cast<uint8_t>(SyncHelper::instance().variables.stereoscopicMode));
                overlayImageLayer->setRotate(rotXYZ);
                overlayImageLayer->setTranslate(translateXYZ);
                layerRender->addLayer(overlayImageLayer);
            }

            // If we have 2D and 3D viewports defined, deside based on renderParams which to render
            // 1. Check what stereo mode we should choose
            // 2. For each window, check if there is a mix of viewports (2D and 3D). If not mix, skip step 3 (for that window).
            // 3. Enable/disable viewport based on defined stereo mode

            // Step 1
            bool show2Dcontent = false;
            bool show3Dcontent = false;
            bool has3Dplane = false;
            bool hasLeftEye = false;
            bool hasRightEye = false;

            for (const auto &layer : layerRender->getLayers()) {
                // Check main layer
                if (layer->stereoMode() > 0) {
                    show3Dcontent = true;
                    if (layer->gridMode() == 1) {
                        has3Dplane = true;
                    }
                } else {
                    // Check eye mode for split-eye 3D detection
                    if (layer->eyeMode() == BaseLayer::Left) {
                        hasLeftEye = true;
                    } else if (layer->eyeMode() == BaseLayer::Right) {
                        hasRightEye = true;
                    } else {
                        show2Dcontent = true;
                    }
                }

                // Check sublayers if present
                if (layer->hasSubLayers()) {
                    for (const auto &sublayer : layer->getSubLayers()) {
                        if (sublayer->type() == BaseLayer::LayerType::AUDIO)
                            continue; // audio-only sub-player, does not affect viewports
                        if (sublayer->stereoMode() > 0) {
                            show3Dcontent = true;
                            if (sublayer->gridMode() == 1) {
                                has3Dplane = true;
                            }
                        } else {
                            if (sublayer->eyeMode() == BaseLayer::Left) {
                                hasLeftEye = true;
                            } else if (sublayer->eyeMode() == BaseLayer::Right) {
                                hasRightEye = true;
                            } else {
                                show2Dcontent = true;
                            }
                        }
                    }
                }
            }

            // Enable 3D if direct stereo mode found OR both left and right eyes detected
            if ((hasLeftEye && hasRightEye) || show3Dcontent) {
                show3Dcontent = true;
                show2Dcontent = false;
            } else {
                show2Dcontent = true;
            }
            // If we have one 3D renderParam visible, it takes president
            if (show3Dcontent) {
                show2Dcontent = false;
            } else { // If not 2D or 3D, still enable 2D viewports
                show2Dcontent = true;
            }

            // If viewMode==1, that means the user has asked to force all content to 2D
            if (SyncHelper::instance().variables.viewMode == 1) {
                show2Dcontent = true;
                show3Dcontent = false;
            }

            applyWindowAndViewportState(show2Dcontent, show3Dcontent);
        }

        // Custom layers with hierarchy FRONT
        // Rendered top to bottom, so need to add them the other way around...
        for (auto it = secondaryLayers.rbegin(); !masterNdiActive && it != secondaryLayers.rend(); ++it) {
            std::shared_ptr<BaseLayer> layer = (*it);
            if (!layer)
                continue;
            layer->enableAudio(SyncHelper::instance().variables.enableAudioOnNodes);
            if (layer->hierarchy() == BaseLayer::LayerHierarchy::FRONT) {
                layer->updateAudioSpatialSource(); // spatial audio mapping follows the layer
                if (layer->shouldUpdate()) {
                    if (!layer->hasInitialized()) {
                        layer->initialize();
                    }
                    if (!layer->ready()) {
                        layer->update(false);
                    }
                    else if (layer->ready() && (layer->alpha() > 0.f)) {
                        layer->update();
                        layer->setTranslate(translateXYZ);
                        layerRender->addLayer(layer);
                    }
                }
                else if ((preLoadLayers || layer->shouldPreLoad()) && !layer->ready()) {
                    if (!layer->hasInitialized()) {
                        layer->initialize();
                    }
                    layer->update(false);
                }
            }
        }

        // Foreground image layer
        if (!masterNdiActive && foregroundImageLayer->ready() && SyncHelper::instance().variables.alphaFg > 0.f) {
            foregroundImageLayer->setAlpha(SyncHelper::instance().variables.alphaFg);
            foregroundImageLayer->setGridMode(static_cast<uint8_t>(SyncHelper::instance().variables.gridToMapOnFg));
            foregroundImageLayer->setStereoMode(static_cast<uint8_t>(SyncHelper::instance().variables.stereoscopicModeFg));
            layerRender->addLayer(foregroundImageLayer);
        }

        // Set properties of main mpv layer
        mainVideoLayer->setTimePause(SyncHelper::instance().variables.paused);
        mainVideoLayer->setEOFMode(SyncHelper::instance().variables.eofMode);
        // A node media folder without audio files makes this a video-only node.
        mainVideoLayer->enableAudio(SyncHelper::instance().variables.enableAudioOnNodes &&
            (!nodeMainVideo.fromFolder || !nodeMainVideo.audioFiles.empty()));
        // From a node media folder the track is chosen by file name, not by the master's track number.
        mainVideoLayer->setAudioTrackByFile(nodeMainVideo.fromFolder, SyncHelper::instance().variables.audioTrackFile);
        if (SyncHelper::instance().variables.enableAudioOnNodes) {
            mainVideoLayer->setLoadAudioInVidFolder(SyncHelper::instance().variables.loadAudioInVidFolder);
            mainVideoLayer->setAudioId(SyncHelper::instance().variables.audioId);
        }
        // Multi-video sub-players choose their audio from the composition, so they follow the
        // volume/mute controls whether or not "audio on nodes" is enabled.
        if (SyncHelper::instance().variables.enableAudioOnNodes || mainVideoLayer->hasSubLayers()) {
            mainVideoLayer->setVolume(static_cast<int>(vars.volume * (dissolving ? std::cbrt(mix.progress) : 1.f)));
            if (dissolving) {
                secondVideoLayer->setVolume(static_cast<int>(vars.volume * std::cbrt(1.f - mix.progress)));
                secondVideoLayer->setVolumeMute(vars.volumeMute);
            }
            mainVideoLayer->setVolumeMute(SyncHelper::instance().variables.volumeMute);
        }
        mainVideoLayer->setTimePosition(
            SyncHelper::instance().variables.timePosition,
            !promote && SyncHelper::instance().variables.timeDirty);
        if (SyncHelper::instance().variables.loopTimeDirty) {
            mainVideoLayer->setLoopTime(
                SyncHelper::instance().variables.loopTimeA,
                SyncHelper::instance().variables.loopTimeB,
                SyncHelper::instance().variables.loopTimeEnabled);
        }
        if (SyncHelper::instance().variables.eqDirty) {
            mainVideoLayer->setValue("contrast", SyncHelper::instance().variables.eqContrast);
            mainVideoLayer->setValue("brightness", SyncHelper::instance().variables.eqBrightness);
            mainVideoLayer->setValue("gamma", SyncHelper::instance().variables.eqGamma);
            mainVideoLayer->setValue("saturation", SyncHelper::instance().variables.eqSaturation);
        }
        if (SyncHelper::instance().variables.speedDirty) {
            mainVideoLayer->setValue("speed", SyncHelper::instance().variables.playbackSpeed);
        }

        // Set latest plane details for all primary layers
        glm::vec2 planeSize = glm::vec2(float(SyncHelper::instance().variables.planeWidth), float(SyncHelper::instance().variables.planeHeight));
        for (auto &layer : primaryLayers) {
            if (!layer)
                continue;
            layer->setPlaneDistance(SyncHelper::instance().variables.planeDistance);
            layer->setPlaneElevation(SyncHelper::instance().variables.planeElevation);
            layer->setPlaneAzimuth(SyncHelper::instance().variables.planeAzimuth);
            layer->setPlaneHorizontal(SyncHelper::instance().variables.planeHorizontal);
            layer->setPlaneVertical(SyncHelper::instance().variables.planeVertical);
            layer->setPlaneSize(planeSize, static_cast<uint8_t>(SyncHelper::instance().variables.planeConsiderAspectRatio));
        }
        // Only plane consideration for subtitle layer (as other plane parameters are set individually)
        mainSubtitleLayer->setPlaneSize(planeSize, static_cast<uint8_t>(SyncHelper::instance().variables.planeConsiderAspectRatio));

        // Set new general dome/sphere details
        layerRender->updateMeshes(SyncHelper::instance().variables.radius, SyncHelper::instance().variables.fov);
    }

    if (Engine::instance().isMaster()) {
        return;
    }

    // Update/render the frame from MPV pipeline
    // SGCT paces the dissolve. Waiting for each decoder's presentation time
    // in sequence would delay the whole frame by up to two video periods.
    // A prepared cue is paused and never waits, so until its dissolve starts
    // the live video keeps its normal frame timing.
    mainVideoLayer->setBlockForTargetTime(!dissolving);
    mainVideoLayer->updateFrame();
    if (preparedVideoId || dissolving) {
        secondVideoLayer->setBlockForTargetTime(false);
        secondVideoLayer->updateFrame();
        if (preparedVideoId && NodeLoaderVerifier::isReady()) {
            using Progress = MpvLayer::LoadProgress;
            auto progress = secondVideoLayer->loadProgress();
            // Confirm a draw after the seek settles. The previous frame can
            // still be in the FBO when mpv first clears its seeking flag.
            static int settledId = 0;
            if (progress == Progress::Ready && (!secondVideoLayer->seekSettledAt(SyncHelper::instance().mix.position)
                || (secondVideoLayer->renderingIsOn() && !secondVideoLayer->ready()))) {
                settledId = 0;
                progress = Progress::Loading;
            } else if (progress == Progress::Ready && settledId != preparedVideoId) {
                settledId = preparedVideoId;
                progress = Progress::Loading;
            }
            // Once per cue, with its audio output open: the live player's JACK routing.
            static int mirroredId = 0;
            if (progress == Progress::Ready && mirroredId != preparedVideoId) {
                mirroredId = preparedVideoId;
                cplay::audio::mirrorJackConnections(mainVideoLayer->jackName(), secondVideoLayer->jackName());
            }
            NodeLoaderVerifier::instance().reportMainVideo(preparedVideoId, progress, true);
        }
    }
}

// The background image the sync test pattern takes its layout (grid mode, stereo mode and
// size) from: a loaded background image in image mode, shown or not, in a grid mode the
// pattern supports.
static bool syncTestSurface(SyncTestPattern::Surface &surface) {
    if (!backgroundImageLayer || !backgroundImageLayer->ready() ||
        SyncHelper::instance().variables.backgroundMode != 0)
        return false;
    surface.gridMode = SyncHelper::instance().variables.gridToMapOnBg;
    surface.stereoMode = SyncHelper::instance().variables.stereoscopicModeBg;
    surface.width = backgroundImageLayer->width();
    surface.height = backgroundImageLayer->height();
    surface.domeFov = float(SyncHelper::instance().variables.fov);
    return SyncTestPattern::supportsGridMode(surface.gridMode) && surface.width > 0 && surface.height > 0;
}

// The sync test pattern: rendered for the background image and placed as that image, or
// else over the whole dome.
static void drawSyncTestPattern(const RenderData &data, SyncTestPattern::Mode mode) {
    const uint32_t frame = SyncHelper::instance().variables.syncTestFrame.load();
    const float angle = float(SyncHelper::instance().variables.angle);
    const int nodeId = ClusterManager::instance().thisNodeId();

    SyncTestPattern::Surface surface;
    if (syncTestSurface(surface)) {
        int width = 0, height = 0;
        const unsigned int texture = syncTestPattern.renderTexture(data.window, surface, mode, frame, width, height);
        if (texture != 0) {
            if (!syncTestLayer)
                syncTestLayer = std::make_shared<TextureLayer>("Sync test pattern");
            const BaseLayer &bg = *backgroundImageLayer;
            TextureLayer &layer = *syncTestLayer;
            layer.pointToTexture(texture, width, height);
            layer.setGridMode(static_cast<uint8_t>(surface.gridMode));
            layer.setStereoMode(static_cast<uint8_t>(surface.stereoMode));
            layer.setFlipY(false);
            layer.setAlpha(1.f);
            layer.setRotate(bg.rotate());
            layer.setTranslate(bg.translate());
            layer.setRoiEnabled(bg.roiEnabled());
            layer.setRoi(bg.roi());
            layer.setPlaneAzimuth(bg.planeAzimuth());
            layer.setPlaneElevation(bg.planeElevation());
            layer.setPlaneRoll(bg.planeRoll());
            layer.setPlaneDistance(bg.planeDistance());
            layer.setPlaneHorizontal(bg.planeHorizontal());
            layer.setPlaneVertical(bg.planeVertical());
            layer.setPlaneCircular(bg.planeCircular());
            layer.setPlaneCentreDegrees(bg.planeCentreDegrees());
            layer.setPlaneWidthDegrees(bg.planeWidthDegrees());
            layer.setPlaneSize(glm::vec2(float(bg.planeWidth()), float(bg.planeHeight())), bg.planeAspectRatio());
            if (surface.gridMode == BaseLayer::GridMode::Plane)
                layer.updatePlane();

            // The eye the content is rendered for (see LayersRenderer::renderLayers()).
            sgct::FrustumMode eye = data.frustumMode;
            if (SyncHelper::instance().variables.viewMode == 1 && eye == sgct::FrustumMode::StereoRight)
                eye = sgct::FrustumMode::StereoLeft;
            layerRender->setGlobalAlpha(1.f);
            layerRender->renderLayer(data, syncTestLayer.get(), eye, angle);
            syncTestPattern.drawLabel(data, nodeId, syncTestLateFrames);
            return;
        }
    }
    syncTestPattern.draw(data, mode, frame, angle, nodeId, syncTestLateFrames);
}

static void draw(const RenderData &data) {
    if (shuttingDown || Engine::instance().isMaster() || !layerRender)
        return;

    glDisable(GL_DEPTH_TEST);
    glDepthMask(false);

    glDisable(GL_BLEND);

    // The synced window opacity drives the background clear color alpha. Re-clear this
    // viewport's FBO region: SGCT already set the scissor rect for exactly this viewport/eye
    // in setupViewport() and disabled the test after its own (0,0,0,0) clear but left the
    // rect. This replaces that hardcoded clear for this region without touching SGCT, so
    // unrendered areas fade between opaque black and fully transparent while rendered
    // content keeps its own per-pixel alpha.
    // In background color mode the color, faded by the background visibility, is drawn over
    // that clear in the same pass (premultiplied, as rendered content).
    // "Hide instead of fading" keeps the clear opaque and fades everything to black with the
    // opacity instead (the windows are hidden at 0, see syncNodeWindowFeatures()).
    // The black fade (fade to here) fades everything to black in the same way, and makes the
    // clear opaque as it goes, so it is black also in windows that are see-through.
    const auto syncTestMode = static_cast<SyncTestPattern::Mode>(SyncHelper::instance().variables.syncTestMode.load());
    const bool hideInsteadOfFade = SyncHelper::instance().variables.windowHideInsteadOfFade;
    const float blackFade = std::clamp(SyncHelper::instance().variables.blackFade, 0.f, 1.f);
    const float fadeToBlack = (hideInsteadOfFade ?
        std::clamp(SyncHelper::instance().variables.windowOpacity, 0.f, 1.f) : 1.f) * blackFade;
    glEnable(GL_SCISSOR_TEST);
    float clearAlpha = nodeWindowContentBased && !hideInsteadOfFade ?
        SyncHelper::instance().variables.windowOpacity : 1.f;
    clearAlpha += (1.f - clearAlpha) * (1.f - blackFade);
    if (nodeBackgroundColorShown) {
        const int rgb = SyncHelper::instance().variables.bgColor;
        const float a = std::clamp(SyncHelper::instance().variables.alphaBg, 0.f, 1.f) * fadeToBlack;
        clearAlpha = a + clearAlpha * (1.f - a);
        glClearColor(float((rgb >> 16) & 0xFF) / 255.f * a,
                     float((rgb >> 8) & 0xFF) / 255.f * a,
                     float(rgb & 0xFF) / 255.f * a,
                     clearAlpha);
    }
    else {
        glClearColor(0.f, 0.f, 0.f, clearAlpha);
    }
    // The sync test pattern alone is shown on opaque black, without the content.
    if (syncTestMode == SyncTestPattern::PatternOnly)
        glClearColor(0.f, 0.f, 0.f, 1.f);
    glClear(GL_COLOR_BUFFER_BIT);
    glDisable(GL_SCISSOR_TEST);

    // Render layers
    if (syncTestMode != SyncTestPattern::PatternOnly) {
        layerRender->setGlobalAlpha(fadeToBlack);
        layerRender->renderLayers(data,
                                  SyncHelper::instance().variables.viewMode,
                                  float(SyncHelper::instance().variables.angle));
    }

    // Sync test pattern, on top of everything, not faded.
    if (syncTestMode != SyncTestPattern::Off)
        drawSyncTestPattern(data, syncTestMode);

    glDisable(GL_BLEND);
}

// While the sync test pattern is on, counts this node's late frames: frames that took more
// than 1.5 display refresh periods, i.e. at least one refresh was missed. The count is shown
// in the pattern and logged when the pattern is turned off.
static void countSyncTestLateFrames() {
    using Clock = std::chrono::steady_clock;
    static Clock::time_point lastFrame;
    static bool wasOn = false;
    static uint32_t frames = 0;
    const Clock::time_point now = Clock::now();
    const bool on = SyncHelper::instance().variables.syncTestMode.load() != SyncTestPattern::Off;

    if (on && !wasOn) {
        syncTestLateFrames = 0;
        frames = 0;
        Log::Info(std::format("Sync test pattern on (display refresh {:.2f} Hz)", nodeDisplayRefreshRate));
    } else if (on) {
        frames++;
        const std::chrono::duration<double> elapsed = now - lastFrame;
        if (elapsed.count() > 1.5 / nodeDisplayRefreshRate) {
            syncTestLateFrames++;
            if (syncTestLateFrames <= 50) {
                Log::Info(std::format("Sync test pattern: late frame at frame {} ({:.1f} ms){}",
                                      SyncHelper::instance().variables.syncTestFrame.load(),
                                      elapsed.count() * 1000.0,
                                      syncTestLateFrames == 50 ? ", further late frames are only counted" : ""));
            }
        }
    } else if (wasOn) {
        Log::Info(std::format("Sync test pattern off: {} late frames in {} frames", syncTestLateFrames, frames));
    }
    wasOn = on;
    lastFrame = now;
}

static void postDraw() {
    if (shuttingDown || Engine::instance().isMaster() || !layerRender)
        return;

    throttleWhileHidden();
    countSyncTestLateFrames();

    // Report swap to all enabled layers for MPV frame sync
    for (auto &layer : layerRender->getLayers()) {
        if (layer && layer->isEnabled()) {
            layer->reportSwap();
        }
    }

    // Node telemetry: self-throttled (1 Hz default) JSON push to the master over the
    // DataTransfer channel. No-op unless the master has enabled telemetry. postDraw runs on
    // the render thread, so only touch the manager once it is known to be constructed on the
    // main thread; this call must never trigger its construction here.
    if (NodeTelemetryManager::isReady()) {
        // The node's output windows, for the display and sync check (created once at startup).
        static const std::vector<void*> nativeWindows = []() {
            std::vector<void*> handles;
#ifdef WIN32
            for (const std::unique_ptr<Window>& win : Engine::instance().thisNode().windows()) {
                if (GLFWwindow* window = win->windowHandle())
                    handles.push_back(glfwGetWin32Window(window));
            }
#endif
            return handles;
        }();
        NodeTelemetryManager::instance().collectAndSend(layerRender->getLayers(), nativeWindows);
    }

    // Node loader verification: always-on, event-driven load-failure reports to the master.
    // Walks primary + secondary layers explicitly - a failed layer never reaches the render
    // container (ready() is false), and mainVideoLayer lives outside it entirely.
    if (NodeLoaderVerifier::isReady()) {
        std::vector<std::shared_ptr<BaseLayer>> verifierLayers;
        verifierLayers.reserve(primaryLayers.size() + secondaryLayers.size());
        for (auto &layer : primaryLayers)
            verifierLayers.push_back(layer);
        for (auto &layer : secondaryLayers)
            verifierLayers.push_back(layer);
        NodeLoaderVerifier::instance().collectAndSend(verifierLayers);
    }

    // Main video load progress for the master, which holds playback until every node has the
    // file it loaded last. Sent only when the progress changes.
    if (NodeLoaderVerifier::isReady() && mainVideoLoadId > 0 && mainVideoLayer) {
        NodeLoaderVerifier::instance().reportMainVideo(mainVideoLoadId, mainVideoLayer->loadProgress());
    }

    // Fade to here: the master holds playback until every node shows the time it seeked to.
    // Checked against the target, not the order of arrival, so a seek and its id may come in
    // different sync frames. Reported once per seek.
    if (NodeLoaderVerifier::isReady() && mainVideoLayer) {
        const int seekId = SyncHelper::instance().variables.seekId;
        if (seekId != mainSeekCheckedId) {
            mainSeekCheckedId = seekId;
            mainSeekCheckStart = std::chrono::steady_clock::now();
        }
        if (seekId > 0 && seekId != mainSeekReportedId
            && std::chrono::steady_clock::now() - mainSeekCheckStart < std::chrono::seconds(30)
            && mainVideoLayer->seekSettledAt(SyncHelper::instance().variables.seekTarget)
            && NodeLoaderVerifier::instance().reportSeek(seekId)) {
            mainSeekReportedId = seekId;
        }
    }

    if (NodeCaptureInventory::isReady()) {
        NodeCaptureInventory::instance().sendPending();
        // A capture layer that is not ready is not in the render container either.
        std::vector<std::shared_ptr<BaseLayer>> captureLayers;
        captureLayers.reserve(primaryLayers.size() + secondaryLayers.size());
        for (auto &layer : primaryLayers)
            captureLayers.push_back(layer);
        for (auto &layer : secondaryLayers)
            captureLayers.push_back(layer);
        NodeCaptureInventory::instance().sendLayerStatus(captureLayers);
    }
}

static void cleanup() {
    shuttingDown = true;

    if (Engine::instance().isMaster()) {
        SyncHelper::instance().variables.terminateNodes = true;
    }

    if (!Engine::instance().isMaster()) {
        if (layerRender)
            layerRender->clearLayers();

        secondaryLayersToKeep.clear();
        secondaryLayers.clear();
        primaryLayers.clear();

        backgroundImageLayer.reset();
        syncTestLayer.reset();
        foregroundImageLayer.reset();
        overlayImageLayer.reset();
        secondVideoLayer.reset();
        mainVideoLayer.reset();
        mainSubtitleLayer.reset();
        layerRender.reset();

#ifdef NDI_SUPPORT
        masterNdiLayer.reset();
#endif

        ImageLayer::processPendingGLCleanup();
#ifdef DIRECTSHOW_LAYER
        DirectShowLayer::processPendingGLCleanup();
#endif
#ifdef CAPTURE_LAYER
        CaptureLayer::processPendingGLCleanup();
#endif

        // Layers are released; SGCT drops the connections right after this callback. Report
        // to the master that this node has closed (also when it was not asked to), so the
        // master can follow the cluster shutdown and close after its nodes.
        if (NodeShutdownCoordinator::isReady())
            NodeShutdownCoordinator::instance().reportClosed();
    }

#ifdef NDI_SUPPORT
    NdiFinder::destroy();
    NDIlib_destroy();
#endif

    // Close all open log files (the --logfile file, plus the general logging file if it was
    // still enabled when the engine shuts down).
    LogFileWriter::closeAll();
}

// Node telemetry transport: SGCT's app-owned DataTransfer channel (a second TCP connection
// per node, orthogonal to the frame-locked sync path). These plain function pointers are
// moved into NetworkManager by Engine::create and invoked on SGCT's network receive threads;
// the manager is thread-safe and dispatches master vs node roles internally.
//
// The callbacks can fire while Engine::create() is still running - long before any
// QCoreApplication/QApplication exists in this process. NodeTelemetryManager is a QObject
// singleton that must be constructed on the main thread only after QApplication exists (it
// happens in Application's constructor); if a network thread won the construction race, Qt
// would treat that thread as the "main" thread and constructing the real QApplication later
// crashes with an access violation at launch. Until NodeTelemetryManager::isReady() is true
// the events are dropped, which is harmless: the master re-broadcasts its enable command
// every sweep tick (so nodes pick up late) and node rows/online state are rebuilt from
// subsequent telemetry packets and status changes.
static void dataTransferDecode(void* data, int length, int packageId, int clientIndex) {
    if (NodeTelemetryManager::isReady())
        NodeTelemetryManager::instance().handleNodeData(data, length, packageId, clientIndex);
    // Both consumers share the DataTransfer channel and discriminate by packet content:
    // telemetry packets carry no "kind", load-failure packets carry "kind":"loadfail".
    if (NodeLoaderVerifier::isReady())
        NodeLoaderVerifier::instance().handleNodeData(data, length, packageId, clientIndex);
    // Capture input inventory: "kind":"captureinv" / "captureinv-req".
    if (NodeCaptureInventory::isReady())
        NodeCaptureInventory::instance().handleData(data, length, clientIndex);
    // Cluster shutdown: "kind":"quit" (master -> nodes) / "nodestate" (nodes -> master).
    if (NodeShutdownCoordinator::isReady())
        NodeShutdownCoordinator::instance().handleData(data, length, clientIndex);
}

static void dataTransferStatus(bool connected, int clientIndex) {
    if (NodeTelemetryManager::isReady())
        NodeTelemetryManager::instance().handleNodeStatus(connected, clientIndex);
    if (NodeLoaderVerifier::isReady())
        NodeLoaderVerifier::instance().handleNodeStatus(connected, clientIndex);
    if (NodeCaptureInventory::isReady())
        NodeCaptureInventory::instance().handleStatus(connected, clientIndex);
    if (NodeShutdownCoordinator::isReady())
        NodeShutdownCoordinator::instance().handleStatus(connected, clientIndex);
}

int main(int argc, char *argv[]) {
    // Use the same explicit settings file as UserInterfaceSettings, without creating
    // its QObject singleton before QApplication/QCoreApplication exists.
    {
        KConfig settings(QStringLiteral("C-Play/cplay.conf"));
        const KConfigGroup group(&settings, QStringLiteral("UserInterface"));
        nodeWindowContentBased = group.readEntry("WindowOpacityContentBased", false);
        savedWindowContentBased = nodeWindowContentBased;
    }
    std::vector<std::string> arg;
#ifdef Q_OS_WIN
    int wideArgc = 0;
    const std::unique_ptr<LPWSTR, decltype(&LocalFree)> wideArgv(
        CommandLineToArgvW(GetCommandLineW(), &wideArgc), &LocalFree);
    if (!wideArgv) {
        Log::Error("Could not read the Windows command line");
        return EXIT_FAILURE;
    }
    arg.reserve(wideArgc - 1);
    for (int i = 1; i < wideArgc; ++i) {
        const QString option = QString::fromWCharArray(wideArgv.get()[i]);
        arg.push_back(option.toStdString());
        // These SGCT options still pass narrow strings to native filesystem APIs.
        if (i + 1 < wideArgc &&
            (option == QStringLiteral("--config") || option == QStringLiteral("-c") ||
             option == QStringLiteral("--screenshot-path") || option == QStringLiteral("--screenshot-prefix"))) {
            arg.push_back(QString::fromWCharArray(wideArgv.get()[++i]).toLocal8Bit().toStdString());
        }
    }
#else
    arg.assign(argv + 1, argv + argc);
#endif
    Configuration config = parseArguments(arg);
    clusterConfig = loadCluster(config.configFilename);
    if (!clusterConfig.success) {
        return -1;
    }

    // Node telemetry (master node-health table) rides SGCT's app-owned DataTransfer channel,
    // which requires a "datatransferport" per node in the cluster config. Inject a default
    // (sync port + 1000) for nodes that do not set one, so telemetry works without editing
    // cluster JSONs. Both the master and the nodes run this same code on the same JSON, so
    // both sides agree on the port. An explicit port in the config always wins.
    for (auto& node : clusterConfig.nodes) {
        if (!node.dataTransferPort.has_value() && node.port > 0) {
            node.dataTransferPort = static_cast<uint16_t>(node.port + 1000);
            Log::Info(std::format("Node telemetry: defaulting DataTransfer port {} for node {}",
                                  *node.dataTransferPort, node.address));
        }
    }

    // Analyse the cluster configuration (nodes, windows, fullscreen state, ...) once and
    // expose it as a QML model singleton so the UI and C++ code can query the setup at
    // runtime - e.g. whether the node window transparency/fading feature is usable at all
    // (it requires windowed, i.e. non-fullscreen, node windows).
    ConfigModel::instance().initializeCluster(clusterConfig, config);

    // Look for C-Play command line specific things
    std::string mpvConfFolderArg;
    std::string mpvApiArg;
    size_t i = 0;
    while (i < arg.size()) {
        if (arg[i] == "--mpvconf") {
            if (i + 1 >= arg.size()) { i++; continue; }
            std::string mpvConfFolder = arg[i + 1]; // for instance, either "decoding_cpu" or "decoding_gpu_nvdec"
            mpvConfFolderArg = mpvConfFolder;
            SyncHelper::instance().setMpvConfFolder(mpvConfFolder);
            arg.erase(arg.begin() + i, arg.begin() + i + 2);
        } else if (arg[i] == "--mpvapi") {
            if (i + 1 >= arg.size()) { i++; continue; }
            // Store mpvapi for later use - will be passed to MpvObject via Application
            // For now, set it as an environment-like variable in configuration
            std::string apiType = arg[i + 1];
            mpvApiArg = apiType;
            if (apiType == "opengl" || apiType == "opengl-next") {
                SyncHelper::instance().configuration.mpvApiOverride = apiType;
            } else {
                Log::Warning(std::format("--mpvapi: Invalid API type '{}'. Valid values: 'opengl', 'opengl-next'", apiType));
            }
            arg.erase(arg.begin() + i, arg.begin() + i + 2);
        } else if (arg[i] == "--allowDirectRendering") {
            allowDirectRendering = true;
            arg.erase(arg.begin() + i);
        } else if (arg[i] == "--loglevel") {
            if (i + 1 >= arg.size()) { i++; continue; }
            // Valid log levels: error warn info debug
            std::string level = arg[i + 1];
            if (level == "error") {
                Log::instance().setNotifyLevel(Log::Level::Error);
                logLevel = level;
            } else if (level == "warn") {
                Log::instance().setNotifyLevel(Log::Level::Warning);
                logLevel = level;
            } else if (level == "info") {
                Log::instance().setNotifyLevel(Log::Level::Info);
                logLevel = level;
            } else if (level == "debug") {
                Log::instance().setNotifyLevel(Log::Level::Debug);
                logLevel = level;
            }
            SyncHelper::instance().configuration.logLevel = level;
            arg.erase(arg.begin() + i, arg.begin() + i + 2);
        } else if (arg[i] == "--logfile") {
            if (i + 1 >= arg.size()) { i++; continue; }
            std::string logFileName = arg[i + 1]; // for instance, either "log_master.txt" or "log_client.txt"
            logFilePath = "./data/log/" + logFileName;
            const int logFileId = LogFileWriter::open(logFilePath, /*truncate=*/true);
            if (logFileId < 0) {
                Log::Error("Could not open log file '" + logFilePath + "'");
                logFilePath.clear();
            } else if (logLevel.empty()) { // Set log level to info if we specfied a log file
                Log::instance().setNotifyLevel(Log::Level::Info);
                logLevel = "info";
                SyncHelper::instance().configuration.logLevel = logLevel;
            }
            SyncHelper::instance().configuration.logFile = logFilePath;
            arg.erase(arg.begin() + i, arg.begin() + i + 2);
        } else if (arg[i] == "--loadfile") {
            if (i + 1 >= arg.size()) { i++; continue; }
            startupFile = arg[i + 1];
            arg.erase(arg.begin() + i, arg.begin() + i + 2);
        } else {
            i++;
        }
    }

    // Publish the C-Play specific command line options to the runtime config knowledge
    // model (they are consumed here, after loadCluster, so they cannot be captured with
    // the SGCT options in initializeCluster above).
    ConfigModel::instance().setCPlayCommandLineOptions(
        QString::fromStdString(mpvConfFolderArg),
        QString::fromStdString(mpvApiArg),
        QString::fromStdString(logLevel),
        QString::fromStdString(logFilePath),
        QString::fromStdString(startupFile),
        allowDirectRendering);

    Engine::Callbacks callbacks;
    callbacks.initOpenGL = initOGL;
    callbacks.preSync = preSync;
    callbacks.encode = encode;
    callbacks.decode = decode;
    callbacks.postSyncPreDraw = postSyncPreDraw;
    callbacks.draw = draw;
    callbacks.postDraw = postDraw;
    callbacks.cleanup = cleanup;
    callbacks.dataTransferDecode = dataTransferDecode;
    callbacks.dataTransferStatus = dataTransferStatus;
    // Choose exactly one transparency mechanism when SGCT creates the windows.
    // The hint is global and cannot be changed on existing windows. Fullscreen nodes
    // cannot use framebuffer transparency; mode changes require a node restart.
    callbacks.preWindow = [] {
        glfwWindowHint(GLFW_TRANSPARENT_FRAMEBUFFER, GLFW_FALSE);

        // The master never shows its SGCT window(s): it only needs their OpenGL context.
        // Mark them hidden before SGCT opens them, so they are created with GLFW_VISIBLE
        // off and never appear on screen (hiding them after Engine::create left a window
        // flashing up at startup, and sometimes staying visible). NetworkManager already
        // knows whether this process is the master when preWindow runs.
        if (NetworkManager::instance().isComputerServer()) {
            for (const std::unique_ptr<Window>& win : ClusterManager::instance().thisNode().windows()) {
                win->setRenderWhileHidden(true);
                win->setVisible(false); // no GLFW handle yet: only sets the creation state
            }
            return;
        }
        // ClusterManager was created before preWindow runs and holds the id of this process's
        // node in the cluster config (the runtime Window class does not expose its fullscreen
        // state, so it must be read from the config - ConfigModel caches that analysis).
        const int nodeId = ClusterManager::instance().thisNodeId();
        if (nodeId < 0 || static_cast<size_t>(nodeId) >= clusterConfig.nodes.size()) {
            return;
        }

#ifdef WIN32
        // Node windows do not take the keyboard focus when they are created: drivers stop
        // compositing a focused window that covers its monitor (see keepNodeWindowsComposed).
        // GLFW focuses fullscreen windows regardless of these hints. Nodes using swap groups
        // keep the default focus behaviour.
        if (!clusterConfig.nodes[static_cast<size_t>(nodeId)].swapLock.value_or(false)) {
            glfwWindowHint(GLFW_FOCUSED, GLFW_FALSE);
            glfwWindowHint(GLFW_FOCUS_ON_SHOW, GLFW_FALSE);
        }
#endif // WIN32

        if (nodeWindowContentBased &&
            !ConfigModel::instance().nodeHasFullScreenWindow(nodeId)) {
            glfwWindowHint(GLFW_TRANSPARENT_FRAMEBUFFER, GLFW_TRUE);
        }
    };
#if defined(__linux__) && defined(GLFW_PLATFORM_X11)
    // GLFW 3.4 prefers Wayland when it is available, where windows cannot be placed at a
    // position, which the node windows rely on (and SGCT treats the GLFW error as fatal).
    // Use X11 (XWayland on Wayland desktops, including WSLg) unless explicitly asked not to.
    if (!qEnvironmentVariableIsSet("CPLAY_GLFW_ALLOW_WAYLAND")) {
        glfwInitHint(GLFW_PLATFORM, GLFW_PLATFORM_X11);
        // The master UI (Qt) shares OpenGL resources with SGCT's GLX context, so Qt must use
        // X11 too: on native Wayland Qt uses EGL and fails to create its context. tools/linux/env.sh
        // sets this as well, but C-Play is also started directly (e.g. from the install folder).
        if (!qEnvironmentVariableIsSet("QT_QPA_PLATFORM"))
            qputenv("QT_QPA_PLATFORM", "xcb");
    }
#endif
    try {
        Engine::create(clusterConfig, callbacks, config);
    } catch (const std::runtime_error &e) {
        Log::Error(e.what());
        Engine::destroy();
        return EXIT_FAILURE;
    }

#ifndef WIN32
    // Give the node windows the C-Play icon. On Windows GLFW already uses the GLFW_ICON
    // resource (data/images/icon.rc) as the window class icon. Not supported on Wayland/macOS,
    // where GLFW ignores the call.
    if (!Engine::instance().isMaster()) {
        const QImage source(QStringLiteral(":/C_play_transparent.png"));
        if (!source.isNull()) {
            std::vector<QImage> images;
            std::vector<GLFWimage> icons;
            for (int size : {16, 32, 48, 64, 128}) {
                images.push_back(source.scaled(size, size, Qt::KeepAspectRatio, Qt::SmoothTransformation)
                                     .convertToFormat(QImage::Format_RGBA8888));
            }
            for (QImage& image : images) {
                icons.push_back({image.width(), image.height(), image.bits()});
            }
            for (const std::unique_ptr<Window>& win : ClusterManager::instance().thisNode().windows()) {
                if (GLFWwindow* handle = win->windowHandle()) {
                    glfwSetWindowIcon(handle, static_cast<int>(icons.size()), icons.data());
                }
            }
        }
    }
#endif // !WIN32

    // Now that ClusterManager/NetworkManager exist, record which node this process is and
    // whether it is the master, so ConfigModel can exclude the master's own (hidden, never
    // faded) windows from the node window statistics.
    ConfigModel::instance().setRuntimeRole(ClusterManager::instance().thisNodeId(),
                                           Engine::instance().isMaster());

    // Note: NodeTelemetryManager is deliberately NOT created here. It is a QObject and must
    // come into existence only after QApplication does - Application's constructor creates it
    // on the main thread (see application.cpp). Creating it before that would let SGCT's
    // network threads race the construction and crash the launch (see dataTransferDecode).

#ifdef MDK_SUPPORT
    //Unique for C-Play
    mdk::SetGlobalOption("MDK_KEY", "12BAA3C8BD1AEF74F0FAD1DFDE693AA49BCEB95A7E518F74D43C6A5A4D225882D44A101B825B82DA6F43EFCCD6D0B12148AC64B0DF4CCF37AF7720E1D743520FED455C3742E5108B0F052E202196C55B9BCEBF195301E315AD5789DF2AC4E297D3E645BAA12123255B87840EAC02FE103A3CFADFDCFFCE24BAE3B935C543520F");
#endif

    if (Engine::instance().isMaster()) {
        if (!ClusterManager::instance().ignoreSync() || ClusterManager::instance().numberOfNodes() > 1) {
            if (!NetworkManager::instance().areAllNodesConnected()) {
                Engine::destroy();
                return EXIT_FAILURE;
            }
        }

        Log::Info("Start Master");

        // Without --mpvconf, use the saved startup mpv configuration (Playback settings) and
        // send it to the nodes. Read with KConfig, as PlaybackSettings needs QApplication.
        if (mpvConfFolderArg.empty()) {
            KConfig settings(QStringLiteral("C-Play/cplay.conf"));
            const KConfigGroup group(&settings, QStringLiteral("Playback"));
            const std::string savedFolder =
                group.readEntry("MpvConfigFolder", QStringLiteral("default")).toStdString();
            if (mpvConfFolderExists(savedFolder)) {
                SyncHelper::instance().setMpvConfFolder(savedFolder);
            } else {
                Log::Warning(std::format("Saved mpv configuration '{}' not found in ./data/mpv-conf - using '{}'",
                                         savedFolder, SyncHelper::instance().configuration.mpvConfFolder));
            }
            mpvConfFolderNeedSync = true;
        }
#ifdef OMT_SUPPORT
        OmtFinder::checkVideoDecoderAvailable();
#endif

        // The master's window(s) were created hidden (see callbacks.preWindow).

        // Consider arguments not processed by C-Play or SGCT to be QApplication related
        std::vector<char*> qapp_argv;
        qapp_argv.reserve(arg.size() + 2);
        qapp_argv.push_back(argv[0]);
        for (std::string &option : arg) {
#ifdef Q_OS_WIN
            option = QString::fromStdString(option).toLocal8Bit().toStdString();
#endif
            qapp_argv.push_back(option.data());
        }

        // Launch master application (which calls Engine::render from thread)
        int qapp_argv_size = static_cast<int>(qapp_argv.size());
        qapp_argv.push_back(nullptr);
        Application::create(qapp_argv_size, qapp_argv.data(), QStringLiteral("C-Play"));
        Application::instance().setStartupFile(startupFile);
        const int appReturnCode = Application::instance().run();
#ifdef SPOUT_SUPPORT
        SpoutFinder::destroy();
#endif
#ifdef OMT_SUPPORT
        OmtFinder::destroy();
#endif
#if defined(NDI_SUPPORT) && defined(_WIN32)
        // All application/NDI cleanup is done at this point. The NDI runtime
        // (Processing.NDI.Lib) can deadlock in its DLL_PROCESS_DETACH handler
        // during the normal CRT exit path, leaving the master process hanging.
        // Flush output and terminate without running DLL detach handlers.
        std::fflush(nullptr);
        TerminateProcess(GetCurrentProcess(), static_cast<UINT>(appReturnCode));
#endif
        return appReturnCode;
    } else {
        Log::Info("Start Client");
#ifdef OMT_SUPPORT
        OmtFinder::checkVideoDecoderAvailable();
#endif

        char *nodeAppArgv[] = { argv[0], nullptr };
        int nodeAppArgc = 1;
#ifdef WEB_LAYER
        // Web layers with Node stream off render their page on the node with Qt WebEngine,
        // which needs a GUI application, set up like the master's (see createApplication()).
        QCoreApplication::setAttribute(Qt::AA_ShareOpenGLContexts);
        {
            QSurfaceFormat format;
            format.setVersion(4, 6);
            format.setProfile(QSurfaceFormat::CoreProfile);
            format.setDepthBufferSize(24);
            format.setStencilBufferSize(8);
            QSurfaceFormat::setDefaultFormat(format);
        }
        QQuickWindow::setGraphicsApi(QSGRendererInterface::OpenGL);
        QtWebEngineQuick::initialize();
        QGuiApplication nodeApp(nodeAppArgc, nodeAppArgv);
#else
        QCoreApplication nodeApp(nodeAppArgc, nodeAppArgv);
#endif
        // On Unix, Qt sets the locale from the environment in the application constructor, but
        // libmpv requires LC_NUMERIC to be "C" (mpv_create fails otherwise, e.g. with en_US or
        // sv_SE), so every mpv layer created on the node after this point would fail to load.
        // Same as the master (see Application's constructor).
        std::locale::global(std::locale("C"));

        // Speaker setup for the spatial audio mapping of PortAudio layers (audio on nodes).
        cplay::audio::loadSpeakerSetupFromSettings();

        // Node telemetry: construct the QObject singleton here - on the main thread and only now
        // that QCoreApplication exists (the node process never creates an Application). Without
        // this, isReady() stays false forever on nodes: postDraw() would skip collectAndSend()
        // and the dataTransfer callbacks would drop the master's enable command, so no node
        // metrics could ever reach the master. Packets arriving before this point are dropped
        // harmlessly - the master re-broadcasts its enable state every sweep tick (1 s), so a
        // late-constructed manager picks up the current state within one interval.
        NodeTelemetryManager::instance();

        // Same main-thread-only construction rule for the loader verifier (always-on, so it has
        // no enable command to lose - packets arriving before this point are dropped and the
        // node re-reports its failures on the next failure change or DataTransfer reconnect).
        NodeLoaderVerifier::instance();
        // Same rule; starts the node's capture input scan worker.
        NodeCaptureInventory::instance();
        // Same rule; a quit command arriving before this is covered by the sync frame's
        // terminateNodes flag.
        NodeShutdownCoordinator::instance();

        Engine::instance().exec();
        NodeCaptureInventory::instance().shutdown();
        Engine::destroy();

        QCoreApplication::processEvents();
#ifdef NDI_SUPPORT
        NdiFinder::destroy();
#endif
#ifdef SPOUT_SUPPORT
        SpoutFinder::destroy();
#endif
#ifdef OMT_SUPPORT
        OmtFinder::destroy();
#endif
#if defined(NDI_SUPPORT) && defined(_WIN32)
        // Same as on the master: avoid the NDI runtime deadlocking in its
        // DLL_PROCESS_DETACH handler during the normal CRT exit path.
        std::fflush(nullptr);
        TerminateProcess(GetCurrentProcess(), static_cast<UINT>(EXIT_SUCCESS));
#endif
        return EXIT_SUCCESS;
    }
}
