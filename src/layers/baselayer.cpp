/*
 * SPDX-FileCopyrightText:
 * 2024-2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "streamsettings.h"
#include "gridsettings.h"
#include "baselayer.h"
#include <capture/nodecaptureinventory.h>
#include <utils/stereotag.h>
#include <utils/showrehearsal.h>
#include <chrono>
#include <utils/texturesubdivision.h>
#include <layers/imagelayer.h>
#ifdef VIDEO_LAYER
#include <layers/videolayer.h>
#endif
#ifdef AUDIO_LAYER
#include <layers/audiolayer.h>
#endif
#include <sgct/opengl.h>
#include <glm/gtc/matrix_transform.hpp>
#include <sgct/shareddata.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <format>
#include <map>
#ifdef AUDIO_LAYER
#include "audiosettings.h"
#endif
#ifdef NETWORK_SYNC_SETTINGS
#include "presentationsettings.h"
#endif
#if defined(MDK_SUPPORT) && defined(VIDEO_LAYER)
#include <layers/adaptivevideolayer.h>
#endif
#if defined(VULKAN_ENGINE_SUPPORT) && defined(VIDEO_LAYER)
#include <layers/vulkanvideolayer.h>
#endif
#if defined(NDI_LAYER)
#include <ndi/ndilayer.h>
#endif
#if defined(PDF_LAYER)
#include <layers/pdflayer.h>
#endif
#ifdef STREAM_LAYER
#include <layers/streamlayer.h>
#endif
#ifdef YOUTUBE_LAYER
#include <layers/youtubelayer.h>
#endif
#ifdef MULTI_VIDEO_LAYER
#include <layers/multivideolayer.h>
#endif
#if defined(SPOUT_LAYER)
#include <layers/spoutlayer.h>
#endif
#if defined(DIRECTSHOW_LAYER)
#include <layers/directshowlayer.h>
#endif
#if defined(CAPTURE_LAYER)
#include <capture/capturelayer.h>
#endif
#if defined(OMT_LAYER)
#include <omt/omtlayer.h>
#endif
#ifdef TEXT_LAYER
#include <layers/textlayer.h>
#include <QColor>
#include "application.h"
#include "subtitlesettings.h"
#endif
#ifdef SHADER_LAYER
#include <layers/shaderlayer.h>
#include <utils/effecttexture.h>
#endif
#ifdef CONTROL_LAYER
#include <layers/controllayer.h>
#endif
#ifdef REST_LAYER
#include <layers/restlayer.h>
#endif
#include <layers/tcplayer.h>
#ifdef WEB_LAYER
#include <layers/weblayer.h>
#endif
#ifdef WEBRTC_LAYER
#include <webrtc/webrtclayer.h>
#endif
// ndisender.h is always compiled, it degrades to a no-op implementation when
// the build has no NDI support. The complete type is needed here regardless,
// since BaseLayer holds a std::unique_ptr<NdiSender>.
#include <ndi/ndisender.h>
#ifdef NODE_STREAM_SUPPORT
#include <nodestream/nodestreamlayer.h>
#include <nodestream/nodestreamsender.h>
#include <nodestream/nodestreamsocket.h>
#include <sgct/clustermanager.h>
#endif
#include <nodeaudio/nodeaudioplayer.h>
#include <nodeaudio/layeraudiorelay.h>
#include <nodeaudio/nodeaudiosender.h>
#include <sgct/clustermanager.h>
#include <format>

std::atomic_uint32_t BaseLayer::m_id_gen = 1;

namespace {
std::mutex s_placeholderMutex;
bool s_placeholderBackground = true;
std::string s_placeholderBackgroundHex = "#000000";

// Texture fences of destroyed layers, deleted by the next publishTextureFence()
std::mutex s_orphanedFenceMutex;
std::vector<GLsync> s_orphanedFences;
std::atomic_bool s_hasOrphanedFences{false};
}

void BaseLayer::setPlaceholderBackground(bool enabled, const std::string& hex) {
    std::lock_guard<std::mutex> lock(s_placeholderMutex);
    s_placeholderBackground = enabled;
    s_placeholderBackgroundHex = hex;
}

bool BaseLayer::masterPlaceholderBackground(std::string& hex) const {
    std::lock_guard<std::mutex> lock(s_placeholderMutex);
    hex = s_placeholderBackgroundHex;
    return s_placeholderBackground;
}

int BaseLayer::guessGridModeFromSize(int width, int height, int currentGridMode, int stereoMode) {
    StereoTag::toEyeSize(stereoMode, width, height);
    if (width <= 0 || height <= 0)
        return currentGridMode;
    if (width == height)
        return Dome;
    if (width == 2 * height)
        return Sphere_EQR;
    return currentGridMode;
}

std::string BaseLayer::typeDescription(BaseLayer::LayerType e) {
    switch (e) {
    case BASE:
        return "Base";
#ifdef IMAGE_LAYER
    case IMAGE:
        return "Image";
#endif
#ifdef VIDEO_LAYER
    case VIDEO:
        return "Video";
#endif
#ifdef MULTI_VIDEO_LAYER
    case MULTIVIDEO:
        return "MultiVideo";
#endif
#ifdef AUDIO_LAYER
    case AUDIO:
        return "Audio";
#endif
#ifdef PDF_LAYER
    case PDF:
        return "PDF";
#endif
#ifdef NDI_LAYER
    case NDI:
        return "NDI";
#endif
#ifdef OMT_LAYER
    case OMT:
        return "OMT";
#endif
#ifdef DIRECTSHOW_LAYER
    case DIRECTSHOW:
        return "DirectShow";
#endif
#ifdef CAPTURE_LAYER
    case CAPTURE:
        return "Capture";
#endif
#ifdef SPOUT_LAYER
    case SPOUT:
        return "Spout";
#endif
#ifdef STREAM_LAYER
    case STREAM:
        return "Stream";
#endif
#ifdef YOUTUBE_LAYER
    case YOUTUBE:
        return "YouTube";
#endif
#ifdef WEBRTC_LAYER
    case WEBRTC:
        return "WebRTC";
#endif
#ifdef WEB_LAYER
    case WEB:
        return "Web";
#endif
#ifdef TEXT_LAYER
    case TEXT:
        return "Text";
#endif
#ifdef SHADER_LAYER
    case SHADER:
        return "Shader";
#endif
#ifdef CONTROL_LAYER
    case CONTROL:
        return "Control";
#endif
#ifdef REST_LAYER
    case REST:
        return "REST";
#endif
#ifdef NODE_STREAM_SUPPORT
    case NODESTREAM:
        return "NodeStream";
#endif
    case TCP:
        return "TCP";
    default:
        return "";
    }
}

#ifdef MDK_SUPPORT
#define FUNC_V2 gl_adress_func_v2 opa2
#else
#define FUNC_V2 gl_adress_func_v2
#endif

#ifdef VIDEO_LAYER
#define FUNC_V1 gl_adress_func_v1 opa1
#else
#define FUNC_V1 gl_adress_func_v1
#endif

BaseLayer *BaseLayer::createLayer(bool isMaster, int layerType, FUNC_V1, FUNC_V2, std::string strId, uint32_t numID) {
    BaseLayer *newLayer = nullptr;
    switch (layerType) {
#ifdef IMAGE_LAYER
    case static_cast<int>(BaseLayer::LayerType::IMAGE): {
        ImageLayer *newImg = new ImageLayer(strId);
        newLayer = newImg;
        break;
    }
#endif
#ifdef VIDEO_LAYER
    case static_cast<int>(BaseLayer::LayerType::VIDEO): {
#if defined(VULKAN_ENGINE_SUPPORT)
        // mpv for the consumer codecs, the Vulkan/libplacebo engine for the mezzanine codecs
        // (per file, see data/vulkan-engine-conf.json). Still an MpvLayer for the rest of C-Play.
        // The main video layer (main.cpp) always uses MPV directly.
        VulkanVideoLayer* newVideo = new VulkanVideoLayer(opa1);
        newLayer = newVideo;
#elif defined(MDK_SUPPORT)
        // AdaptiveVideoLayer is used for slide layers on both master and nodes.
        // The main video layer (main.cpp) always uses MPV directly.
        AdaptiveVideoLayer* newVideo = new AdaptiveVideoLayer(opa1, opa2);
        newLayer = newVideo;
#else
        VideoLayer* newVideo = new VideoLayer(opa1);
        newLayer = newVideo;
#endif
        if (newLayer) {
            newLayer->setEOFMode(2);
        }
        break;
    }
#endif
#ifdef MULTI_VIDEO_LAYER
    case static_cast<int>(BaseLayer::LayerType::MULTIVIDEO): {
        MultiVideoLayer* newMultiVideo = new MultiVideoLayer(opa1);
        newMultiVideo->setEOFMode(2);
        newLayer = newMultiVideo;
        break;
    }
#endif
#ifdef AUDIO_LAYER
    case static_cast<int>(BaseLayer::LayerType::AUDIO): {
        AudioLayer* newAudio = new AudioLayer(opa1);
        newAudio->setEOFMode(2);
        newLayer = newAudio;
        break;
    }
#endif
#ifdef PDF_LAYER
    case static_cast<int>(BaseLayer::LayerType::PDF): {
        PdfLayer* newPDF = new PdfLayer();
        newLayer = newPDF;
        break;
    }
#endif
#ifdef NDI_LAYER
    case static_cast<int>(BaseLayer::LayerType::NDI): {
        NdiLayer *newNDI = new NdiLayer();
        newLayer = newNDI;
        break;
    }
#endif
#ifdef OMT_LAYER
    case static_cast<int>(BaseLayer::LayerType::OMT): {
        OmtLayer* newOmt = new OmtLayer();
        newLayer = newOmt;
        break;
    }
#endif
#ifdef SPOUT_LAYER
    case static_cast<int>(BaseLayer::LayerType::SPOUT): {
        SpoutLayer* newSpout = new SpoutLayer();
        newLayer = newSpout;
        break;
    }
#endif
#ifdef STREAM_LAYER
    case static_cast<int>(BaseLayer::LayerType::STREAM): {
        StreamLayer* newStream = new StreamLayer(opa1);
        newLayer = newStream;
        break;
    }
#endif
#ifdef YOUTUBE_LAYER
    case static_cast<int>(BaseLayer::LayerType::YOUTUBE): {
        YoutubeLayer* newYoutube = new YoutubeLayer(opa1);
        newLayer = newYoutube;
        break;
    }
#endif
#ifdef TEXT_LAYER
    case static_cast<int>(BaseLayer::LayerType::TEXT): {
        TextLayer* newText = new TextLayer();
        newLayer = newText;
        break;
    }
#endif
#ifdef SHADER_LAYER
    case static_cast<int>(BaseLayer::LayerType::SHADER): {
        newLayer = new ShaderLayer();
        break;
    }
#endif
#ifdef CONTROL_LAYER
    case static_cast<int>(BaseLayer::LayerType::CONTROL): {
        ControlLayer* newControl = new ControlLayer();
        newLayer = newControl;
        break;
    }
#endif
#ifdef REST_LAYER
    case static_cast<int>(BaseLayer::LayerType::REST): {
        RestLayer* newRest = new RestLayer();
        newLayer = newRest;
        break;
    }
#endif
    case static_cast<int>(BaseLayer::LayerType::TCP): {
        newLayer = new TcpLayer();
        break;
    }
#ifdef WEB_LAYER
    case static_cast<int>(BaseLayer::LayerType::WEB): {
        newLayer = new WebLayer();
        break;
    }
#endif
#ifdef WEBRTC_LAYER
    case static_cast<int>(BaseLayer::LayerType::WEBRTC): {
        WebRTCLayer* newWebRtc = new WebRTCLayer();
        newLayer = newWebRtc;
        break;
    }
#endif
#ifdef DIRECTSHOW_LAYER
    case static_cast<int>(BaseLayer::LayerType::DIRECTSHOW): {
        DirectShowLayer* newDirectShow = new DirectShowLayer();
        newLayer = newDirectShow;
        break;
    }
#endif
#ifdef CAPTURE_LAYER
    case static_cast<int>(BaseLayer::LayerType::CAPTURE): {
        newLayer = new CaptureLayer();
        break;
    }
#endif
#ifdef NODE_STREAM_LAYER
    case static_cast<int>(BaseLayer::LayerType::NODESTREAM): {
        newLayer = new NodeStreamLayer();
        break;
    }
#endif
    default:
        break;
    }

    if (newLayer) {
        newLayer->setIsMaster(isMaster);
#ifdef AUDIO_LAYER
        if (AudioSettings::enableAudioOnMaster() || AudioSettings::enableAudioOnNodes()) {
            newLayer->enableAudio(true);
        }
#endif
        if (numID != 0)
            newLayer->setIdentifier(numID);
        else
            newLayer->updateIdentifierBasedOnCount();
    }

    return newLayer;
}

BaseLayer::BaseLayer() {
    m_type = BASE;
    m_hierachy = FRONT;
    m_title = "";
    m_filepath = "";
    m_volume = 100;
    m_volumeScaling = 1.f;
    m_isLocked = false;
    m_isEnabled = true;
    m_isMaster = false;
    m_existOnMasterOnly = false;
    m_shouldUpdate = false;
    m_shouldUpdateFrame = false;
    m_hasInitialized = false;
    m_keepVisibilityForNumSlides = 0;
    m_identifier = 0;
    m_pendingStart = false;
    m_ndiOutputEnabled = false;
    m_ndiSenderName = "";
    m_loadStatusPath = "";
    m_loadError = "";
    setNeedSync();
}

BaseLayer::~BaseLayer() {
    planeData.mesh.reset();
    if (m_textureFence) {
        // No guarantee of a current OpenGL context here
        std::lock_guard<std::mutex> lock(s_orphanedFenceMutex);
        s_orphanedFences.push_back(m_textureFence);
        s_hasOrphanedFences = true;
    }
#ifdef NDI_SUPPORT
    m_ndiSender.reset();
#endif
#ifdef NODE_STREAM_SUPPORT
    m_nodeStreamSender.reset();
#endif
    releaseAudioToMaster();
}

void BaseLayer::cleanup() {
    // Overwrite in derived class, but always call cleanupNdiOutput()
    cleanupNdiOutput();
    cleanupNodeStreamOutput();
}

void BaseLayer::initialize() {
    // Overwrite in derived class
}

void BaseLayer::initializeGL() {
    // Overwrite in derived class
}

void BaseLayer::initializeAndLoad(std::string) {
    // Overwrite in derived class
}

void BaseLayer::update(bool) {
    // Overwrite in derived class
}

void BaseLayer::updateFrame() {
    // Overwrite in derived class
}

bool BaseLayer::renderingIsOn() const {
    // Overwrite in derived class
    return false;
}

void BaseLayer::reportSwap() {
    // Default no-op. Override in derived classes (e.g., MpvLayer) to report swap to the underlying renderer.
}

void BaseLayer::start() {
    // Overwrite in derived class
}

void BaseLayer::stop() {
    // Overwrite in derived class
}

namespace {
int64_t showClockMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}
}

void BaseLayer::restoreShowState(float a, int64_t elapsedMs) {
    if (type() == REST || type() == TCP || type() == CONTROL) {
        // Never send an earlier slide's commands, including on the first
        // tick of its outro or when a reference keeps the layer visible.
        m_pendingStart = false;
        renderData.alpha = maximumAlpha();
        return;
    }
    if (a > 0.f && eofMode() >= 0 && isMaster()) {
        m_resumeStartMs = showClockMs() - std::max<int64_t>(0, elapsedMs);
        if (alpha() > 0.f)
            requestStart(); // already-visible master media has no rising edge
    }
    setAlpha(a);
}

void BaseLayer::startForVisibility() {
    const auto since = m_resumeStartMs.exchange(0);
    start();
    if (since != 0) {
        const auto time = cplay::rehearsal::mediaTime(showClockMs() - since, duration(),
            loopTimeEnabled() ? loopTimeA() : 0., loopTimeEnabled() ? loopTimeB() : 0., eofMode() != 0);
        setPosition(time.seconds);
        setPause(time.paused);
    }
}

void BaseLayer::requestStart() {
    // Start now when possible; otherwise remember the request so the render loop
    // can fulfil it once a slow load (e.g. a stream) finally completes. Without
    // this, a play signal fired before the load finished was simply dropped and
    // the layer stayed paused forever.
    if (isMaster() && !ready()) {
        m_pendingStart = true;
        return;
    }
    startForVisibility();
}

bool BaseLayer::fulfillPendingStart() {
    if (m_pendingStart && isMaster() && shouldUpdate() && alpha() > 0.f && ready() && m_pendingStart.exchange(false)) {
        startForVisibility();
        return true;
    }
    return false;
}

bool BaseLayer::pause() {
    return true;
    // Overwrite in derived class
}

void BaseLayer::setPause(bool) {
    // Overwrite in derived class
}

double BaseLayer::position() {
    return 0.0;
    // Overwrite in derived class
}

void BaseLayer::setPosition(double) {
    // Overwrite in derived class
}

double BaseLayer::duration() {
    return 0.0;
    // Overwrite in derived class
}

double BaseLayer::remaining() {
    return 0.0;
    // Overwrite in derived class
}

bool BaseLayer::hasAudio() const {
    return false;
}

namespace {
// Time constant for the exponential decay of the reported audio level. A value around
// 100 ms reads like a typical VU meter: fast enough to follow speech, slow enough that
// individual frames do not flicker.
constexpr int64_t kAudioLevelDecayMs = 100;
// If no new samples have been reported for this long the level is considered stale and
// falls back to zero (stream stopped, audio disabled, sender silent).
constexpr int64_t kAudioLevelStaleMs = 250;

int64_t steadyClockMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
} // namespace

float BaseLayer::audioLevel() const {
    if (!m_audioLevelsEnabled.load(std::memory_order_acquire)) {
        return 0.f; // meter disabled -> no level computation at all
    }

    const int64_t lastReport = m_audioPeakTimeMs.load(std::memory_order_relaxed);
    if (lastReport == 0) {
        return 0.f;
    }

    const int64_t ageMs = steadyClockMs() - lastReport;
    if (ageMs > kAudioLevelStaleMs) {
        return 0.f; // no new samples for a while -> treat as silence
    }

    float level = m_audioPeak.load(std::memory_order_relaxed);
    if (ageMs > 0) {
        // Decay since the last report so the meter falls smoothly between updates.
        level *= std::exp(-static_cast<float>(ageMs) / static_cast<float>(kAudioLevelDecayMs));
    }

    return std::min(1.f, std::max(0.f, level));
}

void BaseLayer::reportAudioLevel(float peak) {
    if (peak < 0.f) {
        peak = 0.f;
    } else if (peak > 1.f) {
        peak = 1.f;
    }

    const int64_t now = steadyClockMs();
    const int64_t lastReport = m_audioPeakTimeMs.load(std::memory_order_relaxed);

    float held = m_audioPeak.load(std::memory_order_relaxed);
    if (lastReport != 0) {
        const int64_t dtMs = now - lastReport;
        if (dtMs > 0 && dtMs <= kAudioLevelStaleMs) {
            // Decay the held peak for the time elapsed since the previous report so that
            // sustained signals hold their level while gaps between frames release it.
            held *= std::exp(-static_cast<float>(dtMs) / static_cast<float>(kAudioLevelDecayMs));
        } else if (dtMs > kAudioLevelStaleMs) {
            held = 0.f; // the stream was silent/stopped in between -> restart from zero
        }
    }

    if (peak > held) {
        held = peak;
    }

    m_audioPeak.store(held, std::memory_order_relaxed);
    m_audioPeakTimeMs.store(now, std::memory_order_release);
}

void BaseLayer::setAudioLevelsEnabled(bool enabled) {
    if (m_audioLevelsEnabled.load(std::memory_order_relaxed) == enabled) {
        return;
    }
    m_audioLevelsEnabled.store(enabled, std::memory_order_release);
    if (!enabled) {
        // Drop the held level so that re-enabling starts from silence.
        m_audioPeak.store(0.f, std::memory_order_relaxed);
        m_audioPeakTimeMs.store(0, std::memory_order_release);
    }
}

bool BaseLayer::audioLevelsEnabled() const {
    return m_audioLevelsEnabled.load(std::memory_order_acquire);
}

cplay::audio::SpatialSource BaseLayer::audioSpatialSource() const {
    cplay::audio::SpatialSource source;
    // Duplicate mode: the layer is shown by its duplicates, each with its own placement, and
    // the sound comes from every visible one (all of them while none is visible).
    bool fromDuplicates = false;
    if (textureDivisionMode() == TextureSubdivision::Duplicate) {
        const auto& duplicates = getSubLayers();
        for (bool visibleOnly : {true, false}) {
            for (const auto& duplicate : duplicates) {
                if (!duplicate || (visibleOnly && duplicate->alpha() <= 0.f))
                    continue;
                const cplay::audio::SpatialPlacement place = duplicate->audioPlacement();
                if (!fromDuplicates)
                    static_cast<cplay::audio::SpatialPlacement&>(source) = place;
                else
                    source.addPlacement(place);
                fromDuplicates = true;
            }
            if (fromDuplicates)
                break;
        }
    }
    if (!fromDuplicates)
        static_cast<cplay::audio::SpatialPlacement&>(source) = audioPlacement();
    // Without the up/down mix the output has the source's own channels: no spatial mapping either.
    source.useSpatial = m_spatialAudioEnabled.load() && audioMixingEnabled() ? 1 : 0;
    return source;
}

cplay::audio::SpatialPlacement BaseLayer::audioPlacement() const {
    // Same transforms as LayersRendererQtItem::renderLayer(), without the dome tilt (the
    // speaker positions are in the dome frame too).
    cplay::audio::SpatialPlacement source;
    const uint8_t grid = gridMode();
    if (grid == GridMode::Plane) {
        glm::mat4 model(1.f);
        if (circularPlaneActive()) {
            model = circularPlaneModel(true);
        } else {
            model = glm::rotate(model, glm::radians(float(renderPlaneAzimuth())), glm::vec3(0, -1, 0));
            model = glm::rotate(model, glm::radians(float(renderPlaneElevation())), glm::vec3(1, 0, 0));
            model = glm::rotate(model, glm::radians(float(renderPlaneRoll())), glm::vec3(0, 0, 1));
            model = glm::translate(model, glm::vec3(float(renderPlaneHorizontal()) / 100.f,
                                                    float(renderPlaneVertical()) / 100.f,
                                                    float(-renderPlaneDistance()) / 100.f));
            if (m_animActive)
                model = glm::scale(model, glm::vec3(m_animState.scale, m_animState.scale, 1.f));
        }
        const float widthCm = planeData.actualSize.x > 0.f ? planeData.actualSize.x : planeData.specifiedSize.x;
        const float heightCm = planeData.actualSize.y > 0.f ? planeData.actualSize.y : planeData.specifiedSize.y;
        source.kind = cplay::audio::SpatialPlacement::Plane;
        source.centre = glm::vec3(model * glm::vec4(0.f, 0.f, 0.f, 1.f));
        source.halfRight = glm::vec3(model * glm::vec4(widthCm / 200.f, 0.f, 0.f, 0.f));
        source.halfUp = glm::vec3(model * glm::vec4(0.f, heightCm / 200.f, 0.f, 0.f));
        source.forward = glm::vec3(model * glm::vec4(0.f, 0.f, -1.f, 0.f));

        // Position on the circular screen: the unwrapped 360 degree strip of the circular
        // surface mapping (circular planes are centred at their wrapped centre angle).
        const cplay::circular::Mapping mapping = circularMapping();
        if (mapping.valid()) {
            source.circularValid = 1;
            source.circularDegrees = static_cast<float>(mapping.cmToAngle(source.centre.x * 100.0));
            source.circularHeightCm = source.centre.y * 100.f;
            source.circleRadiusCm = static_cast<float>(mapping.widthCm / (2.0 * 3.14159265358979323846));
            const float scale = 100.f / source.circleRadiusCm;
            source.circularHalfRight = glm::vec2(float(mapping.direction()) * source.halfRight.x, source.halfRight.y) * scale;
            source.circularHalfUp = glm::vec2(float(mapping.direction()) * source.halfUp.x, source.halfUp.y) * scale;
        }
    } else if (grid == GridMode::Dome || grid == GridMode::Sphere_EQR || grid == GridMode::Sphere_EAC) {
        const glm::vec3 rot = renderRotate();
        glm::mat4 model(1.f);
        model = glm::rotate(model, glm::radians(rot.z), glm::vec3(0, 0, 1)); // roll
        model = glm::rotate(model, glm::radians(rot.x), glm::vec3(1, 0, 0)); // pitch
        model = glm::rotate(model, glm::radians(rot.y), glm::vec3(0, 1, 0)); // yaw
        source.kind = cplay::audio::SpatialPlacement::Field;
        source.rotation = glm::mat3(model);
        if (grid == GridMode::Dome) {
            const double fov = SyncHelper::instance().variables.fov;
            source.fieldHalfAngle = glm::radians(static_cast<float>(std::clamp(fov, 0.0, 360.0)) * 0.5f);
        }
    }
    return source;
}

void BaseLayer::updateAudioSpatialSource() {
    // A synced audio mapping change: the output channel count follows the up/down mix.
    if (m_audioOutputRefresh.exchange(false) && hasInitialized())
        updateAudioOutput();
    m_audioMixer.setSource(audioSpatialSource());
}

bool BaseLayer::audioMappingEnabled() const {
    return m_audioMappingEnabled.load();
}

void BaseLayer::setAudioMappingEnabled(bool enabled) {
    if (m_audioMappingEnabled.exchange(enabled) != enabled)
        setNeedSync();
}

bool BaseLayer::audioMixingEnabled() const {
    return AudioSettings::portAudioMixInputToOutput() && m_audioMappingEnabled.load();
}

bool BaseLayer::spatialAudioEnabled() const {
    return m_spatialAudioEnabled.load();
}

void BaseLayer::setSpatialAudioEnabled(bool enabled) {
    if (m_spatialAudioEnabled.exchange(enabled) != enabled)
        setNeedSync();
}

int BaseLayer::audioId() {
    return -1;
}

void BaseLayer::setAudioId(int) {
    // Overwrite in derived class
}

bool BaseLayer::isAudioEnabled() const {
    // Overwrite in derived class
    return isMaster(); // always support audio on master
}

void BaseLayer::enableAudio(bool) {
    // Overwrite in derived class
}

std::vector<Track> BaseLayer::audioTracks() {
    // Overwrite in derived class
    return {};
}

void BaseLayer::updateAudioOutput() {
    // Overwrite in derived class
}

void BaseLayer::setVolume(int, bool) {
    // Overwrite in derived class
}

void BaseLayer::setVolumeScaling(float vScale) {
    m_volumeScaling = vScale;
}

float BaseLayer::slideVolumeScaling() const {
    return m_slideVolumeScaling;
}

void BaseLayer::setSlideVolumeScaling(float vScale) {
    m_slideVolumeScaling = vScale;
}

void BaseLayer::setVolumeMute(bool) {
    // Overwrite in derived class
}

bool BaseLayer::existOnMasterOnly() const {
    // Overwrite in derived class
    return m_existOnMasterOnly;
}

void BaseLayer::setExistOnMasterOnly(bool value) {
    if (m_existOnMasterOnly == value)
        return;

    m_existOnMasterOnly = value;
    setNeedSync();
}

bool BaseLayer::supportsReceiveOnNodesOnly(LayerType type) {
    switch (type) {
#ifdef NDI_SUPPORT
    case NDI:
#endif
#ifdef OMT_SUPPORT
    case OMT:
#endif
#ifdef STREAM_LAYER
    case STREAM:
#endif
#ifdef YOUTUBE_LAYER
    case YOUTUBE:
#endif
#ifdef WEBRTC_LAYER
    case WEBRTC:
#endif
        return true;
    default:
        return false;
    }
}

bool BaseLayer::receiveOnNodesOnly() const {
    return m_receiveOnNodesOnly.load();
}

void BaseLayer::setReceiveOnNodesOnly(bool enabled) {
    if (m_receiveOnNodesOnly.exchange(enabled) != enabled)
        setNeedSync();
}

bool BaseLayer::receiveOnNodesOnlyActive() const {
    // A node has the layer, so existOnMasterOnly() is only true for a master copy.
    return m_receiveOnNodesOnly.load() && supportsReceiveOnNodesOnly(m_type) && !existOnMasterOnly();
}

bool BaseLayer::masterSkipsReceive() const {
    return isMaster() && receiveOnNodesOnlyActive();
}

namespace {
uint64_t packSize(int width, int height) {
    return (static_cast<uint64_t>(static_cast<uint32_t>(width)) << 32) | static_cast<uint32_t>(height);
}
}

void BaseLayer::receiveOnNodesOnlySourceSize(int& width, int& height) const {
    // What a node receives now wins over a size remembered from before.
    if (isMaster() && receiveOnNodesOnlyActive() && NodeCaptureInventory::isReady()) {
        for (const auto& [role, s] : NodeCaptureInventory::instance().layerStatuses(identifier())) {
            if (s.nodeOnline && s.ok && s.width > 0 && s.height > 0) {
                m_receiveOnNodesOnlySourceSize.store(packSize(s.width, s.height));
                break;
            }
        }
    }
    const uint64_t size = m_receiveOnNodesOnlySourceSize.load();
    width = static_cast<int>(size >> 32);
    height = static_cast<int>(size & 0xffffffffu);
}

void BaseLayer::setReceiveOnNodesOnlySourceSize(int width, int height) {
    if (width > 0 && height > 0)
        m_receiveOnNodesOnlySourceSize.store(packSize(width, height));
}

bool BaseLayer::supportsAudioToMaster(LayerType type) {
    switch (type) {
#ifdef DIRECTSHOW_SUPPORT
    case DIRECTSHOW:
#endif
#ifdef CAPTURE_SUPPORT
    case CAPTURE:
#endif
        return true;
    default:
        return false;
    }
}

bool BaseLayer::audioToMaster() const {
    return m_audioToMaster.load();
}

void BaseLayer::setAudioToMaster(bool enabled) {
    if (m_audioToMaster.exchange(enabled) != enabled && isMaster())
        setNeedSync();
}

bool BaseLayer::audioToMasterActive() const {
    // A node has the layer, so existOnMasterOnly() is only true for a master copy.
    return m_audioToMaster.load() && supportsAudioToMaster(m_type) && !existOnMasterOnly() && !targetNode().empty();
}

bool BaseLayer::sendsAudioToMaster() const {
    return !isMaster() && audioToMasterActive() && captureTargetIsLocal();
}

bool BaseLayer::playsAudioFromNode() const {
    // A master that is the target itself captures, and plays, its own audio.
    return isMaster() && audioToMasterActive() && !captureTargetIsLocal();
}

std::string BaseLayer::audioToMasterStatus() const {
    if (playsAudioFromNode()) {
        if (!isAudioEnabled())
            return "Audio on the master is disabled in the audio settings";
        std::lock_guard<std::mutex> lock(m_audioToMasterMutex);
        return m_audioFromNodePlayer ? m_audioFromNodePlayer->status() : std::string("Waiting for the layer to play");
    }
    if (sendsAudioToMaster()) {
        std::lock_guard<std::mutex> lock(m_audioToMasterMutex);
        return m_audioToMasterSender
                   ? std::format("Sending to the master; video latency {:.0f} ms", m_audioToMasterSender->videoLatencyNs() / 1.0e6)
                   : std::string("Sending to the master");
    }
    if (isMaster() && audioToMasterActive())
        return "The master captures this layer itself and plays its audio directly";
    return {};
}

std::shared_ptr<nodeaudio::NodeAudioSender> BaseLayer::audioToMasterSender() {
    std::lock_guard<std::mutex> lock(m_audioToMasterMutex);
    if (!m_audioToMasterSender)
        m_audioToMasterSender = std::make_shared<nodeaudio::NodeAudioSender>(identifier(),
                                                                             sgct::ClusterManager::instance().serverAddress());
    return m_audioToMasterSender;
}

void BaseLayer::releaseAudioToMaster() {
    std::shared_ptr<nodeaudio::NodeAudioSender> sender;
    std::unique_ptr<nodeaudio::NodeAudioPlayer> player;
    {
        std::lock_guard<std::mutex> lock(m_audioToMasterMutex);
        sender.swap(m_audioToMasterSender);
        player.swap(m_audioFromNodePlayer);
    }
    // Destroyed outside the lock: both join their worker threads.
}

void BaseLayer::restartAudioFromNode() {
    std::lock_guard<std::mutex> lock(m_audioToMasterMutex);
    if (m_audioFromNodePlayer)
        m_audioFromNodePlayer->restart();
}

void BaseLayer::updateAudioFromNode(bool wanted, float volume) {
    if (!playsAudioFromNode()) {
        bool hasPlayer = false;
        {
            std::lock_guard<std::mutex> lock(m_audioToMasterMutex);
            hasPlayer = m_audioFromNodePlayer != nullptr;
        }
        if (hasPlayer)
            releaseAudioToMaster();
        return;
    }
    if (!wanted)
        return; // the output closes shortly after the keep-alive calls stop
    std::lock_guard<std::mutex> lock(m_audioToMasterMutex);
    if (!m_audioFromNodePlayer)
        m_audioFromNodePlayer = std::make_unique<nodeaudio::NodeAudioPlayer>(identifier());
    m_audioFromNodePlayer->keepAlive(volume, audioLevelsEnabled(), audioMixingEnabled(), audioSpatialSource(),
                                     static_cast<uint16_t>(std::clamp(AudioSettings::nodeAudioPort(), 1, 65535)),
                                     AudioSettings::nodeAudioDelay());
    const float peak = m_audioFromNodePlayer->takePeak();
    if (peak >= 0.f)
        reportAudioLevel(peak);
}

int BaseLayer::eofMode() const {
    return -1;
}

void BaseLayer::setEOFMode(int) {
    // Overwrite in derived class
}

void BaseLayer::setTimePause(bool, bool) {
    // Overwrite in derived class
}

void BaseLayer::setTimePosition(double, bool) {
    // Overwrite in derived class
}

bool BaseLayer::seekSettledAt(double) {
    return true;
}

void BaseLayer::setLoopTime(double, double, bool) {
    // Overwrite in derived class
}

bool BaseLayer::loopTimeEnabled() const {
    return false;
}

double BaseLayer::loopTimeA() const {
    return 0.0;
}

double BaseLayer::loopTimeB() const {
    return 0.0;
}

void BaseLayer::setValue(std::string, int) {
    // Overwrite in derived class
}

bool BaseLayer::isQRCodeDetectionEnabled() const {
    return m_subdivision && m_subdivision->qrEnabled();
}

void BaseLayer::setQRCodeDetectionEnabled(bool enabled) {
    if (!m_subdivision)
        return;
    m_subdivision->setQrEnabled(enabled);
    if (isMaster())
        setNeedSync();
}

int BaseLayer::textureDivisionMode() const {
    return m_subdivision ? m_subdivision->mode() : 0;
}

void BaseLayer::setTextureDivisionMode(int mode) {
    if (!m_subdivision || m_subdivision->mode() == mode)
        return;
    m_subdivision->setMode(mode);
    if (isMaster())
        setNeedSync();
}

int BaseLayer::textureDivisionGrid() const {
    return m_subdivision ? m_subdivision->grid() : 0;
}

void BaseLayer::setTextureDivisionGrid(int grid) {
    if (!m_subdivision || m_subdivision->grid() == grid)
        return;
    m_subdivision->setGrid(grid);
    if (isMaster())
        setNeedSync();
}

int BaseLayer::textureDuplicateCount() const {
    return m_subdivision ? m_subdivision->duplicateCount() : 0;
}

bool BaseLayer::setTextureDuplicateCount(int count) {
    if (!m_subdivision)
        return false;
    if (m_subdivision->duplicateCount() == count)
        return true;
    if (!m_subdivision->setDuplicateCount(count))
        return false;
    if (isMaster())
        setNeedSync();
    return true;
}

std::string BaseLayer::textureDuplicateName(int index) const {
    return m_subdivision ? m_subdivision->duplicateName(index) : std::to_string(index + 1);
}

void BaseLayer::setTextureDuplicateName(int index, const std::string& name) {
    if (m_subdivision)
        m_subdivision->setDuplicateName(index, name);
}

int BaseLayer::textureDivisionMergeColumns() const {
    return m_subdivision ? m_subdivision->mergeColumns() : 0;
}

int BaseLayer::textureDivisionMergeRows() const {
    return m_subdivision ? m_subdivision->mergeRows() : 0;
}

bool BaseLayer::setTextureDivisionMerge(int cols, int rows) {
    if (!m_subdivision)
        return false;
    if (m_subdivision->mergeColumns() == cols && m_subdivision->mergeRows() == rows)
        return true;
    if (!m_subdivision->setMerge(cols, rows))
        return false;
    if (isMaster())
        setNeedSync();
    return true;
}

void BaseLayer::applyTextureDivisionMerge() {
    if (m_subdivision)
        m_subdivision->applyMerge();
}

bool BaseLayer::supportsTextureSubdivision() const {
    return m_subdivision != nullptr;
}

void BaseLayer::enableTextureSubdivision() {
    if (!m_subdivision)
        m_subdivision = std::make_unique<TextureSubdivision>(this);
}

void BaseLayer::encodeTypeCore(std::vector<std::byte>&) {
    // Overwrite in derived class
}

void BaseLayer::decodeTypeCore(const std::vector<std::byte>&, unsigned int&) {
    // Overwrite in derived class
}

void BaseLayer::encodeTypeAlways(std::vector<std::byte>&) {
    // Overwrite in derived class
}

void BaseLayer::decodeTypeAlways(const std::vector<std::byte>&, unsigned int&) {
    // Overwrite in derived class
}

void BaseLayer::encodeTypeProperties(std::vector<std::byte>&) {
    // Overwrite in derived class
}

void BaseLayer::decodeTypeProperties(const std::vector<std::byte>&, unsigned int&) {
    // Overwrite in derived class
}

bool BaseLayer::hasSubLayers() const {
    if (!m_subdivision)
        return false;
    // While a placeholder or the no-signal image shows, the layer renders that as a whole,
    // except duplicates: each of them shows it (see updateDuplicatesWithReplacementImage()).
    if ((masterPlaceholderEnabled() || noSignalImageEnabled())
        && m_subdivision->mode() != TextureSubdivision::Duplicate)
        return false;
    return m_subdivision->hasSubLayers();
}

std::vector<std::shared_ptr<BaseLayer>> BaseLayer::getSubLayers() const {
    if (m_subdivision)
        return m_subdivision->subLayers();
    return {};
}

void BaseLayer::encodeBaseCore(std::vector<std::byte>& data, bool includePath) const {
    sgct::serializeObject(data, m_hierachy);
    if (includePath)
        sgct::serializeObject(data, filepath());
    else
        sgct::serializeObject(data, std::string{});
    sgct::serializeObject(data, renderData.flipY);
    sgct::serializeObject(data, m_receiveOnNodesOnly.load());
}

void BaseLayer::decodeBaseCore(const std::vector<std::byte>& data, unsigned int& pos) {
    sgct::deserializeObject(data, pos, m_hierachy);
    std::string path;
    sgct::deserializeObject(data, pos, path);
    if (m_filepath.change(std::move(path)))
        m_sourceChanged = true;
    sgct::deserializeObject(data, pos, renderData.flipY);
    bool receiveOnNodesOnly = false;
    sgct::deserializeObject(data, pos, receiveOnNodesOnly);
    m_receiveOnNodesOnly.store(receiveOnNodesOnly);

    // Marking as needSync means we know update has occured, which we need to clear
    m_syncRequest.request();
}

namespace {
// Parts of the animation state that encodeBaseAlways() sends.
constexpr uint8_t AnimTransform = 1;
constexpr uint8_t AnimMask = 2;
constexpr uint8_t AnimParticles = 4;
}

void BaseLayer::encodeBaseAlways(std::vector<std::byte>& data) const {
    sgct::serializeObject(data, m_shouldUpdate);
    sgct::serializeObject(data, static_cast<uint8_t>(m_loading.load()));
    sgct::serializeObject(data, renderData.alpha);

    std::unique_lock lock(m_valuesMutex);
    const bool animActive = m_animActive;
    const cplay::anim::LayerAnimState a = m_animState;
    lock.unlock();
    sgct::serializeObject(data, animActive);
    if (animActive) {
        // Only the parts of the state in use are sent; the others keep their defaults.
        const uint8_t parts = (a.hasTransform() ? AnimTransform : 0) | (a.hasMask() ? AnimMask : 0)
                            | (a.hasParticles() ? AnimParticles : 0);
        sgct::serializeObject(data, parts);
        if (parts & AnimTransform) {
            sgct::serializeObject(data, a.alphaMul);
            sgct::serializeObject(data, a.move.x);
            sgct::serializeObject(data, a.move.y);
            sgct::serializeObject(data, a.scale);
            sgct::serializeObject(data, a.spin);
            for (int i = 0; i < 3; ++i) {
                sgct::serializeObject(data, a.rotateOffset[i]);
                sgct::serializeObject(data, a.translateOffset[i]);
                sgct::serializeObject(data, a.planeAngleOffset[i]);
                sgct::serializeObject(data, a.planePosOffset[i]);
            }
        }
        if (parts & AnimMask) {
            sgct::serializeObject(data, a.maskType);
            sgct::serializeObject(data, a.maskProgress);
            sgct::serializeObject(data, a.maskFeather);
            sgct::serializeObject(data, a.maskAngle);
            sgct::serializeObject(data, a.maskCenter.x);
            sgct::serializeObject(data, a.maskCenter.y);
            sgct::serializeObject(data, a.maskInvert);
        }
        if (parts & AnimParticles) {
            sgct::serializeObject(data, a.particleMode);
            sgct::serializeObject(data, a.particleProgress);
            sgct::serializeObject(data, a.particleSpread);
            sgct::serializeObject(data, a.particleStagger);
            sgct::serializeObject(data, a.particleColumns);
            sgct::serializeObject(data, a.particleSeed);
        }
    }
}

void BaseLayer::decodeBaseAlways(const std::vector<std::byte>& data, unsigned int& pos) {
    sgct::deserializeObject(data, pos, m_shouldUpdate);
    uint8_t loading = 0;
    sgct::deserializeObject(data, pos, loading);
    m_loading = static_cast<Loading>(loading);
    sgct::deserializeObject(data, pos, renderData.alpha);

    sgct::deserializeObject(data, pos, m_animActive);
    m_animState = cplay::anim::LayerAnimState();
    if (m_animActive) {
        auto &a = m_animState;
        uint8_t parts = 0;
        sgct::deserializeObject(data, pos, parts);
        if (parts & AnimTransform) {
            sgct::deserializeObject(data, pos, a.alphaMul);
            sgct::deserializeObject(data, pos, a.move.x);
            sgct::deserializeObject(data, pos, a.move.y);
            sgct::deserializeObject(data, pos, a.scale);
            sgct::deserializeObject(data, pos, a.spin);
            for (int i = 0; i < 3; ++i) {
                sgct::deserializeObject(data, pos, a.rotateOffset[i]);
                sgct::deserializeObject(data, pos, a.translateOffset[i]);
                sgct::deserializeObject(data, pos, a.planeAngleOffset[i]);
                sgct::deserializeObject(data, pos, a.planePosOffset[i]);
            }
        }
        if (parts & AnimMask) {
            sgct::deserializeObject(data, pos, a.maskType);
            sgct::deserializeObject(data, pos, a.maskProgress);
            sgct::deserializeObject(data, pos, a.maskFeather);
            sgct::deserializeObject(data, pos, a.maskAngle);
            sgct::deserializeObject(data, pos, a.maskCenter.x);
            sgct::deserializeObject(data, pos, a.maskCenter.y);
            sgct::deserializeObject(data, pos, a.maskInvert);
        }
        if (parts & AnimParticles) {
            sgct::deserializeObject(data, pos, a.particleMode);
            sgct::deserializeObject(data, pos, a.particleProgress);
            sgct::deserializeObject(data, pos, a.particleSpread);
            sgct::deserializeObject(data, pos, a.particleStagger);
            sgct::deserializeObject(data, pos, a.particleColumns);
            sgct::deserializeObject(data, pos, a.particleSeed);
        }
    }
}

void BaseLayer::encodeBaseProperties(std::vector<std::byte>& data) const {
    // One copy: the values decide what follows them in the data.
    const Placement p = placement();
    const cplay::anim::PostEffects fx = postEffects();
    sgct::serializeObject(data, m_visibilityMaximum);
    sgct::serializeObject(data, p.gridMode);
    sgct::serializeObject(data, renderData.stereoMode);
    sgct::serializeObject(data, renderData.eyeMode);

    sgct::serializeObject(data, p.roiEnabled);
    if (p.roiEnabled) {
        sgct::serializeObject(data, p.roi.x);
        sgct::serializeObject(data, p.roi.y);
        sgct::serializeObject(data, p.roi.z);
        sgct::serializeObject(data, p.roi.w);
    }

    if (p.gridMode == BaseLayer::GridMode::Plane) {
        sgct::serializeObject(data, p.azimuth);
        sgct::serializeObject(data, p.elevation);
        sgct::serializeObject(data, p.roll);
        sgct::serializeObject(data, p.distance);
        sgct::serializeObject(data, p.circular);
        sgct::serializeObject(data, p.centreDegrees);
        sgct::serializeObject(data, p.widthDegrees);
        sgct::serializeObject(data, p.horizontal);
        sgct::serializeObject(data, p.vertical);
        sgct::serializeObject(data, p.size.x);
        sgct::serializeObject(data, p.size.y);
        sgct::serializeObject(data, p.aspectRatioConsideration);
    }
    else {
        sgct::serializeObject(data, p.rotate.x);
        sgct::serializeObject(data, p.rotate.y);
        sgct::serializeObject(data, p.rotate.z);
        sgct::serializeObject(data, p.fisheyeCrop.enabled);
        if (p.fisheyeCrop.enabled) {
            sgct::serializeObject(data, p.fisheyeCrop.fov);
            for (int i = 0; i < 3; ++i)
                sgct::serializeObject(data, p.fisheyeCrop.orientation[i]);
            for (int i = 0; i < 4; ++i)
                sgct::serializeObject(data, p.fisheyeCrop.crop[i]);
        }
    }

    sgct::serializeObject(data, m_audioMappingEnabled.load());
    sgct::serializeObject(data, m_spatialAudioEnabled.load());

    sgct::serializeObject(data, fx.enabled);
    if (fx.enabled != 0) {
        for (const glm::vec4 &param : fx.packParams()) {
            for (int i = 0; i < 4; ++i)
                sgct::serializeObject(data, param[i]);
        }
    }
}

void BaseLayer::decodeBaseProperties(const std::vector<std::byte>& data, unsigned int& pos) {
    sgct::deserializeObject(data, pos, m_visibilityMaximum);
    sgct::deserializeObject(data, pos, renderData.gridMode);
    sgct::deserializeObject(data, pos, renderData.stereoMode);
    sgct::deserializeObject(data, pos, renderData.eyeMode);

    sgct::deserializeObject(data, pos, renderData.roiEnabled);
    if (renderData.roiEnabled) {
        sgct::deserializeObject(data, pos, renderData.roi.x);
        sgct::deserializeObject(data, pos, renderData.roi.y);
        sgct::deserializeObject(data, pos, renderData.roi.z);
        sgct::deserializeObject(data, pos, renderData.roi.w);
    }

    if (renderData.gridMode == BaseLayer::GridMode::Plane) {
        sgct::deserializeObject(data, pos, planeData.azimuth);
        sgct::deserializeObject(data, pos, planeData.elevation);
        sgct::deserializeObject(data, pos, planeData.roll);
        sgct::deserializeObject(data, pos, planeData.distance);
        sgct::deserializeObject(data, pos, planeData.circular);
        planeData.circularModeInitialized = true;
        sgct::deserializeObject(data, pos, planeData.centreDegrees);
        sgct::deserializeObject(data, pos, planeData.widthDegrees);
        sgct::deserializeObject(data, pos, planeData.horizontal);
        sgct::deserializeObject(data, pos, planeData.vertical);
        sgct::deserializeObject(data, pos, planeData.specifiedSize.x);
        sgct::deserializeObject(data, pos, planeData.specifiedSize.y);
        sgct::deserializeObject(data, pos, planeData.aspectRatioConsideration);
    }
    else {
        sgct::deserializeObject(data, pos, renderData.rotate.x);
        sgct::deserializeObject(data, pos, renderData.rotate.y);
        sgct::deserializeObject(data, pos, renderData.rotate.z);
        sgct::deserializeObject(data, pos, m_fisheyeCrop.enabled);
        if (m_fisheyeCrop.enabled) {
            sgct::deserializeObject(data, pos, m_fisheyeCrop.fov);
            for (int i = 0; i < 3; ++i)
                sgct::deserializeObject(data, pos, m_fisheyeCrop.orientation[i]);
            for (int i = 0; i < 4; ++i)
                sgct::deserializeObject(data, pos, m_fisheyeCrop.crop[i]);
        }
    }

    bool audioMapping = true;
    sgct::deserializeObject(data, pos, audioMapping);
    const bool mappingChanged = m_audioMappingEnabled.exchange(audioMapping) != audioMapping;
    bool spatialAudio = true;
    sgct::deserializeObject(data, pos, spatialAudio);
    m_spatialAudioEnabled.store(spatialAudio);
    if (mappingChanged)
        m_audioOutputRefresh.store(true); // reopened from the render loop (updateAudioSpatialSource)

    auto &fx = m_postEffects;
    sgct::deserializeObject(data, pos, fx.enabled);
    if (fx.enabled != 0) {
        std::array<glm::vec4, cplay::anim::PostEffects::ParamCount> p;
        for (glm::vec4 &v : p) {
            for (int i = 0; i < 4; ++i)
                sgct::deserializeObject(data, pos, v[i]);
        }
        fx.keyColor = glm::vec3(p[0]);
        fx.keySimilarity = p[0].w;
        fx.keySmoothness = p[1].x;
        fx.keySpill = p[1].y;
        fx.lumaThreshold = p[1].z;
        fx.lumaSmoothness = p[1].w;
        fx.brightness = p[2].x;
        fx.contrast = p[2].y;
        fx.saturation = p[2].z;
        fx.gamma = p[2].w;
        fx.hue = glm::degrees(p[3].x);
        fx.lumaInvert = p[3].y > 0.5f;
        fx.tintColor = glm::vec3(p[4]);
        fx.tintAmount = p[4].w;
        fx.blurRadius = p[5].x;
        fx.sharpenAmount = p[5].y;
        fx.pixelSize = p[5].z;
        fx.vignetteRadius = p[6].x;
        fx.vignetteSoftness = p[6].y;
        fx.vignetteAmount = p[6].z;
        fx.vignetteMode = static_cast<int32_t>(p[6].w + 0.5f);
    }
}

void BaseLayer::encodeFull(std::vector<std::byte>& data) {
    encodeBaseCore(data);
    encodeBaseAlways(data);
    encodeBaseProperties(data);
    encodeTypeCore(data);
    encodeTypeAlways(data);
    encodeTypeProperties(data);
}
void BaseLayer::decodeFull(const std::vector<std::byte>& data, unsigned int& pos) {
    decodeBaseCore(data, pos);
    decodeBaseAlways(data, pos);
    decodeBaseProperties(data, pos);
    decodeTypeCore(data, pos);
    decodeTypeAlways(data, pos);
    decodeTypeProperties(data, pos);
    decodeNodeStreamAudio(data, pos);
}

void BaseLayer::encodeAlways(std::vector<std::byte>& data) {
    encodeBaseAlways(data);
    encodeTypeAlways(data);
}

void BaseLayer::decodeAlways(const std::vector<std::byte>& data, unsigned int& pos) {
    decodeBaseAlways(data, pos);
    decodeTypeAlways(data, pos);
    decodeNodeStreamAudio(data, pos);
}

void BaseLayer::decodeNodeStreamAudio(const std::vector<std::byte>& data, unsigned int& pos) {
#ifdef NODE_STREAM_SUPPORT
    // Only the two node stream receivers can have an audio trailer.
    if (m_type != NODESTREAM
#ifdef NDI_LAYER
        && m_type != NDI
#endif
    )
        return;
    // Disabling node sound also stops the audio trailers. Discard any queued
    // samples even on the first frame without one.
    if (!SyncHelper::instance().variables.enableAudioOnNodes) {
        if (m_nodeStreamAudio)
            m_nodeStreamAudio->clear();
        return;
    }
    if (pos >= data.size())
        return;
    if (!m_nodeStreamAudio)
        m_nodeStreamAudio = std::make_unique<nodeaudio::LayerAudioOutput>(identifier());
    m_nodeStreamAudio->receive(*this, data, pos);
#endif
}

bool BaseLayer::hasInitialized() const {
    return m_hasInitialized;
}

bool BaseLayer::isMaster() const {
    return m_isMaster;
}

uint32_t BaseLayer::identifier() const {
    return m_identifier;
}

bool BaseLayer::isLocked() const {
    return m_isLocked;
}

void BaseLayer::setIsLocked(bool locked) {
    m_isLocked = locked;
}

bool BaseLayer::isEnabled() const {
    return m_isEnabled;
}

void BaseLayer::setEnabled(bool enabled) {
    m_isEnabled = enabled;
}

bool BaseLayer::needSync() const {
    if (m_syncRequest.pending())
        return true;
    // Stored cells still sync while a placeholder or no-signal image is rendered.
    for (const auto& sublayer : getSubLayers()) {
        if (sublayer && sublayer->needSync())
            return true;
    }
    return false;
}

void BaseLayer::consumeSyncRequest() {
    m_syncRequest.consume();
    // Also mark stored sublayers as synced, including temporarily hidden cells.
    for (const auto& sublayer : getSubLayers()) {
        if (sublayer)
            sublayer->consumeSyncRequest();
    }
}

BaseLayer::LayerType BaseLayer::type() const {
    return m_type;
}

void BaseLayer::setType(LayerType t) {
    m_type = t;
    setNeedSync();
}

BaseLayer::LayerHierarchy BaseLayer::hierarchy() const {
    return m_hierachy;
}

void BaseLayer::setHierarchy(LayerHierarchy h) {
    m_hierachy = h;
    setNeedSync();
}

std::string BaseLayer::typeName() const {
    return typeDescription(m_type);
}

std::string BaseLayer::title() const {
    return m_title;
}

void BaseLayer::setTitle(std::string t) {
    m_title = std::move(t);
}

std::string BaseLayer::filepath() const {
    return m_filepath.get();
}

bool BaseLayer::hasFileSource() const {
    switch (type()) {
    case IMAGE:
    case VIDEO:
    case AUDIO:
#ifdef PDF_SUPPORT
    case PDF:
#endif
#ifdef MULTI_VIDEO_LAYER
    case MULTIVIDEO:
#endif
#ifdef SHADER_LAYER
    case SHADER:
#endif
        return true;
#ifdef DIRECTSHOW_SUPPORT
    case DIRECTSHOW:
        return static_cast<const DirectShowLayer *>(this)->presetKey().empty()
            && filepath().find('|') == std::string::npos;
#endif
    default:
        return false;
    }
}

void BaseLayer::setFilePath(std::string p) {
    // A path or URL pasted with its line break (copied from a browser, chat or terminal) would
    // reach mpv as ".../playlist.m3u8\n" and fail with HTTP 404. No path, URL or source name
    // starts or ends with whitespace, so trim it here, where every layer's path is set.
    static constexpr char kWhitespace[] = " \t\r\n\v\f";
    const size_t first = p.find_first_not_of(kWhitespace);
    if (first == std::string::npos)
        p.clear();
    else
        p = p.substr(first, p.find_last_not_of(kWhitespace) - first + 1);
    if (m_filepath.change(std::move(p)))
        m_sourceChanged = true;
    setNeedSync();
}

std::string BaseLayer::loadStatusPath() const {
    const std::lock_guard<std::mutex> lock(m_loadStatusMutex);
    return m_loadStatusPath;
}

std::string BaseLayer::loadError() const {
    const std::lock_guard<std::mutex> lock(m_loadStatusMutex);
    return m_loadError;
}

bool BaseLayer::loadFailed() const {
    const std::lock_guard<std::mutex> lock(m_loadStatusMutex);
    return !m_loadError.empty();
}

void BaseLayer::setLoadError(const std::string &path, const std::string &err) {
    if (err.empty()) {
        clearLoadError();
        return;
    }
    const std::lock_guard<std::mutex> lock(m_loadStatusMutex);
    if (m_loadError == err && m_loadStatusPath == path)
        return; // idempotent - the verifier syncs this every tick
    m_loadStatusPath = path;
    m_loadError = err;
}

void BaseLayer::clearLoadError() {
    const std::lock_guard<std::mutex> lock(m_loadStatusMutex);
    if (m_loadError.empty())
        return; // idempotent
    m_loadStatusPath.clear();
    m_loadError.clear();
}

// Default: nothing to refresh - the layer's loader reports failures directly via setLoadError().
void BaseLayer::collectLoadStatus() {
}

int BaseLayer::volume() const {
    return m_volume;
}

int BaseLayer::volumeAtAlpha(float a) const {
    float volLevelF = static_cast<float>(volume()) * a * m_slideVolumeScaling;
    if (m_volumeScaling >= 0.f && m_volumeScaling < 1.f) {
        volLevelF *= m_volumeScaling;
    }
    return static_cast<int>(volLevelF);
}

int BaseLayer::keepVisibilityForNumSlides() const {
    return m_keepVisibilityForNumSlides;
}

void BaseLayer::setKeepVisibilityForNumSlides(int k) {
    m_keepVisibilityForNumSlides = k;
}

void BaseLayer::setMasterPlaceholder(bool enabled) {
#ifdef TEXT_LAYER
    enabled = enabled && isMaster();
#else
    enabled = false;
#endif
    if (enabled && !m_masterPlaceholderEnabled) {
        // The source size before the placeholder replaces it, for its aspect ratio.
        setReceiveOnNodesOnlySourceSize(width(), height());
    }
    if (m_masterPlaceholderEnabled.exchange(enabled) != enabled)
        setNeedSync();
}

bool BaseLayer::masterPlaceholderEnabled() const {
    return m_masterPlaceholderEnabled;
}

bool BaseLayer::masterPlaceholderReady() const {
#ifdef TEXT_LAYER
    return m_masterPlaceholder && m_masterPlaceholder->ready();
#else
    return false;
#endif
}

bool BaseLayer::updateMasterPlaceholder() {
    if (!masterPlaceholderEnabled())
        return false;
#ifdef TEXT_LAYER
    if (!m_masterPlaceholder) {
        m_masterPlaceholder = std::make_unique<TextLayer>();
        m_masterPlaceholder->setIsMaster(true);
        m_masterPlaceholder->setCenterVertically(true);
        m_masterPlaceholder->setFitToTexture(true);
        m_masterPlaceholder->setFont(SubtitleSettings::subtitleFontFamily().toStdString());
    }
    // Refresh the label after renaming or duplicating a layer.
    const std::string label = masterPlaceholderLabel();
    int width = 1280;
    int height = 256;
    masterPlaceholderSize(width, height);
    applyTextureDivisionMerge();
    // Fit one text block to the complete merged plane, rather than stretching the
    // source-sized placeholder across a layout with a different aspect ratio.
    if (textureDivisionMode() == TextureSubdivision::Division
        && textureDivisionMergeColumns() > 0 && textureDivisionMergeRows() > 0
        && m_subdivision->hasSubLayers()) {
        const auto extent = computedPlaneSize();
        if (extent && extent->x > 0.f && extent->y > 0.f) {
            const int maxSize = std::clamp(std::max(width, height), 256, 4096);
            const double aspect = static_cast<double>(extent->x) / extent->y;
            width = aspect >= 1.0 ? maxSize : std::max(1, static_cast<int>(std::round(maxSize * aspect)));
            height = aspect >= 1.0 ? std::max(1, static_cast<int>(std::round(maxSize / aspect))) : maxSize;
        }
    }
    const bool sizeChanged = m_masterPlaceholder->width() != width || m_masterPlaceholder->height() != height;
    if (sizeChanged)
        m_masterPlaceholder->setTextureSize(width, height);
    if (m_masterPlaceholder->text() != label || sizeChanged) {
        // Largest font that fits the longest line and all lines.
        size_t lineCount = 0;
        size_t longest = 1;
        size_t start = 0;
        while (start <= label.size()) {
            const size_t end = std::min(label.find('\n', start), label.size());
            longest = std::max(longest, end - start);
            ++lineCount;
            start = end + 1;
        }
        const int byWidth = static_cast<int>(width * 1.4 / static_cast<double>(longest));
        const int byHeight = static_cast<int>(height * 0.3 / static_cast<double>(lineCount));
        m_masterPlaceholder->setFontSize(std::clamp(std::min(byWidth, byHeight), 12, std::max(48, height / 8)));
        m_masterPlaceholder->setText(label);
    }
    std::string backgroundHex;
    const bool background = masterPlaceholderBackground(backgroundHex);
    if (background != m_masterPlaceholder->backgroundEnabled() || (background && backgroundHex != m_masterPlaceholder->backgroundColorHex())) {
        const QColor c(QString::fromStdString(backgroundHex));
        m_masterPlaceholder->setBackground(background, backgroundHex, static_cast<float>(c.redF()),
                                           static_cast<float>(c.greenF()), static_cast<float>(c.blueF()));
    }
    // Font discovery may finish after the layer was created.
    if (m_masterPlaceholder->fontName().empty() && Application::isCreated()) {
        const auto fonts = Application::instance().fonts();
        if (!fonts.empty())
            m_masterPlaceholder->setFont(fonts.front().toStdString());
    }
    if (!m_masterPlaceholder->fontName().empty())
        m_masterPlaceholder->update();
    if (gridMode() == GridMode::Plane)
        updatePlane();
    updateDuplicatesWithReplacementImage();
#endif
    clearLoadError();
    return true;
}

bool BaseLayer::updateNoSignalImage(bool noSignal, const std::string& file) {
    m_noSignal = noSignal;
    const std::string imageFile = m_useNoSignalImage ? file : std::string();
    if (imageFile.empty()) {
        m_noSignalImageEnabled = false;
        // Not reset: width()/height() may read m_noSignalImage from other threads.
        if (m_noSignalImage && !m_noSignalImageFile.empty())
            m_noSignalImage->processImageUpload("", true);
        m_noSignalImageFile.clear();
        return false;
    }
    if (!m_noSignalImage) {
        m_noSignalImage = std::make_unique<ImageLayer>("no-signal");
        m_noSignalImage->setIsMaster(isMaster());
    }
    // Only force a (re)load when the file changes, so a broken file is not retried every frame.
    const bool fileChanged = imageFile != m_noSignalImageFile;
    m_noSignalImageFile = imageFile;
    m_noSignalImage->processImageUpload(imageFile, fileChanged);
    if (m_noSignalImage->ready())
        m_noSignalImage->updateFrame();
    m_noSignalImageEnabled = noSignal && m_noSignalImage->ready();
    if (m_noSignalImageEnabled)
        updateDuplicatesWithReplacementImage();
    return m_noSignalImageEnabled;
}

bool BaseLayer::noSignalImageEnabled() const {
    return m_noSignalImageEnabled;
}

bool BaseLayer::noSignalHidden() const {
    return m_noSignal && !m_noSignalImageEnabled;
}

bool BaseLayer::useNoSignalImage() const {
    return m_useNoSignalImage;
}

void BaseLayer::setUseNoSignalImage(bool use) {
    if (m_useNoSignalImage.exchange(use) != use && isMaster())
        setNeedSync();
}

namespace {
std::mutex s_noSignalImageMutex;
std::map<int, std::string> s_noSignalImageFiles;
}

void BaseLayer::setNoSignalImageFile(LayerType type, const std::string& file) {
    std::lock_guard<std::mutex> lock(s_noSignalImageMutex);
    s_noSignalImageFiles[static_cast<int>(type)] = file;
}

std::string BaseLayer::noSignalImageFile(LayerType type) {
    std::lock_guard<std::mutex> lock(s_noSignalImageMutex);
    const auto it = s_noSignalImageFiles.find(static_cast<int>(type));
    return it != s_noSignalImageFiles.end() ? it->second : std::string();
}

unsigned int BaseLayer::textureId() const {
#ifdef TEXT_LAYER
    if (masterPlaceholderEnabled())
        return m_masterPlaceholder ? m_masterPlaceholder->textureId() : 0;
#endif
    if (noSignalImageEnabled())
        return m_noSignalImage->textureId();
    return renderData.texId;
}

unsigned int BaseLayer::shownTextureId() const {
    const unsigned int texture = textureId();
    return texture && m_effectTexture ? m_effectTexture->id : texture;
}

void BaseLayer::setEffectTexture(std::shared_ptr<const cplay::EffectTexture> texture) {
    m_effectTexture = std::move(texture);
}

std::string BaseLayer::referenceName() const {
    return m_referenceName;
}

void BaseLayer::setReferenceName(std::string name) {
    m_referenceName = std::move(name);
}

void BaseLayer::waitForTexture() {
    // Same source as textureId()
#ifdef TEXT_LAYER
    if (masterPlaceholderEnabled()) {
        if (m_masterPlaceholder)
            m_masterPlaceholder->waitForTexture();
        return;
    }
#endif
    if (noSignalImageEnabled()) {
        m_noSignalImage->waitForTexture();
        return;
    }
    std::lock_guard<std::mutex> lock(m_textureFenceMutex);
    if (m_textureFence)
        glWaitSync(m_textureFence, 0, GL_TIMEOUT_IGNORED);
}

unsigned int BaseLayer::acquireTextureForRead() {
    const unsigned int texId = textureId();
    waitForTexture();
    return texId;
}

void BaseLayer::releaseTextureForRead(unsigned int) {
    // Overwrite in derived classes that write into a texture that may still be read
}

void BaseLayer::publishTextureFence() {
    // Only the master shows a layer in more than one window.
    if (!m_isMaster)
        return;

    if (s_hasOrphanedFences.exchange(false)) {
        std::lock_guard<std::mutex> lock(s_orphanedFenceMutex);
        for (GLsync orphan : s_orphanedFences)
            glDeleteSync(orphan);
        s_orphanedFences.clear();
    }

    // The flush makes the fence visible to the other windows' contexts.
    GLsync fence = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    glFlush();

    std::lock_guard<std::mutex> lock(m_textureFenceMutex);
    if (m_textureFence)
        glDeleteSync(m_textureFence);
    m_textureFence = fence;
}

void BaseLayer::releaseTextureFence() {
    std::lock_guard<std::mutex> lock(m_textureFenceMutex);
    if (m_textureFence) {
        glDeleteSync(m_textureFence);
        m_textureFence = nullptr;
    }
}

unsigned int BaseLayer::textureInternalFormat() const {
    return GL_RGBA8;
}

int BaseLayer::width() const {
#ifdef TEXT_LAYER
    if (masterPlaceholderEnabled())
        return m_masterPlaceholder ? m_masterPlaceholder->width() : 0;
#endif
    if (noSignalImageEnabled())
        return m_noSignalImage->width();
    return renderData.width;
}

int BaseLayer::height() const {
#ifdef TEXT_LAYER
    if (masterPlaceholderEnabled())
        return m_masterPlaceholder ? m_masterPlaceholder->height() : 0;
#endif
    if (noSignalImageEnabled())
        return m_noSignalImage->height();
    return renderData.height;
}

bool BaseLayer::sizeIsFromMedia() const {
#ifdef TEXT_LAYER
    if (masterPlaceholderEnabled())
        return false;
#endif
    return !noSignalImageEnabled();
}

float BaseLayer::alpha() const {
    return renderData.alpha;
}

bool BaseLayer::visibilityLocked() const {
    return m_visibilityMaximum >= 0;
}

int BaseLayer::visibilityMaximum() const {
    return visibilityLocked() ? m_visibilityMaximum : 100;
}

float BaseLayer::maximumAlpha() const {
    return static_cast<float>(visibilityMaximum()) * 0.01f;
}

void BaseLayer::setVisibilityMaximum(int maximum) {
    m_visibilityMaximum = std::clamp(maximum, -1, 100);
    setAlpha(alpha());
    setNeedSync();
}

void BaseLayer::setAlpha(float a) {
    a = std::clamp(a, 0.f, maximumAlpha());
    if(a == alpha()) {
        return;
    }

    if (a > 0.f) {
        // Always set as should update if visible.
        // However might still be update if not visible.
        // See slide scheme.
        setShouldUpdate(true);
    }

    // Alpha starts/stop layer depending on visibility changes.
    if (isMaster()) {
        if (alpha() <= 0.f && a > 0.f) {
            if (ready()) {
                startForVisibility();
            } else {
                m_pendingStart = true;
            }
        }
        else if (alpha() > 0.f && a <= 0.f) {
            m_pendingStart = false;
            m_resumeStartMs = 0;
            stop();
        }

        // Check if a deferred start can now be fulfilled
        if (m_pendingStart && a > 0.f && ready() && m_pendingStart.exchange(false)) {
            startForVisibility();
        }

       //Alpha controls volume level as well, from 0 to desired value (100%)
       setVolume(volumeAtAlpha(a), false);
    }

    renderData.alpha = a;

    // Propagate to stored cells even while the master renders a capture placeholder.
    // Duplicates keep their own visibility, which the layer's scales.
    const bool duplicates = textureDivisionMode() == TextureSubdivision::Duplicate;
    for (const auto& sublayer : getSubLayers()) {
        if (!sublayer)
            continue;
        if (duplicates)
            sublayer->setParentAlpha(a);
        else
            sublayer->setAlpha(a);
    }

    // Is handled always right now anyway.
    // If slideModel or layerModel changed
    // setNeedSync();
}

bool BaseLayer::shouldUpdate() const {
    return m_shouldUpdate;
}

void BaseLayer::setShouldUpdate(bool value) {
    m_shouldUpdate = value;
    if (value) {
        Loading release = Loading::Release;
        m_loading.compare_exchange_strong(release, Loading::OnDemand);
    }
    if (value && m_pendingStart && isMaster() && ready() && m_pendingStart.exchange(false)) {
        startForVisibility();
    }
}

bool BaseLayer::shouldUpdateFrame() const {
    return m_shouldUpdateFrame;
}

void BaseLayer::setShouldUpdateFrame(bool value) {
    m_shouldUpdateFrame = value;
}

bool BaseLayer::shouldPreLoad() const {
    return m_loading == Loading::Ahead;
}

void BaseLayer::setShouldPreLoad(bool value) {
    m_loading = value ? Loading::Ahead : Loading::OnDemand;
}

bool BaseLayer::shouldRelease() const {
    return m_loading == Loading::Release;
}

void BaseLayer::requestRelease() {
    m_loading = Loading::Release;
}

bool BaseLayer::flipY() const {
    return renderData.flipY;
}

bool BaseLayer::renderFlipY() const {
    const int replacementFlip = m_replacementImageFlip;
    if (replacementFlip >= 0)
        return replacementFlip == 1;
    if (masterPlaceholderEnabled())
        return false;
    if (noSignalImageEnabled())
        return m_noSignalImage->flipY();
    return flipY();
}

void BaseLayer::setFlipY(bool f) {
    renderData.flipY = f;
    setNeedSync();
}

uint8_t BaseLayer::gridMode() const {
    return renderData.gridMode;
}

void BaseLayer::setGridMode(uint8_t g) {
    // Apply the global default once, including layers switched to Plane later.
    // Explicit choices and cloned/synchronized settings remain authoritative.
    if (isMaster() && g == GridMode::Plane && !planeData.circularModeInitialized) {
        planeData.circular = GridSettings::circularEnabled();
        planeData.circularModeInitialized = true;
    }
    renderData.gridMode = g;
    if (!isMaster() && gridMode() == GridMode::Plane) {
        updatePlane();
    }
    setNeedSync();
}

uint8_t BaseLayer::stereoMode() const {
    return renderData.stereoMode;
}

uint8_t BaseLayer::renderStereoMode() const {
    return masterPlaceholderEnabled() || noSignalImageEnabled() || m_replacementImageFlip >= 0
        ? static_cast<uint8_t>(No_2D) : stereoMode();
}

void BaseLayer::setReplacementImage(bool active, bool flipY) {
    m_replacementImageFlip = active ? (flipY ? 1 : 0) : -1;
}

float BaseLayer::parentAlpha() const {
    return m_parentAlpha;
}

void BaseLayer::setParentAlpha(float a) {
    m_parentAlpha = std::clamp(a, 0.f, 1.f);
}

void BaseLayer::updateDuplicatesWithReplacementImage() {
    if (textureDivisionMode() != TextureSubdivision::Duplicate)
        return;
    m_subdivision->updateSubLayers(textureId(), width(), height(), renderFlipY());
}

void BaseLayer::setStereoMode(uint8_t s) {
    renderData.stereoMode = s;
    if (!isMaster() && gridMode() == GridMode::Plane) {
        updatePlane();
    }
    setNeedSync();
}

bool BaseLayer::stereoEyesSwapped() const {
    return taggedRightEyeFirst() && renderStereoMode() > 0 && renderStereoMode() == taggedStereoMode();
}

uint8_t BaseLayer::eyeMode() const {
    return renderData.eyeMode;
}

void BaseLayer::setEyeMode(uint8_t e) {
    renderData.eyeMode = e;
    setNeedSync();
}

// Returns false if this layer should be skipped for the given frustum eye
 // (frustumEye: 0=Mono, 1=StereoLeft, 2=StereoRight - matches sgct::FrustumMode)
bool BaseLayer::shouldRenderForEye(int frustumEye) const {
    if (renderData.eyeMode == static_cast<uint8_t>(EyeMode::Left))
        return frustumEye != 2;
    if (renderData.eyeMode == static_cast<uint8_t>(EyeMode::Right))
        return frustumEye == 2;
    return true;
}

const glm::vec3 &BaseLayer::rotate() const {
    return renderData.rotate;
}

void BaseLayer::setRotate(const glm::vec3 &r) {
    {
        const std::lock_guard<std::mutex> lock(m_valuesMutex);
        renderData.rotate = r;
    }
    setNeedSync();
}

const glm::vec3 &BaseLayer::translate() const {
    return renderData.translate;
}

void BaseLayer::setTranslate(const glm::vec3 &t) {
    {
        const std::lock_guard<std::mutex> lock(m_valuesMutex);
        renderData.translate = t;
    }
    setNeedSync();
}

bool BaseLayer::roiEnabled() const {
    return renderData.roiEnabled;
}

void BaseLayer::setRoiEnabled(bool value) {
    renderData.roiEnabled = value;
    setNeedSync();
}

const glm::vec4 &BaseLayer::roi() const {
    return renderData.roi;
}

void BaseLayer::setRoi(const glm::vec4 &r) {
    {
        const std::lock_guard<std::mutex> lock(m_valuesMutex);
        renderData.roi = r;
    }
    setNeedSync();
}

void BaseLayer::setRoi(float x, float y, float width, float height) {
    setRoi(glm::vec4(x, y, width, height));
}

bool BaseLayer::autoAspectRoiEnabled(bool master) {
    return master ? GridSettings::autoAspectRoi() : SyncHelper::instance().variables.autoAspectRoi;
}

glm::vec4 BaseLayer::aspectCorrectedRoi(const glm::vec4 &roi, int width, int height, int gridMode, int stereoMode) {
    double target = 0.0;
    if (gridMode == GridMode::Dome)
        target = 1.0;
    else if (gridMode == GridMode::Sphere_EQR)
        target = 2.0;
    if (target <= 0.0 || width <= 0 || height <= 0 || !(roi.z > 0.f) || !(roi.w > 0.f))
        return roi;

    // Aspect ratio of one eye's whole image. Side-by-side and top-bottom come as full
    // (each eye keeps its pixels) or half (each eye squeezed); assume whichever is closer
    // to the target. Top-bottom-flip turns the eye, so its width runs along the height.
    const double ratio = static_cast<double>(width) / static_cast<double>(height);
    const auto closer = [target](double a, double b) {
        return std::abs(std::log(a / target)) <= std::abs(std::log(b / target)) ? a : b;
    };
    double eye = ratio;
    if (stereoMode == StereoMode::SBS_3D)
        eye = closer(ratio / 2.0, ratio);
    else if (stereoMode == StereoMode::TB_3D)
        eye = closer(ratio * 2.0, ratio);
    else if (stereoMode == StereoMode::TBF_3D)
        eye = 2.0 / ratio;

    // The ROI is applied per eye, before the stereo split, so it scales the eye's image.
    const double shown = eye * roi.z / roi.w;
    if (std::abs(shown / target - 1.0) < 1e-3)
        return roi;
    glm::vec4 r = roi;
    if (shown > target) { // too wide: crop the sides
        r.z = static_cast<float>(roi.z * target / shown);
        r.x += (roi.z - r.z) * 0.5f;
    } else {              // too tall: crop top and bottom
        r.w = static_cast<float>(roi.w * shown / target);
        r.y += (roi.w - r.w) * 0.5f;
    }
    return r;
}

BaseLayer::FisheyeCrop BaseLayer::fisheyeCrop() const {
    const std::lock_guard<std::mutex> lock(m_valuesMutex);
    return m_fisheyeCrop;
}

void BaseLayer::setFisheyeCrop(const FisheyeCrop &c) {
    {
        const std::lock_guard<std::mutex> lock(m_valuesMutex);
        if (c.enabled == m_fisheyeCrop.enabled && c.fov == m_fisheyeCrop.fov
            && c.orientation == m_fisheyeCrop.orientation && c.crop == m_fisheyeCrop.crop)
            return;
        m_fisheyeCrop = c;
    }
    setNeedSync();
}

BaseLayer::Placement BaseLayer::placement() const {
    const std::lock_guard<std::mutex> lock(m_valuesMutex);
    Placement p;
    p.gridMode = renderData.gridMode;
    p.rotate = renderData.rotate;
    p.roiEnabled = renderData.roiEnabled;
    p.roi = renderData.roi;
    p.fisheyeCrop = m_fisheyeCrop;
    p.azimuth = planeData.azimuth;
    p.elevation = planeData.elevation;
    p.roll = planeData.roll;
    p.distance = planeData.distance;
    p.horizontal = planeData.horizontal;
    p.vertical = planeData.vertical;
    p.circular = planeData.circular;
    p.circularModeInitialized = planeData.circularModeInitialized;
    p.centreDegrees = planeData.centreDegrees;
    p.widthDegrees = planeData.widthDegrees;
    p.aspectRatioConsideration = planeData.aspectRatioConsideration;
    p.size = planeData.specifiedSize;
    return p;
}

void BaseLayer::setPlacement(const Placement &p) {
    {
        const std::lock_guard<std::mutex> lock(m_valuesMutex);
        renderData.rotate = p.rotate;
        renderData.roiEnabled = p.roiEnabled;
        renderData.roi = p.roi;
        m_fisheyeCrop = p.fisheyeCrop;
        planeData.azimuth = p.azimuth;
        planeData.elevation = p.elevation;
        planeData.roll = p.roll;
        planeData.distance = p.distance;
        planeData.horizontal = p.horizontal;
        planeData.vertical = p.vertical;
        planeData.circular = p.circular;
        planeData.circularModeInitialized = p.circularModeInitialized;
        planeData.centreDegrees = p.centreDegrees;
        planeData.widthDegrees = p.widthDegrees;
        planeData.specifiedSize = p.size;
        planeData.aspectRatioConsideration = p.aspectRatioConsideration;
        renderData.gridMode = p.gridMode;
    }
    // Apply and Undo run on the GUI thread. setPlaneSize() can build an OpenGL
    // mesh for a duplicate here, so leave that to the renderer instead.
    setNeedSync();
}

bool BaseLayer::fisheyeCropActive() const {
    return m_fisheyeCrop.enabled && renderData.gridMode == GridMode::Dome;
}

glm::mat4 BaseLayer::fisheyeCropRotation() const {
    return fisheyeCropRotation(fisheyeCrop());
}

glm::mat4 BaseLayer::fisheyeCropRotation(const FisheyeCrop &c) {
    // As an SGCT FisheyeProjection orientation: yaw about the zenith, then pitch, then roll.
    // The crop mesh, like the dome mesh, has the zenith up and the front at the bottom of
    // its texture, which is also how SGCT's fisheye sees a zero orientation.
    const glm::vec3 &o = c.orientation; // yaw, pitch, roll
    glm::mat4 m(1.f);
    m = glm::rotate(m, glm::radians(-o.x), glm::vec3(0.f, 1.f, 0.f));
    m = glm::rotate(m, glm::radians(o.y), glm::vec3(1.f, 0.f, 0.f));
    m = glm::rotate(m, glm::radians(-o.z), glm::vec3(0.f, 0.f, 1.f));
    return m;
}

glm::vec4 BaseLayer::fisheyeCropRoi() const {
    return fisheyeCropRoi(fisheyeCrop(), renderFlipY());
}

glm::vec4 BaseLayer::fisheyeCropRoi(const FisheyeCrop &c, bool flipY) {
    // The crop mesh spreads FisheyeCropMeshFov over its texture, the fisheye spreads fov:
    // fisheye coordinate = 0.5 + (mesh coordinate - 0.5) * k. The video is the crop
    // rectangle of the fisheye, so video = (fisheye - start) / (end - start).
    const float k = FisheyeCropMeshFov / std::max(c.fov, 1.f);
    const float x0 = c.crop.x, x1 = 1.f - c.crop.y;
    const float y0 = c.crop.z, y1 = 1.f - c.crop.w;
    const float w = k / std::max(x1 - x0, 1e-6f);
    const float h = k / std::max(y1 - y0, 1e-6f);
    const float x = (0.5f - 0.5f * k - x0) / std::max(x1 - x0, 1e-6f);
    const float y = (0.5f - 0.5f * k - y0) / std::max(y1 - y0, 1e-6f);
    // The shaders flip the mesh coordinate before the ROI when flipY is set, so express the
    // vertical mapping for the flipped coordinate: v = 1 - (y + (1 - f) * h) = f * h + (1 - h - y).
    return flipY ? glm::vec4(x, 1.f - h - y, w, h) : glm::vec4(x, y, w, h);
}

glm::vec4 BaseLayer::renderRoi() const {
    if (fisheyeCropActive())
        return fisheyeCropRoi();
    glm::vec4 roi(0.f, 0.f, 1.f, 1.f);
    {
        const std::lock_guard<std::mutex> lock(m_valuesMutex);
        if (renderData.roiEnabled)
            roi = renderData.roi;
    }
    if (!autoAspectRoiEnabled(isMaster()))
        return roi;
    return aspectCorrectedRoi(roi, width(), height(), gridMode(), renderStereoMode());
}

double BaseLayer::planeAzimuth() const {
    return planeData.azimuth;
}

void BaseLayer::setPlaneAzimuth(double pA) {
    planeData.azimuth = pA;
    setNeedSync();
}

double BaseLayer::planeElevation() const {
    return planeData.elevation;
}

void BaseLayer::setPlaneElevation(double pE) {
    planeData.elevation = pE;
    setNeedSync();
}

double BaseLayer::planeRoll() const {
    return planeData.roll;
}

void BaseLayer::setPlaneRoll(double pR) {
    planeData.roll = pR;
    setNeedSync();
}

double BaseLayer::planeDistance() const {
    return planeData.distance;
}

void BaseLayer::setPlaneDistance(double pD) {
    planeData.distance = pD;
    setNeedSync();
}

bool BaseLayer::planeCircular() const { return planeData.circular; }
void BaseLayer::setPlaneCircular(bool enabled) {
    planeData.circular = enabled;
    planeData.circularModeInitialized = true;
    setNeedSync();
}
double BaseLayer::planeCentreDegrees() const { return planeData.centreDegrees; }
void BaseLayer::setPlaneCentreDegrees(double degrees) {
    if (std::isfinite(degrees)) { planeData.centreDegrees = degrees; setNeedSync(); }
}
double BaseLayer::planeWidthFromHeightCm() const {
    double width = this->width(), height = this->height();
    if (renderData.roiEnabled) {
        width *= renderData.roi.z;
        height *= renderData.roi.w;
    }
    if (width <= 0.0 || height <= 0.0) return 0.0;
    double ratio = width / height;
    const int stereo = renderStereoMode();
    if (stereo == 1 && ratio >= 2.0) ratio *= 0.5;
    else if (stereo == 2 && height / width >= 1.0) ratio *= 2.0;
    else if (stereo == 3) ratio = 2.0 * height / width;
    return planeData.specifiedSize.y * ratio;
}
double BaseLayer::planeWidthDegrees() const {
    if (circularPlaneActive() && planeData.aspectRatioConsideration == 1) {
        const double width = planeWidthFromHeightCm();
        if (width > 0.0) return width * 360.0 / circularMapping().widthCm;
    }
    return planeData.widthDegrees;
}
void BaseLayer::setPlaneWidthDegrees(double degrees) {
    if (std::isfinite(degrees) && degrees > 0.0 && degrees <= 360.0) {
        planeData.widthDegrees = degrees; setNeedSync();
    }
}
cplay::circular::Mapping BaseLayer::circularMapping() const {
    if (isMaster()) return {GridSettings::circularEnabled(), GridSettings::circularSurfaceWidthCM(),
        GridSettings::circularSeamDegrees(), GridSettings::circularClockwise()};
    const auto &v = SyncHelper::instance().variables;
    return {v.circularEnabled, v.circularSurfaceWidthCM, v.circularSeamDegrees, v.circularClockwise};
}
bool BaseLayer::circularPlaneActive() const {
    return gridMode() == GridMode::Plane && planeData.circular && circularMapping().valid();
}
double BaseLayer::planeHorizontalForRendering(bool animated) const {
    if (!circularPlaneActive()) return animated ? renderPlaneHorizontal() : planeHorizontal();
    const auto mapping = circularMapping();
    double x = mapping.direction() * (std::fmod(planeData.centreDegrees, 360.0)
        - std::fmod(mapping.seamDegrees, 360.0)) * mapping.widthCm / 360.0 - mapping.widthCm / 2.0;
    if (animated && m_animActive) {
        // Pose horizontal offsets are degrees in circular mode; generic Move remains
        // layer-relative. Keep the stored angle unwrapped throughout interpolation.
        x += mapping.direction() * m_animState.planePosOffset.x * mapping.widthCm / 360.0;
        x += m_animState.move.x * mapping.widthCm * planeWidthDegrees() / 360.0;
    }
    return mapping.wrapCm(x);
}
glm::mat4 BaseLayer::circularPlaneModel(bool animated) const {
    glm::mat4 model = glm::translate(glm::mat4(1.f), glm::vec3(
        planeHorizontalForRendering(animated) / 100.0,
        (animated ? renderPlaneVertical() : planeVertical()) / 100.0,
        -(animated ? renderPlaneDistance() : planeDistance()) / 100.0));
    model = glm::rotate(model, glm::radians(float(animated ? renderPlaneAzimuth() : planeAzimuth())), glm::vec3(0, -1, 0));
    model = glm::rotate(model, glm::radians(float(animated ? renderPlaneElevation() : planeElevation())), glm::vec3(1, 0, 0));
    model = glm::rotate(model, glm::radians(float(animated ? renderPlaneRoll() : planeRoll())), glm::vec3(0, 0, 1));
    if (animated && m_animActive) model = glm::scale(model, glm::vec3(m_animState.scale, m_animState.scale, 1.f));
    return model;
}

double BaseLayer::planeHorizontal() const {
    return planeData.horizontal;
}

void BaseLayer::setPlaneHorizontal(double pH) {
    planeData.horizontal = pH;
    setNeedSync();
}

double BaseLayer::planeVertical() const {
    return planeData.vertical;
}

void BaseLayer::setPlaneVertical(double pV) {
    planeData.vertical = pV;
    setNeedSync();
}

double BaseLayer::planeWidth() const {
    return planeData.specifiedSize.x;
}

void BaseLayer::setPlaneWidth(double pW) {
    planeData.specifiedSize.x = static_cast<float>(pW);
    if (!isMaster() && gridMode() == GridMode::Plane) {
        updatePlane();
    }
    setNeedSync();
}

double BaseLayer::planeHeight() const {
    return planeData.specifiedSize.y;
}

void BaseLayer::setPlaneHeight(double pH) {
    planeData.specifiedSize.y = static_cast<float>(pH);
    if (!isMaster() && gridMode() == GridMode::Plane) {
        updatePlane();
    }
    setNeedSync();
}

uint8_t BaseLayer::planeAspectRatio() const {
    return planeData.aspectRatioConsideration;
}

void BaseLayer::setPlaneAspectRatio(uint8_t parc) {
    planeData.aspectRatioConsideration = parc;
    if (!isMaster() && gridMode() == GridMode::Plane) {
        updatePlane();
    }
    setNeedSync();
}

void BaseLayer::setPlaneSize(glm::vec2 pS, uint8_t parc) {
    {
        const std::lock_guard<std::mutex> lock(m_valuesMutex);
        planeData.specifiedSize = pS;
        planeData.aspectRatioConsideration = parc;
    }
    if (!isMaster() && gridMode() == GridMode::Plane) {
        updatePlane();
    }
    setNeedSync();
}

void BaseLayer::drawPlane() const {
    // Shared mapping changes can resize an existing circular mesh on either master or node.
    if (planeData.circular) const_cast<BaseLayer*>(this)->updatePlane();
    if (planeData.mesh) {
        planeData.mesh->draw();
    }
}

cplay::anim::LayerAnimState BaseLayer::animState() const {
    const std::lock_guard<std::mutex> lock(m_valuesMutex);
    return m_animState;
}

bool BaseLayer::animActive() const {
    return m_animActive;
}

void BaseLayer::setAnimState(const cplay::anim::LayerAnimState &state) {
    {
        const std::lock_guard<std::mutex> lock(m_valuesMutex);
        m_animState = state;
        m_animActive = !state.isIdentity();
    }
    // Animation state must reach cells that are temporarily hidden by a fallback.
    for (const auto& sublayer : getSubLayers()) {
        if (sublayer)
            sublayer->setAnimState(state);
    }
}

void BaseLayer::clearAnimState() {
    setAnimState(cplay::anim::LayerAnimState());
}

cplay::anim::PostEffects BaseLayer::postEffects() const {
    const std::lock_guard<std::mutex> lock(m_valuesMutex);
    return m_postEffects;
}

void BaseLayer::setPostEffects(const cplay::anim::PostEffects &fx) {
    {
        const std::lock_guard<std::mutex> lock(m_valuesMutex);
        m_postEffects = fx;
    }
    setNeedSync();
}

void BaseLayer::beginPoseEdit() {
    if (m_poseEditing || !m_animActive)
        return;
    const glm::vec3 a = m_animState.planeAngleOffset;
    const glm::vec3 p = m_animState.planePosOffset;
    if (a == glm::vec3(0.f) && p == glm::vec3(0.f))
        return;
    m_poseEditing = true;
    m_poseEditAngles = glm::dvec3(planeData.azimuth, planeData.elevation, planeData.roll);
    m_poseEditPos = glm::dvec3(planeData.circular ? planeData.centreDegrees : planeData.horizontal, planeData.vertical, planeData.distance);
    // Drag tools work on the saved values, so show the animated pose through them meanwhile.
    setPlaneAzimuth(m_poseEditAngles.x + a.x);
    setPlaneElevation(m_poseEditAngles.y + a.y);
    setPlaneRoll(m_poseEditAngles.z + a.z);
    if (planeData.circular) setPlaneCentreDegrees(m_poseEditPos.x + p.x);
    else setPlaneHorizontal(m_poseEditPos.x + p.x);
    setPlaneVertical(m_poseEditPos.y + p.y);
    setPlaneDistance(m_poseEditPos.z + p.z);
    cplay::anim::LayerAnimState s = m_animState;
    s.planeAngleOffset = glm::vec3(0.f);
    s.planePosOffset = glm::vec3(0.f);
    setAnimState(s);
}

void BaseLayer::endPoseEdit() {
    if (!m_poseEditing)
        return;
    m_poseEditing = false;
    cplay::anim::LayerAnimState s = m_animState;
    s.planeAngleOffset = glm::vec3(glm::dvec3(planeData.azimuth, planeData.elevation, planeData.roll) - m_poseEditAngles);
    s.planePosOffset = glm::vec3(glm::dvec3(planeData.circular ? planeData.centreDegrees : planeData.horizontal, planeData.vertical, planeData.distance) - m_poseEditPos);
    setPlaneAzimuth(m_poseEditAngles.x);
    setPlaneElevation(m_poseEditAngles.y);
    setPlaneRoll(m_poseEditAngles.z);
    if (planeData.circular) setPlaneCentreDegrees(m_poseEditPos.x);
    else setPlaneHorizontal(m_poseEditPos.x);
    setPlaneVertical(m_poseEditPos.y);
    setPlaneDistance(m_poseEditPos.z);
    setAnimState(s);
}

float BaseLayer::renderAlpha() const {
    const float alpha = renderData.alpha * m_parentAlpha;
    return m_animActive ? alpha * m_animState.alphaMul : alpha;
}

glm::vec3 BaseLayer::renderRotate() const {
    if (!m_animActive)
        return renderData.rotate;
    // Layer-relative movement turns into yaw/pitch on dome and sphere surfaces.
    return renderData.rotate + m_animState.rotateOffset
        + glm::vec3(m_animState.move.y * 45.f, -m_animState.move.x * 90.f, m_animState.spin);
}

glm::vec3 BaseLayer::renderTranslate() const {
    return m_animActive ? renderData.translate + m_animState.translateOffset : renderData.translate;
}

double BaseLayer::renderPlaneAzimuth() const {
    return m_animActive ? planeData.azimuth + m_animState.planeAngleOffset.x : planeData.azimuth;
}

double BaseLayer::renderPlaneElevation() const {
    return m_animActive ? planeData.elevation + m_animState.planeAngleOffset.y : planeData.elevation;
}

double BaseLayer::renderPlaneRoll() const {
    return m_animActive ? planeData.roll + m_animState.planeAngleOffset.z + m_animState.spin : planeData.roll;
}

double BaseLayer::renderPlaneDistance() const {
    return m_animActive ? planeData.distance + m_animState.planePosOffset.z : planeData.distance;
}

double BaseLayer::renderPlaneHorizontal() const {
    if (!m_animActive)
        return planeData.horizontal;
    const double w = planeData.actualSize.x > 0.f ? planeData.actualSize.x : planeData.specifiedSize.x;
    return planeData.horizontal + m_animState.planePosOffset.x + m_animState.move.x * w;
}

double BaseLayer::renderPlaneVertical() const {
    if (!m_animActive)
        return planeData.vertical;
    const double h = planeData.actualSize.y > 0.f ? planeData.actualSize.y : planeData.specifiedSize.y;
    return planeData.vertical + m_animState.planePosOffset.y + m_animState.move.y * h;
}

float BaseLayer::renderAspectRatio() const {
    const int w = width();
    const int h = height();
    if (w <= 0 || h <= 0)
        return 1.f;
    float aspect = static_cast<float>(w) / static_cast<float>(h);
    if (renderData.roiEnabled && renderData.roi.w > 0.f)
        aspect *= renderData.roi.z / renderData.roi.w;
    return aspect;
}

bool BaseLayer::hasPlane() const {
    return planeData.mesh != nullptr;
}

std::optional<glm::vec2> BaseLayer::computedPlaneSize() const {
    if (masterPlaceholderEnabled() && gridMode() == GridMode::Plane
        && textureDivisionMode() == TextureSubdivision::Division
        && textureDivisionMergeColumns() > 0 && textureDivisionMergeRows() > 0
        && m_subdivision->hasSubLayers()) {
        int sourceWidth = 1280, sourceHeight = 256;
        masterPlaceholderSize(sourceWidth, sourceHeight);
        const auto cells = m_subdivision->subLayers();
        // Cells keep the source ROI and plane size even when their texture is only
        // available on a node. Use those properties without modifying synced geometry.
        const auto size = cells.empty() ? std::nullopt
                                        : cells.front()->computedPlaneSizeForTexture(sourceWidth, sourceHeight, stereoMode());
        if (size)
            return *size * glm::vec2(textureDivisionMergeColumns(), textureDivisionMergeRows());
    }
    return computedPlaneSizeForTexture(this->width(), this->height(), renderStereoMode());
}

std::optional<glm::vec2> BaseLayer::computedPlaneSizeForTexture(int textureWidth, int textureHeight, int sm) const {
    if (textureWidth <= 0 || textureHeight <= 0)
        return std::nullopt;

    const bool circular = circularPlaneActive();
    if ((!circular && planeData.specifiedSize.x <= 0)
        || (planeData.specifiedSize.y <= 0 && (!circular || planeData.aspectRatioConsideration != 2)))
        return std::nullopt;

    glm::vec2 calculatedPlaneSize = planeData.specifiedSize;
    if (circular) calculatedPlaneSize.x = float(circularMapping().widthCm * planeWidthDegrees() / 360.0);

    if (planeData.aspectRatioConsideration == 1)
        calculatedPlaneSize.x = calculatedPlaneSize.y * planeSizeRatio(textureWidth, textureHeight, sm, true);
    else if (planeData.aspectRatioConsideration == 2)
        calculatedPlaneSize.y = calculatedPlaneSize.x * planeSizeRatio(textureWidth, textureHeight, sm, false);
    return calculatedPlaneSize;
}

float BaseLayer::planeSourceAspect() const {
    const int w = width(), h = height();
    return w > 0 && h > 0 ? planeSizeRatio(w, h, renderStereoMode(), true) : 0.f;
}

float BaseLayer::planeSizeRatio(int textureWidth, int textureHeight, int sm, bool fromHeight) const {
    float width = float(textureWidth);
    float height = float(textureHeight);
    if (renderData.roiEnabled) {
        width *= renderData.roi.z;
        height *= renderData.roi.w;
    }

    float ratioMultiplier = 1.0f;
    if (sm == 1) { // Side-by-side
        //Check if we would should do FullSBS or HalfSBS based on aspect ratio
        if (width / height >= 2.f) {
            ratioMultiplier = 0.5f;
        }
    }
    else if (sm == 2) { // Top-bottom
        //Check if we would should do FullTP or HalfTP based on aspect ratio
        if (height / width >= 1.f) {
            ratioMultiplier = 2.0f;
        }
    }
    else if (sm == 3) { // Top-bottom-flip
        ratioMultiplier = 2.0f;
    }

    const bool useWidthOverHeight = fromHeight != (sm == 3);
    return (useWidthOverHeight ? width / height : height / width) * ratioMultiplier;
}

void BaseLayer::releaseGraphics() {
    planeData.mesh.reset();
}

void BaseLayer::updatePlane() {
    const std::optional<glm::vec2> size = computedPlaneSize();
    if (!size)
        return;
    const glm::vec2 calculatedPlaneSize = *size;

    // Re-create plane if it isn't correct size
    if (planeData.mesh == nullptr || calculatedPlaneSize.x != planeData.actualSize.x || calculatedPlaneSize.y != planeData.actualSize.y) {
        planeData.actualSize = calculatedPlaneSize;
        planeData.mesh = std::make_unique<PlaneGrid>(calculatedPlaneSize.x / 100.f, calculatedPlaneSize.y / 100.f);
        setNeedSync();
    }
}

void BaseLayer::setIsMaster(bool value) {
    m_isMaster = value;
}

void BaseLayer::setIdentifier(uint32_t id) {
    m_identifier = id;
}

void BaseLayer::updateIdentifierBasedOnCount() {
    m_identifier = m_id_gen++;
}

void BaseLayer::setNeedSync() {
#ifdef NETWORK_SYNC_SETTINGS
    m_syncRequest.request(PresentationSettings::networkSyncIterations());
#else
    m_syncRequest.request(1);
#endif
}

bool BaseLayer::ndiOutputSupported() {
#ifdef NDI_SUPPORT
    return NdiSender::isSupported();
#else
    return false;
#endif
}

bool BaseLayer::ndiOutputEnabled() const {
    return m_ndiOutputEnabled;
}

void BaseLayer::setNdiOutputEnabled(bool enabled) {
    if (enabled == m_ndiOutputEnabled)
        return;

    if (enabled && m_nodeStreamOutputEnabled) {
        // Both NDI output and node streaming encode the layer texture on the master,
        // so they cannot be active at the same time.
        setNodeStreamOutputEnabled(false);
    }

    m_ndiOutputEnabled = enabled;

    if (m_ndiOutputEnabled) {
        if (m_ndiSenderName.empty()) {
            m_ndiSenderName = generateNdiSenderName();
        }
    }
    else {
        m_ndiSenderName = std::string();
    }

#ifdef NDI_SUPPORT
    if (m_ndiSender) {
        // The sender is stopped here, but the OpenGL resources can only be
        // released from the render thread. updateNdiOutput() does that.
        m_ndiSender->stop();
    }
#endif
}

std::string BaseLayer::ndiSenderName() const {
    return m_ndiSenderName;
}

void BaseLayer::setNdiSenderName(std::string name) {
    if (!m_ndiSenderName.change(std::move(name)))
        return;

#ifdef NDI_SUPPORT
    // Force the sender to be re-created under the new name.
    if (m_ndiSender) {
        m_ndiSender->stop();
    }
#endif
}

std::string BaseLayer::generateNdiSenderName() const {
    std::string name = "C-Play Layer " + std::to_string(m_identifier);
    if (const std::string title = m_title; !title.empty()) {
        name += " - " + title;
    }
    return name;
}

bool BaseLayer::ndiOutputIsSending() const {
#ifdef NDI_SUPPORT
    return m_ndiSender && m_ndiSender->isSending();
#else
    return false;
#endif
}

void BaseLayer::updateNdiOutput() {
#ifdef NDI_SUPPORT
    if (!isMaster())
        return;

    if (!m_ndiOutputEnabled) {
        // Release the sender while we still have a current context.
        if (m_ndiSender) {
            m_ndiSender->cleanupGL();
            m_ndiSender.reset();
        }
        return;
    }

    if (!NdiSender::isSupported())
        return;

    if (!hasTexture() || textureId() == 0 || width() <= 0 || height() <= 0)
        return;

    if (!m_ndiSender) {
        m_ndiSender = std::make_unique<NdiSender>();
    }

    if (!m_ndiSender->isEnabled()) {
        if (m_ndiSenderName.empty()) {
            m_ndiSenderName = generateNdiSenderName();
        }
        m_ndiSender->setSource(NdiSender::sourceFromLayer(this));
        if (!m_ndiSender->start(m_ndiSenderName.get()))
            return;
    }

    m_ndiSender->captureAndSend();
#endif
}

void BaseLayer::cleanupNdiOutput() {
#ifdef NDI_SUPPORT
    if (m_ndiSender) {
        m_ndiSender->cleanupGL();
        m_ndiSender.reset();
    }
#endif
}

#ifdef NODE_STREAM_SUPPORT
namespace {

struct NodeStreamSettings {
    std::string baseGroup = nodestream::kDefaultGroup;
    int basePort = nodestream::kDefaultPort;
    std::string interfaceAddress;
    int ttl = 1;
    int maxDatagram = 1472;
    int rateMbps = 0;
    bool lz4 = true;
    bool deltaFrames = true;
    int keyframeIntervalMs = 500;
    int frameLockedWaitMs = 2;
    int latencyGuardMs = 1;
    bool allowPartialFrames = false;
    bool loopback = true;
    bool preferNdi = false;
};

std::mutex g_nodeStreamSettingsMutex;
NodeStreamSettings g_nodeStreamSettings;

NodeStreamSettings nodeStreamSettings() {
    std::lock_guard<std::mutex> lock(g_nodeStreamSettingsMutex);
    return g_nodeStreamSettings;
}

// Spreads the layers over consecutive groups so that the nodes only receive the streams they show.
std::string groupForLayer(const std::string &baseGroup, uint32_t identifier) {
    unsigned int a, b, c, d;
    if (std::sscanf(baseGroup.c_str(), "%u.%u.%u.%u", &a, &b, &c, &d) != 4 || a > 255 || b > 255 || c > 255 || d > 255)
        return baseGroup;
    d = 1 + ((d + 253 + identifier % 254) % 254);
    return std::to_string(a) + "." + std::to_string(b) + "." + std::to_string(c) + "." + std::to_string(d);
}

std::string masterInterfaceAddress() {
    static const std::string address = [] {
        const std::string resolved = NodeStreamSocket::resolveIPv4(sgct::ClusterManager::instance().serverAddress());
        return NodeStreamSocket::isLoopbackAddress(resolved) ? std::string() : resolved;
    }();
    return address;
}

} // namespace
#endif

bool BaseLayer::nodeStreamOutputSupported() {
#ifdef NODE_STREAM_SUPPORT
    return true;
#else
    return false;
#endif
}

void BaseLayer::applyNodeStreamSettings() {
#if defined(NODE_STREAM_SUPPORT) && defined(NETWORK_SYNC_SETTINGS)
    NodeStreamSettings settings;
    settings.baseGroup = StreamSettings::nodeStreamBaseGroup().trimmed().toStdString();
    if (settings.baseGroup.empty())
        settings.baseGroup = nodestream::kDefaultGroup;
    settings.basePort = StreamSettings::nodeStreamBasePort();
    settings.interfaceAddress = StreamSettings::nodeStreamInterface().trimmed().toStdString();
    settings.ttl = StreamSettings::nodeStreamTTL();
    settings.maxDatagram = StreamSettings::nodeStreamMaxDatagram();
    settings.rateMbps = StreamSettings::nodeStreamRateMbps();
    settings.lz4 = StreamSettings::nodeStreamCompressLz4();
    settings.deltaFrames = StreamSettings::nodeStreamDeltaFrames();
    settings.keyframeIntervalMs = StreamSettings::nodeStreamKeyframeIntervalMs();
    settings.frameLockedWaitMs = StreamSettings::nodeStreamFrameLockedWaitMs();
    settings.latencyGuardMs = StreamSettings::nodeStreamLatencyGuardMs();
    settings.allowPartialFrames = StreamSettings::nodeStreamAllowPartialFrames();
    settings.loopback = StreamSettings::nodeStreamLoopback();
    settings.preferNdi = StreamSettings::nodeStreamPreferNdi();
    std::lock_guard<std::mutex> lock(g_nodeStreamSettingsMutex);
    g_nodeStreamSettings = settings;
#endif
}

bool BaseLayer::nodeStreamOutputEnabled() const {
    return m_nodeStreamOutputEnabled;
}

void BaseLayer::setNodeStreamOutputEnabled(bool enabled) {
    if (!nodeStreamOutputSupported() || enabled == m_nodeStreamOutputEnabled)
        return;

    if (enabled && m_ndiOutputEnabled) {
        // Both NDI output and node streaming encode the layer texture on the master,
        // so they cannot be active at the same time.
        setNdiOutputEnabled(false);
    }

    m_nodeStreamOutputEnabled = enabled;
    // The nodes replace their layer with (or back from) a NodeStreamLayer.
    setNeedSync();
}

int BaseLayer::nodeStreamFormat() const {
    return m_nodeStreamFormat;
}

void BaseLayer::setNodeStreamFormat(int format) {
    m_nodeStreamFormat = std::clamp(format, 0, 3);
}

int BaseLayer::nodeStreamSyncMode() const {
    return m_nodeStreamSyncMode;
}

void BaseLayer::setNodeStreamSyncMode(int mode) {
    mode = std::clamp(mode, 0, 1);
    if (mode == m_nodeStreamSyncMode)
        return;
    m_nodeStreamSyncMode = mode;
    if (m_nodeStreamOutputEnabled)
        setNeedSync();
}

std::string BaseLayer::nodeStreamGroup() const {
    std::lock_guard<std::mutex> lock(m_nodeStreamMutex);
    return m_nodeStreamGroup;
}

void BaseLayer::setNodeStreamGroup(std::string group) {
    {
        std::lock_guard<std::mutex> lock(m_nodeStreamMutex);
        if (group == m_nodeStreamGroup)
            return;
        m_nodeStreamGroup = group;
    }
    if (m_nodeStreamOutputEnabled)
        setNeedSync();
}

int BaseLayer::nodeStreamPort() const {
    return m_nodeStreamPort;
}

void BaseLayer::setNodeStreamPort(int port) {
    port = std::clamp(port, 0, 65535);
    if (port == m_nodeStreamPort)
        return;
    m_nodeStreamPort = port;
    if (m_nodeStreamOutputEnabled)
        setNeedSync();
}

int BaseLayer::nodeStreamMaxFps() const {
    return m_nodeStreamMaxFps;
}

void BaseLayer::setNodeStreamMaxFps(int fps) {
    m_nodeStreamMaxFps = std::max(fps, 0);
}

int BaseLayer::nodeStreamUseNdi() const {
    return m_nodeStreamUseNdi;
}

void BaseLayer::setNodeStreamUseNdi(int value) {
    value = std::clamp(value, -1, 1);
    if (value == m_nodeStreamUseNdi)
        return;
    m_nodeStreamUseNdi = value;
    // The nodes may have to swap between a NodeStreamLayer and an NdiLayer.
    if (m_nodeStreamOutputEnabled)
        setNeedSync();
}

bool BaseLayer::nodeStreamUseNdiEffective() const {
#ifdef NODE_STREAM_SUPPORT
    if (!m_nodeStreamOutputEnabled)
        return false;
    const bool useNdi = m_nodeStreamUseNdi >= 0 ? m_nodeStreamUseNdi == 1 : nodeStreamSettings().preferNdi;
    if (!useNdi)
        return false;
#if defined(NDI_SUPPORT) && defined(NDI_LAYER)
    return NdiSender::isSupported();
#else
    return false;
#endif
#else
    return false;
#endif
}

std::string BaseLayer::nodeStreamNdiSenderName() const {
    return generateNdiSenderName();
}

bool BaseLayer::nodeStreamPreferNdi() {
#ifdef NODE_STREAM_SUPPORT
    return nodeStreamSettings().preferNdi;
#else
    return false;
#endif
}

void BaseLayer::markNodeStreamLayerForResync() {
    if (m_nodeStreamOutputEnabled)
        setNeedSync();
}

std::string BaseLayer::nodeStreamEffectiveGroup() const {
#ifdef NODE_STREAM_SUPPORT
    const std::string group = nodeStreamGroup();
    if (!group.empty())
        return group;
    return groupForLayer(nodeStreamSettings().baseGroup, m_identifier);
#else
    return std::string();
#endif
}

int BaseLayer::nodeStreamEffectivePort() const {
#ifdef NODE_STREAM_SUPPORT
    const int port = m_nodeStreamPort;
    return port > 0 ? port : nodeStreamSettings().basePort;
#else
    return 0;
#endif
}

bool BaseLayer::nodeStreamOutputIsSending() const {
#ifdef NODE_STREAM_SUPPORT
    std::lock_guard<std::mutex> lock(m_nodeStreamMutex);
    if (m_nodeStreamSender && m_nodeStreamSender->isSending())
        return true;
    return m_nodeStreamNdiSender && m_nodeStreamNdiSender->isSending();
#else
    return false;
#endif
}

void BaseLayer::updateNodeStreamOutput(bool preloadAll) {
#ifdef NODE_STREAM_SUPPORT
    if (!isMaster())
        return;

    if (!nodeStreamOutputEnabled() || masterPlaceholderEnabled()) {
        cleanupNodeStreamOutput();
        return;
    }

    if (!hasTexture() || textureId() == 0 || width() <= 0 || height() <= 0)
        return;

    // A hidden layer that is preloaded prepares the stream without sending anything: the sender
    // (socket, thread, encoder, buffers) is set up here instead of on the fade-up frame, and the
    // nodes get the format and size in the sync data, so they join the stream and allocate their
    // buffers and texture ahead (see NodeStreamLayer::update()). The first frame is sent at fade-up.
    bool prepareOnly = false;
    if (!shouldUpdate()) {
        if (!(shouldPreLoad() || preloadAll) || !ready())
            return;
        prepareOnly = true;
    }

    if (nodeStreamUseNdiEffective()) {
        // NDI mode: the nodes receive this layer with an automatically created NDI layer.
        // The UDP path is fully bypassed, and the plain NDI output sender is separate.
        if (m_nodeStreamSender) {
            m_nodeStreamSender->cleanupGL();
            std::lock_guard<std::mutex> lock(m_nodeStreamMutex);
            m_nodeStreamSender.reset();
        }

        const std::string name = nodeStreamNdiSenderName();
        if (!m_nodeStreamNdiSender || m_nodeStreamNdiStartedName != name) {
            if (m_nodeStreamNdiSender) {
                m_nodeStreamNdiSender->cleanupGL();
            }
            auto sender = std::make_unique<NdiSender>();
            sender->setSource(NdiSender::sourceFromLayer(this));
            if (!sender->start(name)) {
                std::lock_guard<std::mutex> lock(m_nodeStreamMutex);
                m_nodeStreamNdiSender.reset();
                m_nodeStreamNdiStartedName.clear();
                m_nodeStreamNdiSyncedName.clear();
                return;
            }
            std::lock_guard<std::mutex> lock(m_nodeStreamMutex);
            m_nodeStreamNdiSender = std::move(sender);
            m_nodeStreamNdiStartedName = name;
            m_nodeStreamNdiSyncedName.clear();
        }

        // Only the render thread replaces the sender, so it can be used without the lock here.
        // A hidden preloaded layer only creates the NDI sender: the source is advertised and its
        // name synced, so the nodes discover it and connect their receiver ahead of the fade-up
        // (NDI discovery of a new source takes seconds), while no frame is sent.
        if (prepareOnly) {
            if (m_nodeStreamNdiSender->prepare())
                sgct::Log::Info(std::format("Node stream: NDI source \"{}\" of layer {} advertised while hidden",
                                            m_nodeStreamNdiSender->ndiName(), identifier()));
        } else {
            m_nodeStreamNdiSender->captureAndSend();
        }

        // The full NDI name (including the machine name) is only known once the sender
        // was created lazily. Re-sync the layer once it appears or changes, so the nodes
        // address the exact discoverable name.
        const std::string ndiName = m_nodeStreamNdiSender->ndiName();
        if (!ndiName.empty() && ndiName != m_nodeStreamNdiSyncedName) {
            std::lock_guard<std::mutex> lock(m_nodeStreamMutex);
            m_nodeStreamNdiSyncedName = ndiName;
            setNeedSync();
        }
        return;
    }

    // UDP multicast mode: release the NDI sender, if any.
    if (m_nodeStreamNdiSender) {
        m_nodeStreamNdiSender->cleanupGL();
        std::lock_guard<std::mutex> lock(m_nodeStreamMutex);
        m_nodeStreamNdiSender.reset();
        m_nodeStreamNdiStartedName.clear();
        m_nodeStreamNdiSyncedName.clear();
    }

    if (!m_nodeStreamSender) {
        auto sender = std::make_unique<NodeStreamSender>();
        sender->setSource(NodeStreamSender::sourceFromLayer(this));
        std::lock_guard<std::mutex> lock(m_nodeStreamMutex);
        m_nodeStreamSender = std::move(sender);
    }

    const NodeStreamSettings settings = nodeStreamSettings();
    NodeStreamConfig config;
    config.group = nodeStreamEffectiveGroup();
    config.port = static_cast<uint16_t>(nodeStreamEffectivePort());
    config.interfaceAddress = settings.interfaceAddress.empty() ? masterInterfaceAddress() : settings.interfaceAddress;
    config.ttl = settings.ttl;
    config.loopback = settings.loopback;
    config.maxDatagram = settings.maxDatagram;
    config.rateMbps = settings.rateMbps;
    config.lz4 = settings.lz4;
    config.deltaFrames = settings.deltaFrames;
    config.keyframeIntervalMs = settings.keyframeIntervalMs;
    config.format = static_cast<nodestream::Format>(m_nodeStreamFormat.load());
    config.maxFps = m_nodeStreamMaxFps;
    config.streamId = m_identifier;

    // Only the render thread replaces the sender, so it can be used without the lock here.
    if (prepareOnly) {
        if (m_nodeStreamSender->prepare(config, width(), height()))
            sgct::Log::Info(std::format("Node stream: prepared layer {} ({}x{}) while hidden", identifier(), width(), height()));
        return;
    }
    m_nodeStreamSender->captureAndSend(config);
#endif
}

bool BaseLayer::nodeStreamNeedsPreloadFrame() const {
#ifdef NODE_STREAM_SUPPORT
    return isMaster() && nodeStreamOutputEnabled() && !masterPlaceholderEnabled() && !shouldUpdate()
           && (!hasTexture() || textureId() == 0);
#else
    return false;
#endif
}

void BaseLayer::cleanupNodeStreamOutput() {
#ifdef NODE_STREAM_SUPPORT
    if (m_nodeStreamNdiSender) {
        m_nodeStreamNdiSender->cleanupGL();
        std::lock_guard<std::mutex> lock(m_nodeStreamMutex);
        m_nodeStreamNdiSender.reset();
        m_nodeStreamNdiStartedName.clear();
        m_nodeStreamNdiSyncedName.clear();
    }
    if (m_nodeStreamSender) {
        m_nodeStreamSender->cleanupGL();
        std::lock_guard<std::mutex> lock(m_nodeStreamMutex);
        m_nodeStreamSender.reset();
    }
#endif
}

bool BaseLayer::syncToNodes() const {
    return !existOnMasterOnly() || (nodeStreamOutputEnabled() && !masterPlaceholderEnabled());
}

bool BaseLayer::supportsNodeStreamAudio() const {
#ifdef NODE_STREAM_SUPPORT
    return m_type == VIDEO || m_type == YOUTUBE;
#else
    return false;
#endif
}

BaseLayer::NodePacket BaseLayer::nodePacket() const {
#ifdef NODE_STREAM_SUPPORT
    if (nodeStreamOutputEnabled() && !masterPlaceholderEnabled())
        return nodeStreamUseNdiEffective() ? NodePacket::Ndi : NodePacket::NodeStream;
#endif
    return NodePacket::Copy;
}

int BaseLayer::syncTypeForNodes(NodePacket kind) const {
#ifdef NODE_STREAM_SUPPORT
#if defined(NDI_LAYER)
    if (kind == NodePacket::Ndi)
        return static_cast<int>(NDI);
#endif
    if (kind == NodePacket::NodeStream)
        return static_cast<int>(NODESTREAM);
#endif
    return static_cast<int>(m_type);
}

#if defined(NODE_STREAM_SUPPORT) && defined(NDI_LAYER)
void BaseLayer::encodeBaseCoreForNdiNodes(std::vector<std::byte>& data) const {
    // Like encodeBaseCore(), but the filepath slot carries the full NDI source name,
    // which is what an NdiLayer addresses its receiver by. The received image is
    // always top-down, so the node copy never flips.
    sgct::serializeObject(data, m_hierachy);
    std::string ndiName;
    {
        std::lock_guard<std::mutex> lock(m_nodeStreamMutex);
        ndiName = m_nodeStreamNdiSyncedName;
    }
    if (ndiName.empty())
        ndiName = nodeStreamNdiSenderName();
    sgct::serializeObject(data, ndiName);
    const bool flipY = false;
    sgct::serializeObject(data, flipY);
    // The node receives the master's NDI stream, so the master always receives the source.
    const bool receiveOnNodesOnly = false;
    sgct::serializeObject(data, receiveOnNodesOnly);
}
#endif

void BaseLayer::encodeFullForNodes(std::vector<std::byte>& data, NodePacket kind) {
#ifdef NODE_STREAM_SUPPORT
#if defined(NDI_LAYER)
    if (kind == NodePacket::Ndi) {
        // Mirrors NdiLayer::decodeFull: the node creates an NdiLayer receiving this
        // layer as an NDI source. NdiLayer does not override decodeTypeCore, so the
        // type sections are written by NdiLayer::encodeNodeDefaultsForNodes().
        encodeBaseCoreForNdiNodes(data);
        encodeBaseAlways(data);
        encodeBaseProperties(data);
        NdiLayer::encodeNodeDefaultsForNodes(data, true);
        encodeNodeStreamAudio(data);
        return;
    }
#endif
    if (kind == NodePacket::NodeStream) {
        // Mirrors encodeFull with the NodeStreamLayer type sections.
        // The stream receiver never opens the master's video file or URL.
        encodeBaseCore(data, !supportsNodeStreamAudio());
        encodeBaseAlways(data);
        encodeBaseProperties(data);

        const std::string group = nodeStreamEffectiveGroup();
        const int port = nodeStreamEffectivePort();
        const NodeStreamSettings settings = nodeStreamSettings();
        const uint8_t syncMode = static_cast<uint8_t>(m_nodeStreamSyncMode.load());
        const int maxWaitMs = settings.frameLockedWaitMs;
        const uint32_t streamId = m_identifier;
        sgct::serializeObject(data, group);
        sgct::serializeObject(data, port);
        sgct::serializeObject(data, syncMode);
        sgct::serializeObject(data, maxWaitMs);
        sgct::serializeObject(data, streamId);
        sgct::serializeObject(data, settings.allowPartialFrames);

        encodeNodeStreamTypeAlways(data);
        encodeNodeStreamAudio(data);
        return;
    }
#endif
    encodeFull(data);
}

void BaseLayer::encodeNodeStreamTypeAlways(std::vector<std::byte>& data) const {
#ifdef NODE_STREAM_SUPPORT
    uint32_t sessionId = 0;
    uint32_t targetFrameId = 0;
    bool sending = false;
    // The format and size of the next frame, so that the nodes can allocate before it arrives.
    uint8_t nextFormat = 0;
    int nextWidth = 0;
    int nextHeight = 0;
    const int64_t guardNs = static_cast<int64_t>(std::max(nodeStreamSettings().latencyGuardMs, 0)) * 1'000'000;
    {
        std::lock_guard<std::mutex> lock(m_nodeStreamMutex);
        if (m_nodeStreamSender) {
            sessionId = m_nodeStreamSender->sessionId();
            targetFrameId = m_nodeStreamSender->targetFrameId(guardNs);
            sending = m_nodeStreamSender->isSending();
            nextFormat = static_cast<uint8_t>(m_nodeStreamSender->nextFormat());
            nextWidth = m_nodeStreamSender->nextWidth();
            nextHeight = m_nodeStreamSender->nextHeight();
        }
    }
    sgct::serializeObject(data, sessionId);
    sgct::serializeObject(data, targetFrameId);
    sgct::serializeObject(data, sending);
    sgct::serializeObject(data, nextFormat);
    sgct::serializeObject(data, nextWidth);
    sgct::serializeObject(data, nextHeight);
#else
    (void)data;
#endif
}

void BaseLayer::encodeAlwaysForNodes(std::vector<std::byte>& data, NodePacket kind) {
#ifdef NODE_STREAM_SUPPORT
#if defined(NDI_LAYER)
    if (kind == NodePacket::Ndi) {
        // Mirrors NdiLayer::decodeAlways.
        encodeBaseAlways(data);
        NdiLayer::encodeNodeDefaultsForNodes(data, false);
        encodeNodeStreamAudio(data);
        return;
    }
#endif
    if (kind == NodePacket::NodeStream) {
        encodeBaseAlways(data);
        encodeNodeStreamTypeAlways(data);
        encodeNodeStreamAudio(data);
        return;
    }
#endif
    encodeAlways(data);
}

void BaseLayer::monitorNodeStreamAudio() {
#ifdef NODE_STREAM_SUPPORT
    // The same layers that encodeFullForNodes and encodeAlwaysForNodes give an audio trailer.
    if (nodePacket() == NodePacket::Copy)
        return;
    std::vector<std::byte> unsent;
    encodeNodeStreamAudio(unsent);
#endif
}

std::string BaseLayer::targetNode() const {
    std::lock_guard<std::mutex> lock(m_captureTargetMutex);
    return m_captureTargetNode;
}

void BaseLayer::setTargetNode(const std::string& role) {
    {
        std::lock_guard<std::mutex> lock(m_captureTargetMutex);
        if (m_captureTargetNode == role) return;
        m_captureTargetNode = role;
    }
    if (isMaster()) setNeedSync();
}

bool BaseLayer::captureTargetIsLocal() const {
    const std::string target = targetNode();
    return target.empty() || NodeCaptureInventory::isThisMachine(target, isMaster());
}

std::string BaseLayer::masterPlaceholderLabel() const {
    return title();
}

void BaseLayer::masterPlaceholderSize(int& width, int& height) const {
    if (receiveOnNodesOnlyActive()) {
        int sourceWidth = 0;
        int sourceHeight = 0;
        receiveOnNodesOnlySourceSize(sourceWidth, sourceHeight);
        if (sourceWidth > 0 && sourceHeight > 0) {
            // The placeholder renders in 2D: one eye of a stereo source.
            if (stereoMode() == SBS_3D)
                sourceWidth = std::max(1, sourceWidth / 2);
            else if (stereoMode() == TB_3D || stereoMode() == TBF_3D)
                sourceHeight = std::max(1, sourceHeight / 2);
            // Keep the source aspect ratio; the label needs no more than 1920 pixels.
            const double scale = std::min(1.0, 1920.0 / std::max(sourceWidth, sourceHeight));
            width = std::max(1, static_cast<int>(std::lround(sourceWidth * scale)));
            height = std::max(1, static_cast<int>(std::lround(sourceHeight * scale)));
            return;
        }
    }
    const std::string target = targetNode();
    if (target.empty()) return;
    width = 1920;
    height = 1080;
    if (NodeCaptureInventory::isReady()) {
        const auto status = NodeCaptureInventory::instance().layerStatus(target, identifier());
        if (status.width > 0 && status.height > 0) {
            width = status.width;
            height = status.height;
        }
    }
}
