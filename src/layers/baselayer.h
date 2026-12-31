/*
 * SPDX-FileCopyrightText:
 * 2024-2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef BASELAYER_H
#define BASELAYER_H

#include <glm/glm.hpp>
#include <utils/sharedvalue.h>
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>
#include "track.h"
#include <audio/audiomixer.h>
#include <animation/layeranimstate.h>
#include <animation/posteffects.h>
#include <utils/planegrid.h>
#include <utils/syncrequest.h>
#include <utils/circularplane.h>

class ImageLayer;
class NdiSender;
class NodeStreamSender;
class TextLayer;
class TextureSubdivision;
namespace cplay { struct EffectTexture; }
namespace nodeaudio {
class LayerAudioOutput;
class NodeAudioPlayer;
class NodeAudioSender;
}

class BaseLayer {
public:
    // Live local capture routing: empty = every machine, otherwise only the named node.
    virtual std::string targetNode() const;
    virtual void setTargetNode(const std::string& role);
    bool captureTargetIsLocal() const;

    enum LayerType {
        BASE,
#ifdef IMAGE_LAYER
        IMAGE,
#endif
#ifdef VIDEO_LAYER
        VIDEO,
#endif
#ifdef MULTI_VIDEO_LAYER
        MULTIVIDEO,
#endif
#ifdef AUDIO_LAYER
        AUDIO,
#endif
#ifdef PDF_SUPPORT
        PDF,
#endif
#ifdef NDI_SUPPORT
        NDI,
#endif
#ifdef OMT_SUPPORT
        OMT,
#endif
#ifdef DIRECTSHOW_SUPPORT
        DIRECTSHOW,
#endif
#ifdef CAPTURE_SUPPORT
        CAPTURE,
#endif
#ifdef SPOUT_SUPPORT
        SPOUT,
#endif
#ifdef STREAM_LAYER
        STREAM,
#endif
#ifdef YOUTUBE_LAYER
        YOUTUBE,
#endif
#ifdef WEBRTC_LAYER
        WEBRTC,
#endif
#ifdef WEB_LAYER
        WEB,
#endif
#ifdef TEXT_LAYER
        TEXT,
#endif
#ifdef SHADER_LAYER
        SHADER,
#endif
#ifdef CONTROL_LAYER
        CONTROL,
#endif
#ifdef REST_LAYER
        REST,
#endif
#ifdef NODE_STREAM_SUPPORT
        NODESTREAM,
#endif
        TCP,
        INVALID
    };

    enum LayerHierarchy {
        BACK,
        FRONT
    };

    enum StereoMode {
        No_2D,
        SBS_3D,
        TB_3D,
        TBF_3D
    };

    enum EyeMode {
        Both,
        Left,
        Right
    };

    enum GridMode {
        None,
        Plane,
        Dome,
        Sphere_EQR,
        Sphere_EAC
    };

    typedef void* (*gl_adress_func_v1)(void* ctx, const char* name);
    typedef void* (*gl_adress_func_v2)(const char* name, void* ctx);
    static std::string typeDescription(BaseLayer::LayerType e);
    // Grid mode suggested by the media size (square is a dome master, 2:1 is
    // equirectangular), or currentGridMode when the size says nothing. With a stereoMode
    // (side-by-side or top-bottom) the size of one eye decides.
    static int guessGridModeFromSize(int width, int height, int currentGridMode, int stereoMode = No_2D);
    static BaseLayer *createLayer(bool isMaster, int layerType, gl_adress_func_v1 opa1, gl_adress_func_v2 opa2, std::string strId = "", uint32_t numID = 0);

    struct RenderParams {
        unsigned int texId = 0;
        int width = 0;
        int height = 0;
        float alpha = 100.f;
        bool flipY = false;
        uint8_t gridMode = 0;
        uint8_t stereoMode = 0;
        uint8_t eyeMode = 0;
        bool roiEnabled = false;
        glm::vec3 rotate = glm::vec3(0);
        glm::vec3 translate = glm::vec3(0);
        glm::vec4 roi = glm::vec4(0.f, 0.f, 1.f, 1.f);
        // Derived division/merge destination in normalized screen coordinates (bottom left).
        // Rebuilt from the synced layout, rather than serialized as a layer property.
        glm::vec4 screenRect = glm::vec4(0.f, 0.f, 1.f, 1.f);
    };

    // Maps a video that is a crop of a fisheye image back onto the dome (Dome grid only).
    // The fisheye has field of view fov (degrees, equidistant) and is aimed by orientation
    // (yaw, pitch, roll in degrees, as an SGCT FisheyeProjection orientation: all zero looks
    // at the zenith with the front at the bottom of the image). The video shows the crop
    // rectangle of that fisheye image: the fractions cut off its left, right, bottom and top.
    // The layer is transparent outside the video.
    struct FisheyeCrop {
        bool enabled = false;
        float fov = 180.f;
        glm::vec3 orientation = glm::vec3(0.f); // yaw, pitch, roll
        glm::vec4 crop = glm::vec4(0.f);        // left, right, bottom, top

        bool operator==(const FisheyeCrop &) const = default;
    };
    // Field of view of the dome mesh fisheye-crop layers are drawn on. It is wider than a
    // dome, so crops that reach past 90 degrees from the fisheye axis are covered.
    static constexpr float FisheyeCropMeshFov = 240.f;

    struct PlaneParams {
        double azimuth = 0.0;
        double elevation = 0.0;
        double roll = 0.0;
        double distance = 0.0;
        bool circular = false;
        bool circularModeInitialized = false;
        double centreDegrees = 180.0;
        double widthDegrees = 20.0;
        double horizontal = 0.0;
        double vertical = 0.0;
        uint8_t aspectRatioConsideration = 1;
        glm::vec2 specifiedSize = glm::vec2(0);
        glm::vec2 actualSize = glm::vec2(0);
        std::unique_ptr<PlaneGrid> mesh = nullptr;
    };

    // Where and how large the layer is shown: everything that moving, resizing, turning or
    // cropping it changes (see placement()).
    struct Placement {
        uint8_t gridMode = 0;
        glm::vec3 rotate = glm::vec3(0.f);
        bool roiEnabled = false;
        glm::vec4 roi = glm::vec4(0.f, 0.f, 1.f, 1.f);
        FisheyeCrop fisheyeCrop;
        double azimuth = 0.0;
        double elevation = 0.0;
        double roll = 0.0;
        double distance = 0.0;
        double horizontal = 0.0;
        double vertical = 0.0;
        bool circular = false;
        bool circularModeInitialized = false;
        double centreDegrees = 180.0;
        double widthDegrees = 20.0;
        uint8_t aspectRatioConsideration = 1;
        glm::vec2 size = glm::vec2(0.f);

        bool operator==(const Placement &) const = default;
    };

    BaseLayer();

    // Start of all virtual methods for derived classes

    virtual ~BaseLayer();
    virtual void cleanup();

    // Closing a player, a device or a connection can take seconds. A removed layer does it in
    // these steps before it is destroyed, so that drawing goes on (see layergraveyard.h):
    // 1. Render thread, every frame until it returns true: releases what needs the OpenGL
    //    context and has to go before the rest.
    virtual bool readyToClose() { return true; }
    // 2. If it says so, on a thread of its own: everything that takes time. No OpenGL here.
    virtual bool closesSlowly() const { return false; }
    virtual void closeSlowParts() {}

    virtual void initialize();
    virtual void initializeGL();
    virtual void initializeAndLoad(std::string filePath);

    virtual void update(bool updateRendering = true);
    virtual void updateFrame();
    virtual bool renderingIsOn() const;
    virtual bool ready() const = 0;

    // Called after a frame has been presented to inform the layer about swap.
    // Override in derived classes (e.g. MpvLayer) to report swap to the underlying renderer.
    virtual void reportSwap();
    virtual bool hasTexture() const = 0;

    // Loader failure verification (node side): lets a layer refresh its load status before the
    // NodeLoaderVerifier reads it. Default is a no-op - layers whose loader reports failures
    // directly via setLoadError() do not override it. Overridden by layers whose loader state
    // lives outside BaseLayer's members (MPV event thread, MDK player polling, DirectShow worker).
    virtual void collectLoadStatus();

    virtual void start();
    virtual void stop();

    // Request playback, deferring it when the layer is not ready yet. A slow load
    // (e.g. a network stream) that completes after the request is fulfilled by the
    // render loop calling fulfillPendingStart() each frame, so a play signal that
    // arrives before the load finished is not lost.
    void requestStart();
    // Prime the outgoing slide for a direct start. Command layers are marked
    // as already shown, media seeks once it is ready (including a deferred load).
    void restoreShowState(float alpha, int64_t elapsedMs);
    // Called from the render loop: starts a layer whose start() was deferred by
    // requestStart() (or setAlpha() on a visibility change) until ready() turned
    // true. Only fires for a visible, updating master layer. Returns true if started.
    bool fulfillPendingStart();

    virtual bool pause();
    virtual void setPause(bool paused);

    virtual double position();
    virtual void setPosition(double pos);

    virtual double duration();
    virtual double remaining();

    virtual bool hasAudio() const;
    // True when the layer reports live audio levels from its decoded audio path, e.g. for a
    // level meter in the LayerView: the live layers playing through PortAudio (NDI, OMT,
    // DirectShow, capture and WebRTC), which are also the ones with a spatial audio mapping.
    virtual bool hasAudioLevels() const { return false; }
    // Current audio level in [0..1] for visualization purposes. The value decays
    // smoothly between sample reports and falls to zero when no new samples arrive.
    float audioLevel() const;
    // Report the peak of a freshly decoded/mixed audio frame (clamped to [0..1]).
    // Called from the layer's audio path, which may run on any thread. Callers should only
    // invoke this while audioLevelsEnabled() is true so the per-sample scan can be skipped.
    void reportAudioLevel(float peak);
    // Enable or disable live audio level reporting. While disabled the layers skip their
    // per-sample peak computation in the audio path and audioLevel() reports zero.
    void setAudioLevelsEnabled(bool enabled);
    bool audioLevelsEnabled() const;
    // Channel mapping for layers playing audio through PortAudio: the standard up/down mix
    // and the optional spatial mapping toward the speakers closest to the layer.
    cplay::audio::ChannelMixer& audioMixer() { return m_audioMixer; }
    // Where the layer is shown, as seen from the dome centre (render pose, animations included).
    // In duplicate mode: where each visible duplicate is shown (see SpatialSource).
    cplay::audio::SpatialSource audioSpatialSource() const;
    // Where this layer itself is shown, ignoring its duplicates.
    cplay::audio::SpatialPlacement audioPlacement() const;
    // Pushes audioSpatialSource() to the mixer and applies synced audio mapping changes.
    // Called every frame from the render loop.
    virtual void updateAudioSpatialSource();
    // Per layer opt-outs of the audio mapping of the PortAudio layers, both on by default and
    // saved/synced to the nodes only as layer settings:
    //  - audio mapping: the up/down mix to the output layout of the audio settings ("Perform
    //    audio mixing (up/down) to output device"). Off plays the source channels unmixed.
    //  - spatial audio: the spatial mapping of the Audio mapping dialog, on top of the audio
    //    mapping. Off keeps the standard up/down mix.
    bool audioMappingEnabled() const;
    void setAudioMappingEnabled(bool enabled);
    bool spatialAudioEnabled() const;
    void setSpatialAudioEnabled(bool enabled);
    // Effective state: the audio settings enable the up/down mix and this layer uses it.
    bool audioMixingEnabled() const;
    virtual int audioId();
    virtual void setAudioId(int id);
    virtual bool isAudioEnabled() const;
    virtual void enableAudio(bool enabled = true);
    virtual std::vector<Track> audioTracks();
    virtual void updateAudioOutput();
    virtual void setVolume(int v, bool storeLevel = true);
    virtual void setVolumeScaling(float vScale);
    float slideVolumeScaling() const;
    void setSlideVolumeScaling(float vScale);
    virtual void setVolumeMute(bool v);

    virtual bool existOnMasterOnly() const;
    // User controlled flag deciding if the layer should be synced to the nodes.
    void setExistOnMasterOnly(bool value);

    // Live source layers (NDI, OMT, Stream, YouTube and WebRTC): only the nodes receive and
    // decode the source, while the master shows a placeholder with the layer title. Saved with
    // the layer and synced to the nodes, which adapt to the master not playing the source (a
    // WebRTC layer pulls directly instead of through the master relay, a YouTube layer no
    // longer follows the master's playback position). No effect on a master-only layer.
    static bool supportsReceiveOnNodesOnly(LayerType type);
    bool receiveOnNodesOnly() const;
    void setReceiveOnNodesOnly(bool enabled);
    // The option is in effect: set, supported by the layer type, and the layer exists on the nodes.
    bool receiveOnNodesOnlyActive() const;
    // True for the master copy of a layer that must not receive its source (see above).
    bool masterSkipsReceive() const;
    // Source frame size the master placeholder takes its aspect ratio from while only the
    // nodes receive: reported by a node, else the size last received on the master, else
    // the size saved with the presentation. 0x0 = unknown. Any thread.
    void receiveOnNodesOnlySourceSize(int& width, int& height) const;
    void setReceiveOnNodesOnlySourceSize(int width, int height);

    // Audio to master (capture layers routed to one node, see targetNode()): the target node sends
    // the audio it captures to the master, which plays it in sync with the video the node shows
    // (see nodeaudio/). For sources that exist on some nodes only (DirectShow devices, capture
    // cards) while the master has the audio output. Saved with the layer and synced to the nodes.
    static bool supportsAudioToMaster(LayerType type);
    bool audioToMaster() const;
    void setAudioToMaster(bool enabled);
    // The option is in effect: set, supported by the layer type, and captured on one node.
    bool audioToMasterActive() const;
    // This machine is the node capturing the layer and sends its audio to the master.
    bool sendsAudioToMaster() const;
    // This machine is the master and plays the audio the capturing node sends.
    bool playsAudioFromNode() const;
    // Human readable state of the audio to master path on this machine (empty when inactive).
    std::string audioToMasterStatus() const;

    virtual int eofMode() const;
    virtual void setEOFMode(int eofMode);
    virtual void setTimePause(bool paused, bool updateTime = true);
    virtual void setTimePosition(double timePos, bool updateTime = true);
    // Node, render thread: the layer shows the frame at target (within kSeekSettledTolerance),
    // after a seek there. True when there is nothing to wait for: no video, not loaded, a
    // stream, or a layer that does not play media.
    virtual bool seekSettledAt(double target);
    static constexpr double kSeekSettledTolerance = 0.25; // seconds
    // Node, render thread: the master already plays this layer, which this node, started during
    // the show, has yet to open. Once it is open it catches up with the master.
    virtual void catchUpAfterLoad() {}
    // Node, render thread: how far this layer is ahead of the position the master sends, in
    // seconds. Nothing unless it plays normally. setNodesLead() tells a layer that catches up how
    // far the other nodes are ahead, see cplay::sync::Leads.
    virtual std::optional<double> leadOverMaster() { return std::nullopt; }
    virtual void setNodesLead(std::optional<double> /*seconds*/) {}
    virtual bool loopTimeEnabled() const;
    virtual double loopTimeA() const;
    virtual double loopTimeB() const;
    virtual void setLoopTime(double A, double B, bool enabled);
    virtual void setValue(std::string param, int val);

    virtual bool isQRCodeDetectionEnabled() const;
    virtual void setQRCodeDetectionEnabled(bool enabled);

    // Texture division mode: 0=None, 1=ImPres(QR), 2=Division, 3=Duplicate
    virtual int textureDivisionMode() const;
    virtual void setTextureDivisionMode(int mode);

    // Texture division grid index: 0=1x1, 1=1x2, 2=2x1, 3=2x2, 4=2x3, 5=3x2, 6=3x3
    virtual int textureDivisionGrid() const;
    virtual void setTextureDivisionGrid(int grid);

    // Duplicate mode: the number of sublayers showing the complete texture, each with its
    // own grid parameters [2..9]. Returns false for a count out of range.
    int textureDuplicateCount() const;
    bool setTextureDuplicateCount(int count);
    // Name of a duplicate (0-based index), its number unless renamed; an empty name restores
    // the number. Not synced: only the master shows the names.
    std::string textureDuplicateName(int index) const;
    void setTextureDuplicateName(int index, const std::string& name);

    // Division merge layout: the cells, in reading order, placed side by side on a
    // cols x rows grid around the layer's own plane (Plane grid mode). 0x0 = custom,
    // every cell keeps its own grid parameters. Returns false for a layout that does not
    // fit the division (see TextureSubdivision::isValidMerge()).
    virtual int textureDivisionMergeColumns() const;
    virtual int textureDivisionMergeRows() const;
    virtual bool setTextureDivisionMerge(int cols, int rows);
    // Re-aligns the cells to the merge layout after a plane parameter of the layer or of
    // one of its cells changed; a moved cell moves the whole layout. Done every frame too.
    void applyTextureDivisionMerge();

    // True for layers offering the layer operations above (see enableTextureSubdivision()).
    bool supportsTextureSubdivision() const;
    
    virtual void encodeTypeCore(std::vector<std::byte>& data);
    virtual void decodeTypeCore(const std::vector<std::byte>& data, unsigned int& pos);

    virtual void encodeTypeAlways(std::vector<std::byte>& data);
    virtual void decodeTypeAlways(const std::vector<std::byte>& data, unsigned int& pos);

    virtual void encodeTypeProperties(std::vector<std::byte>& data);
    virtual void decodeTypeProperties(const std::vector<std::byte>& data, unsigned int& pos);

    // Whether to render sublayers: false while a placeholder or no-signal image shows.
    virtual bool hasSubLayers() const;
    // Stored sublayers, including cells hidden by a placeholder or no-signal image.
    // Use these for state propagation and synchronization.
    // A copy, as the GUI thread can replace them at any time.
    virtual std::vector<std::shared_ptr<BaseLayer>> getSubLayers() const;

    // End virtual methods to use in derived classes

    void encodeBaseCore(std::vector<std::byte>& data, bool includePath = true) const;
    void decodeBaseCore(const std::vector<std::byte>& data, unsigned int& pos);

    void encodeBaseAlways(std::vector<std::byte>& data) const;
    void decodeBaseAlways(const std::vector<std::byte>& data, unsigned int& pos);

    void encodeBaseProperties(std::vector<std::byte>& data) const;
    void decodeBaseProperties(const std::vector<std::byte>& data, unsigned int& pos);

    void encodeFull(std::vector<std::byte>& data);
    void decodeFull(const std::vector<std::byte>& data, unsigned int& pos);

    void encodeAlways(std::vector<std::byte>& data);
    void decodeAlways(const std::vector<std::byte>& data, unsigned int& pos);

    bool hasInitialized() const;

    bool isMaster() const;
    uint32_t identifier() const;

    bool isLocked() const;
    void setIsLocked(bool locked);

    bool isEnabled() const;
    void setEnabled(bool enabled);

    bool needSync() const;
    void consumeSyncRequest();

    LayerType type() const;
    void setType(LayerType t);

    LayerHierarchy hierarchy() const;
    void setHierarchy(LayerHierarchy h);

    std::string typeName() const;

    std::string title() const;
    void setTitle(std::string t);

    std::string filepath() const;
    void setFilePath(std::string p);
    bool hasFileSource() const;
    // A hidden, preloaded layer can still be ready with its previous file.
    bool consumeSourceChange() { return m_sourceChanged.load() && m_sourceChanged.exchange(false); }

    // Loader failure state for the NodeLoaderVerifier: the source path that failed to load and
    // a short human-readable reason. An empty error means no failure. Writers may run on loader
    // or worker threads, so all access is mutex-protected (see m_loadStatusMutex).
    std::string loadStatusPath() const;
    std::string loadError() const;
    bool loadFailed() const;

    int keepVisibilityForNumSlides() const;
    void setKeepVisibilityForNumSlides(int k);

    int volume() const;
    // The stored volume as heard at visibility a, including the master and slide volume scaling.
    int volumeAtAlpha(float a) const;
    virtual unsigned int textureId() const;
    // Call after textureId() when sampling from another window's OpenGL context: makes that
    // context's GPU commands wait until the texture is complete, as published by publishTextureFence().
    virtual void waitForTexture();
    // For sampling from another window's OpenGL context: returns textureId() after waitForTexture(),
    // and keeps the render thread from writing into that texture until releaseTextureForRead(),
    // called with the returned id once the draw commands that sample it are issued.
    virtual unsigned int acquireTextureForRead();
    virtual void releaseTextureForRead(unsigned int texId);
    virtual unsigned int textureInternalFormat() const;
    // What the renderers draw: textureId(), or the picture that Shader layers used as an effect
    // made of it, in the same layout (see ShaderLayer::applyEffects()). Render thread.
    unsigned int shownTextureId() const;
    void setEffectTexture(std::shared_ptr<const cplay::EffectTexture> texture);
    // A name by which another layer of the slide can refer to this one. Unlike identifier(), it is
    // saved and survives undo. Empty until something refers to the layer. A copy gets none.
    std::string referenceName() const;
    void setReferenceName(std::string name);
    virtual int width() const;
    virtual int height() const;
    // False while width()/height() describe a stand-in (the master placeholder or the
    // no-signal image) rather than the layer's own media.
    bool sizeIsFromMedia() const;

    float alpha() const;
    void setAlpha(float a);
    bool visibilityLocked() const;
    int visibilityMaximum() const;
    float maximumAlpha() const;
    // A negative maximum unlocks visibility; otherwise the limit is a percentage.
    void setVisibilityMaximum(int maximum);

    bool shouldUpdate() const;
    void setShouldUpdate(bool value);

    bool shouldUpdateFrame() const;
    void setShouldUpdateFrame(bool value);

    bool shouldPreLoad() const;
    void setShouldPreLoad(bool value);

    // The layer is far from the slide shown, so its video player can be released (see
    // SlidesModel::releaseDistantPlayers()). Synced. Showing or preloading the layer ends it.
    bool shouldRelease() const;
    void requestRelease();
    // Render thread, every frame while shouldRelease() holds. The layer loads again when it is
    // updated the next time.
    virtual void releasePlayer() {}
    // Render thread, on the master: the OpenGL context goes away, and this layer is drawn with a
    // new one afterwards. Textures and buffers are shared by all contexts and stay. Framebuffers,
    // vertex arrays and players belong to one: free them here, and make them again when needed.
    virtual void releaseGraphics();
    // The layer has a video player with a drawing context, of which there can only be so many.
    virtual bool holdsPlayer() const { return false; }

    // Shown or hidden by itself while a slide transition runs, which then leaves this layer's
    // visibility alone until it ends (see SlidesModel). GUI thread.
    bool visibilitySetByHand() const { return m_visibilitySetByHand; }
    void setVisibilitySetByHand(bool value) { m_visibilitySetByHand = value; }

    bool flipY() const;
    bool renderFlipY() const;
    void setFlipY(bool f);

    uint8_t gridMode() const;
    void setGridMode(uint8_t g);

    uint8_t stereoMode() const;
    uint8_t renderStereoMode() const;
    void setStereoMode(uint8_t s);

    // A sublayer showing its parent's placeholder or no-signal image renders it the way the
    // parent would: in 2D and with the image's own flip, instead of its own settings.
    void setReplacementImage(bool active, bool flipY = false);

    // A duplicate renders with its parent's visibility times its own, so the layer fades all
    // of its duplicates while each one can also be faded on its own.
    float parentAlpha() const;
    void setParentAlpha(float a);

    // The stereo mode the loaded media is tagged with, or -1 when it has no usable tag.
    virtual int taggedStereoMode() const { return -1; }
    // The tag puts the right eye in the left or the top half.
    virtual bool taggedRightEyeFirst() const { return false; }
    // The eyes trade places when rendering: only while the layer is shown in the tagged mode,
    // so picking another mode by hand overrides the whole tag.
    bool stereoEyesSwapped() const;

    uint8_t eyeMode() const;
    void setEyeMode(uint8_t e);
    bool shouldRenderForEye(int frustumEye) const;

    const glm::vec3 &rotate() const;
    void setRotate(const glm::vec3 &r);

    const glm::vec3 &translate() const;
    void setTranslate(const glm::vec3 &t);

    bool roiEnabled() const;
    void setRoiEnabled(bool value);

    const glm::vec4 &roi() const;
    void setRoi(const glm::vec4 &r);
    void setRoi(float x, float y, float width, float height);

    // The ROI the renderers use: roi() when enabled, else the whole texture. When the
    // grid setting "auto-fix aspect ratio with ROI" is on, it is cropped around its centre
    // so each eye shows 1:1 on the dome and 2:1 on the equirectangular sphere.
    // For an active fisheye crop it is the crop's mapping from the crop mesh (see below).
    glm::vec4 renderRoi() const;

    FisheyeCrop fisheyeCrop() const;
    void setFisheyeCrop(const FisheyeCrop &c);

    // The stored placement, without animation, to compare and put back when undoing an edit.
    Placement placement() const;
    void setPlacement(const Placement &p);
    // Enabled, and the layer uses the Dome grid.
    bool fisheyeCropActive() const;
    // Rotation from the crop mesh (a dome mesh of FisheyeCropMeshFov) to the dome.
    glm::mat4 fisheyeCropRotation() const;
    static glm::mat4 fisheyeCropRotation(const FisheyeCrop &c);
    // The ROI that maps the crop mesh's texture coordinates to the video. Outside 0..1 the
    // layer has no video, which the renderers draw as transparent.
    glm::vec4 fisheyeCropRoi() const;
    // The same for a crop c on a texture drawn with flipY (the master's main video).
    static glm::vec4 fisheyeCropRoi(const FisheyeCrop &c, bool flipY);
    // That grid setting: the master's own, synced to the nodes.
    static bool autoAspectRoiEnabled(bool master);
    // roi cropped around its centre so each eye of a width x height texture shows the
    // aspect ratio gridMode maps (1:1 Dome, 2:1 Sphere_EQR); other grid modes keep roi.
    static glm::vec4 aspectCorrectedRoi(const glm::vec4 &roi, int width, int height, int gridMode, int stereoMode);

    const glm::vec4 &screenRect() const { return renderData.screenRect; }
    void setScreenRect(const glm::vec4 &rect) { renderData.screenRect = rect; }

    double planeAzimuth() const;
    void setPlaneAzimuth(double pA);

    double planeElevation() const;
    void setPlaneElevation(double pE);

    double planeRoll() const;
    void setPlaneRoll(double pR);

    double planeDistance() const;
    void setPlaneDistance(double pD);

    bool planeCircular() const;
    void setPlaneCircular(bool enabled);
    double planeCentreDegrees() const;
    void setPlaneCentreDegrees(double degrees);
    double planeWidthDegrees() const;
    double planeWidthFromHeightCm() const;
    void setPlaneWidthDegrees(double degrees);
    cplay::circular::Mapping circularMapping() const;
    bool circularPlaneActive() const;
    double planeHorizontalForRendering(bool animated = true) const;
    glm::mat4 circularPlaneModel(bool animated = true) const;
    glm::vec2 planeActualSize() const { return planeData.actualSize; }
    double planeHorizontal() const;
    void setPlaneHorizontal(double pH);

    double planeVertical() const;
    void setPlaneVertical(double pV);

    double planeWidth() const;
    void setPlaneWidth(double pW);

    double planeHeight() const;
    void setPlaneHeight(double pH);

    uint8_t planeAspectRatio() const;
    void setPlaneAspectRatio(uint8_t parc);

    void setPlaneSize(glm::vec2 pS, uint8_t parc);

    void drawPlane() const;
    bool hasPlane() const;
    void updatePlane();
    // The plane size updatePlane() creates, in cm; empty without texture or size.
    std::optional<glm::vec2> computedPlaneSize() const;
    // Width per cm of plane height, including ROI and stereo packing. Zero without a frame.
    float planeSourceAspect() const;

    // Timeline animation applied on top of the saved parameters (render only).
    cplay::anim::LayerAnimState animState() const;
    bool animActive() const;
    void setAnimState(const cplay::anim::LayerAnimState &state);
    void clearAnimState();
    // A drag of a layer shown at an animated plane pose edits that pose and leaves the
    // saved plane parameters as they were (used to record Move effect positions).
    void beginPoseEdit();
    void endPoseEdit();

    // Texture effects always applied when the layer is rendered (chroma key, color
    // correction, ...). Saved with the layer and synced to the nodes.
    cplay::anim::PostEffects postEffects() const;
    void setPostEffects(const cplay::anim::PostEffects &fx);

    float renderAlpha() const;
    glm::vec3 renderRotate() const;
    glm::vec3 renderTranslate() const;
    double renderPlaneAzimuth() const;
    double renderPlaneElevation() const;
    double renderPlaneRoll() const;
    double renderPlaneDistance() const;
    double renderPlaneHorizontal() const;
    double renderPlaneVertical() const;
    float renderAspectRatio() const;

    void setIsMaster(bool value);
    void setIdentifier(uint32_t id);
    void updateIdentifierBasedOnCount();

    bool shouldRenderForEye() const;

    // NDI output on the master. The nodes are not affected by this.
    // Mutually exclusive with node stream output: enabling one disables the other,
    // since both encode the layer texture on the master.
    static bool ndiOutputSupported();
    bool ndiOutputEnabled() const;
    void setNdiOutputEnabled(bool enabled);
    std::string ndiSenderName() const;
    void setNdiSenderName(std::string name);
    std::string generateNdiSenderName() const;
    bool ndiOutputIsSending() const;
    // Captures the layer texture and sends one NDI frame. Must be called with
    // the OpenGL context owning the layer texture current.
    void updateNdiOutput();
    // Releases the NDI sender and its OpenGL resources. Requires a current context.
    void cleanupNdiOutput();

    // Streams the layer texture to the nodes (GPU block compression + UDP multicast).
    // While enabled, the nodes show a NodeStreamLayer instead of their own copy of this layer.
    // Mutually exclusive with NDI output: enabling one disables the other.
    static bool nodeStreamOutputSupported();
    // Reloads the global node stream settings. Call on the GUI thread.
    static void applyNodeStreamSettings();
    bool nodeStreamOutputEnabled() const;
    void setNodeStreamOutputEnabled(bool enabled);
    // nodestream::Format (0 = Auto, 1 = BC1, 2 = BC3, 3 = BC7).
    int nodeStreamFormat() const;
    void setNodeStreamFormat(int format);
    // nodestream::SyncMode (0 = frame-locked, 1 = immediate).
    int nodeStreamSyncMode() const;
    void setNodeStreamSyncMode(int mode);
    // Empty / 0 means derived from the global settings.
    std::string nodeStreamGroup() const;
    void setNodeStreamGroup(std::string group);
    int nodeStreamPort() const;
    void setNodeStreamPort(int port);
    int nodeStreamMaxFps() const;
    void setNodeStreamMaxFps(int fps);
    std::string nodeStreamEffectiveGroup() const;
    int nodeStreamEffectivePort() const;
    bool nodeStreamOutputIsSending() const;
    // NDI mode for node streaming: -1 follows the global preference, 0 forces UDP
    // multicast, 1 forces NDI.
    int nodeStreamUseNdi() const;
    void setNodeStreamUseNdi(int value);
    // True when node streaming for this layer should use NDI, taking the per-layer
    // override, the global preference and NDI availability into account.
    bool nodeStreamUseNdiEffective() const;
    // The NDI source name the nodes receive this layer as in NDI mode.
    std::string nodeStreamNdiSenderName() const;
    // The cached global "prefer NDI" preference.
    static bool nodeStreamPreferNdi();
    // Marks a streaming layer for a full re-sync, e.g. when the global NDI preference
    // changed and the nodes may have to swap between NodeStreamLayer and NdiLayer.
    void markNodeStreamLayerForResync();
    // Encodes and queues the layer texture. Must be called on the render thread.
    // preloadAll: the global "preload layers" setting (like shouldPreLoad() for every layer).
    void updateNodeStreamOutput(bool preloadAll = false);
    // Master: a hidden, preloaded layer that streams to the nodes but has no texture yet. It is
    // updated until it has one, so that the stream can be prepared at its size (see updateNodeStreamOutput()).
    // Some layers report ready before that, e.g. a web page that loaded but has not painted yet.
    bool nodeStreamNeedsPreloadFrame() const;
    // Stops the stream and releases its OpenGL resources. Requires a current context.
    void cleanupNodeStreamOutput();

    // How the layer is synced to the nodes, taking node streaming into account.
    bool syncToNodes() const;
    // What the nodes get instead of a copy of this layer, if anything. The settings it depends on
    // can change at any time: ask once per frame, and pass it to the functions below.
    enum class NodePacket : uint8_t { Copy, NodeStream, Ndi };
    NodePacket nodePacket() const;
    int syncTypeForNodes(NodePacket kind) const;
    void encodeFullForNodes(std::vector<std::byte>& data, NodePacket kind);
    void encodeAlwaysForNodes(std::vector<std::byte>& data, NodePacket kind);
    // What the last full packet was, which the packets after it have to match. Only for the
    // thread that sends to the nodes.
    std::optional<NodePacket> sentToNodesAs() const { return m_sentToNodesAs; }
    void setSentToNodesAs(NodePacket kind) { m_sentToNodesAs = kind; }
    // Master, while cluster sync is off: nothing is sent, but audio relayed to the nodes is
    // only heard on the master through the monitor that the layer packets feed.
    void monitorNodeStreamAudio();

    // Image shown by layers of the given type while their input has no signal (empty = none). Any thread.
    static void setNoSignalImageFile(LayerType type, const std::string& file);
    static std::string noSignalImageFile(LayerType type);

    // Per layer: show the no-signal image while the input has no signal; otherwise the layer is not ready then.
    bool useNoSignalImage() const;
    void setUseNoSignalImage(bool use);

    // Shared optional background for all master text placeholders. Any thread.
    static void setPlaceholderBackground(bool enabled, const std::string& hex);

protected:
    // Render thread, after writing the texture and before textureId() exposes it: lets
    // waitForTexture() in another window's context wait for the write. Master only.
    void publishTextureFence();
    // Needs a current OpenGL context. Without one, the destructor defers it to the next publish.
    void releaseTextureFence();

    std::optional<glm::vec2> computedPlaneSizeForTexture(int width, int height, int stereo) const;
    float planeSizeRatio(int width, int height, int stereo, bool fromHeight) const;
    // Resolved from the local preset; never serialized to the nodes.
    void setMasterPlaceholder(bool enabled);
    bool masterPlaceholderEnabled() const;
    bool masterPlaceholderReady() const;
    bool updateMasterPlaceholder();
    virtual std::string masterPlaceholderLabel() const;
    // Placeholder texture size; unchanged (1280x256) by default.
    virtual void masterPlaceholderSize(int& width, int& height) const;
    // True with a #RRGGBB color for an opaque placeholder background.
    virtual bool masterPlaceholderBackground(std::string& hex) const;
    mutable std::mutex m_captureTargetMutex;
    std::string m_captureTargetNode;
#ifdef TEXT_LAYER
    std::unique_ptr<TextLayer> m_masterPlaceholder;
#endif
    std::atomic_bool m_masterPlaceholderEnabled{false};

    // Render thread: shows imageFile instead of the layer content while noSignal is true, for
    // layers that can detect a missing input signal. Returns true while the image is shown.
    bool updateNoSignalImage(bool noSignal, const std::string& imageFile);
    bool noSignalImageEnabled() const;
    // True while the input has no signal and no image replaces it - the layer should report !ready().
    bool noSignalHidden() const;
    std::unique_ptr<ImageLayer> m_noSignalImage;
    std::string m_noSignalImageFile;
    std::atomic_bool m_noSignalImageEnabled{false};
    std::atomic_bool m_noSignal{false};
    std::atomic_bool m_useNoSignalImage{false};
    // See setReplacementImage(): -1 = inactive, otherwise the flip to render with.
    std::atomic<int> m_replacementImageFlip{-1};
    // See setParentAlpha().
    std::atomic<float> m_parentAlpha{1.f};
    // Duplicate mode: shows the placeholder or no-signal image on every duplicate.
    void updateDuplicatesWithReplacementImage();

    void setNeedSync();

    // Audio to master, render thread. Node: the sender the layer and its capture hands the audio
    // to (created on first use). Master: plays the audio of the capturing node while wanted, with
    // the layer's channel mapping; call every frame. Linear volume 0..1.
    std::shared_ptr<nodeaudio::NodeAudioSender> audioToMasterSender();
    void updateAudioFromNode(bool wanted, float volume);
    // Stops sending / playing (node: the layer stopped sending).
    void releaseAudioToMaster();
    // Master: reopens the output playing the node's audio, e.g. after the output device changed
    // (from updateAudioOutput()).
    void restartAudioFromNode();
    // Created and reset on the render thread, read by audioToMasterStatus() under the mutex.
    mutable std::mutex m_audioToMasterMutex;
    std::shared_ptr<nodeaudio::NodeAudioSender> m_audioToMasterSender;
    std::unique_ptr<nodeaudio::NodeAudioPlayer> m_audioFromNodePlayer;
    std::atomic_bool m_audioToMaster{false};

    void encodeNodeStreamTypeAlways(std::vector<std::byte>& data) const;
    // The master can supply both picture and sound for these layer types.
    bool supportsNodeStreamAudio() const;
    virtual void encodeNodeStreamAudio(std::vector<std::byte>&) {}
    void decodeNodeStreamAudio(const std::vector<std::byte>& data, unsigned int& pos);
    std::unique_ptr<nodeaudio::LayerAudioOutput> m_nodeStreamAudio;
#if defined(NODE_STREAM_SUPPORT) && defined(NDI_LAYER)
    // Base-core section for the NDI node-stream mode: like encodeBaseCore(), but the
    // filepath slot carries the NDI source name the node's NdiLayer receives.
    void encodeBaseCoreForNdiNodes(std::vector<std::byte>& data) const;
#endif

    // Loader failure state mutators. Idempotent (no-op when the state is unchanged) so the
    // verifier's per-tick collectLoadStatus() sync stays cheap and chatter-free.
    void setLoadError(const std::string &path, const std::string &err);
    void clearLoadError();

    mutable std::mutex m_loadStatusMutex;
    std::string m_loadStatusPath;
    std::string m_loadError;

    LayerType m_type;
    LayerHierarchy m_hierachy;
    SharedValue<std::string> m_title;
    // The path can change (GUI thread) while the layer is encoded for the nodes.
    SharedValue<std::string> m_filepath;
    std::atomic_bool m_sourceChanged = false;
    int m_volume;
    float m_volumeScaling;
    float m_slideVolumeScaling = 1.f;
    int m_visibilityMaximum = -1;
    // Live audio level state (see audioLevel()/reportAudioLevel()). The writer is always
    // the layer's own single audio path, readers are lock-free.
    std::atomic<float> m_audioPeak{0.f};
    std::atomic<int64_t> m_audioPeakTimeMs{0}; // steady_clock ms of the last report (0 = never)
    std::atomic<bool> m_audioLevelsEnabled{false}; // gate for the per-sample peak scan in the audio path
    cplay::audio::ChannelMixer m_audioMixer;
    std::atomic_bool m_audioMappingEnabled{true};
    std::atomic_bool m_audioOutputRefresh{false}; // set when a sync changed the audio mapping
    std::atomic_bool m_spatialAudioEnabled{true};
    int m_keepVisibilityForNumSlides;
    bool m_isLocked;
    bool m_isEnabled;
    bool m_isMaster;
    std::mutex m_textureFenceMutex;
    struct __GLsync *m_textureFence = nullptr; // Signals when the latest texture write is complete
    bool m_existOnMasterOnly;
    // See receiveOnNodesOnly(). Set on the GUI thread, read by the render and media threads.
    std::atomic_bool m_receiveOnNodesOnly{false};
    // See receiveOnNodesOnlySourceSize(). Packed as (width << 32) | height to update atomically.
    mutable std::atomic<uint64_t> m_receiveOnNodesOnlySourceSize{0};
    bool m_shouldUpdate;
    bool m_shouldUpdateFrame;
    // Synced as one byte.
    enum class Loading : uint8_t { OnDemand, Ahead, Release };
    std::atomic<Loading> m_loading{Loading::OnDemand};
    bool m_visibilitySetByHand = false;
    bool m_hasInitialized;
    cplay::sync::SyncRequest m_syncRequest;
    std::optional<NodePacket> m_sentToNodesAs;
    // Written by the GUI thread (requestStart/setAlpha/setShouldUpdate), read and
    // consumed by the render thread (fulfillPendingStart) - hence atomic.
    std::atomic_bool m_pendingStart{false};
    std::atomic<int64_t> m_resumeStartMs{0};
    void startForVisibility();

    mutable std::mutex m_updateMutex;
    mutable std::mutex m_updateFrameMutex;

    // Held while a group of values that belong together is changed on the GUI thread, or copied by
    // another one: the ROI, rotation, translation, fisheye crop, plane, animation and post
    // effects. Never held while calling anything else.
    mutable std::mutex m_valuesMutex;
    RenderParams renderData;
    std::shared_ptr<const cplay::EffectTexture> m_effectTexture;
    SharedValue<std::string> m_referenceName;
    PlaneParams planeData;
    FisheyeCrop m_fisheyeCrop;

    // Called from the constructor of a layer that receives a live texture: enables the QR /
    // division layer operations. The layer feeds m_subdivision with its frames and syncs it
    // in its type sections.
    void enableTextureSubdivision();
    std::unique_ptr<TextureSubdivision> m_subdivision;
    cplay::anim::LayerAnimState m_animState;
    bool m_animActive = false;
    cplay::anim::PostEffects m_postEffects;
    bool m_poseEditing = false;
    // Saved azimuth/elevation/roll and horizontal/vertical/distance while a pose edit runs.
    glm::dvec3 m_poseEditAngles{0.0};
    glm::dvec3 m_poseEditPos{0.0};

    uint32_t m_identifier;
    static std::atomic_uint32_t m_id_gen;

    bool m_ndiOutputEnabled;
    SharedValue<std::string> m_ndiSenderName;
#ifdef NDI_SUPPORT
    std::unique_ptr<NdiSender> m_ndiSender;
#endif

    std::atomic_bool m_nodeStreamOutputEnabled{false};
    std::atomic<int> m_nodeStreamFormat{0};
    std::atomic<int> m_nodeStreamSyncMode{0};
    std::atomic<int> m_nodeStreamPort{0};
    std::atomic<int> m_nodeStreamMaxFps{0};
    std::atomic<int> m_nodeStreamUseNdi{-1};
    std::string m_nodeStreamGroup;
    mutable std::mutex m_nodeStreamMutex;
#ifdef NODE_STREAM_SUPPORT
    // Created and released on the render thread, read under m_nodeStreamMutex by the sync encoder.
    std::unique_ptr<NodeStreamSender> m_nodeStreamSender;
    // The NDI sender used in NDI mode (kept separate from the plain NDI output sender).
    // Created and released on the render thread, read under m_nodeStreamMutex by the sync encoder.
    std::unique_ptr<NdiSender> m_nodeStreamNdiSender;
    // Render-thread only: the name the sender was started with, and the full NDI name
    // last reported to the nodes (the full name is only known once the sender runs).
    std::string m_nodeStreamNdiStartedName;
    std::string m_nodeStreamNdiSyncedName;
#endif
};

#endif // BASELAYER_H
