/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef VULKANVIDEOLAYER_H
#define VULKANVIDEOLAYER_H

#include <layers/videolayer.h>
#include <vkengine/cplay_vkengine.h>
#include <vkengine/glinterop.h>

#include <atomic>
#include <chrono>
#include <future>
#include <mutex>
#include <string>
#include <vector>

// Video layer with two playback engines, chosen per file:
//
//  - mpv (the inherited VideoLayer, unchanged): the default, for the consumer codecs that
//    have fixed-function decoders (H.264, HEVC, AV1, VP9).
//  - the Vulkan engine (cplay_vkengine.dll: its own FFmpeg with Vulkan compute decoding and
//    libplacebo): for the mezzanine codecs listed in data/vulkan-engine-conf.json (ProRes,
//    ProRes RAW, APV by default).
//
// The engine's FFmpeg checks each local file on a worker; mpv opens the file meanwhile, so
// files that stay on mpv do not wait for the check.
//
// While the Vulkan engine plays a file, mpv is idle, or plays the audio only (companion):
// a separate audio file, or the file itself with vid=no when the audio comes from the video
// folder (audio-file-auto) or embedded_audio is set. The video follows mpv's audio clock on
// the master; on the nodes both follow the master.
//
// Frames reach OpenGL without system memory: the engine renders them into exported Vulkan
// images that are imported as textures here (GL_EXT_memory_object_win32/semaphore_win32).
// Without that (other GPU, missing extensions) they go through mapped pixel unpack buffers.
//
// Two ways to drive the layer:
//  - slide layers: filepath() + update(), with MpvLayer's sync wire format;
//  - direct (node main video, multi-video sub-players): initializeAndLoad()/loadFile() and
//    the time/pause setters, with updateFrame() every frame.
// The layer stays an MpvLayer for the rest of C-Play (layer options, JACK, saving).
class VulkanVideoLayer : public VideoLayer {
public:
    VulkanVideoLayer(gl_adress_func_v1 opa,
                     bool allowDirectRendering = false,
                     bool loggingOn = false,
                     std::string logLevel = "info",
                     MpvLayer::onFileLoadedCallback flc = nullptr);
    ~VulkanVideoLayer() override;

    // True while the current file plays on the Vulkan engine.
    bool usingVulkanEngine() const;
    // True while frames reach OpenGL through the zero-copy interop.
    bool usingGpuInterop() const;

    // Direct drive (hides MpvLayer::loadFile / loadProgress for callers of this type).
    void initializeAndLoad(std::string filePath) override;
    void loadFile(std::string filePath, bool reload = false);
    LoadProgress loadProgress();

    std::string effectiveFilePath() const override;

    void cleanup() override;
    bool closesSlowly() const override { return m_player || VideoLayer::closesSlowly(); }
    void closeSlowParts() override;
    void update(bool updateRendering = true) override;
    void updateFrame() override;
    bool ready() const override;
    bool renderingIsOn() const override;
    void collectLoadStatus() override;

    double position() override;
    double duration() override;
    cplay::sync::VideoTiming videoTiming() const override;
    double remaining() override;
    bool hasAudio() const override;

    void setEOFMode(int eofMode) override;
    void setTimePause(bool paused, bool updateTime = true) override;
    void setTimePosition(double timePos, bool updateTime = true) override;
    bool seekSettledAt(double target) override;
    std::optional<double> leadOverMaster() override;
    void setLoopTime(double A, double B, bool enabled) override;

    unsigned int textureId() const override;
    void waitForTexture() override;
    unsigned int acquireTextureForRead() override;
    void releaseTextureForRead(unsigned int texId) override;
    unsigned int textureInternalFormat() const override;
    int width() const override;
    int height() const override;

    // Render thread (same thread as tick(), which refreshes m_status).
    bool telemetryEngineSample(TelemetryEngineSample &sample) const override;

protected:
    std::vector<std::string> loadFileOptions(const std::string &filePath) const override;
    void closeForRelease() override;
    bool playerFollowsMaster() const override { return !m_useVulkan; }

private:
    struct Decision {
        std::string path;
        bool vulkan = false;
        std::string codec;
    };

    // Per frame on the render thread: routing, engine open/status, mpv companion.
    void tick();
    std::string requestedPath() const;
    void applyDecision(const Decision &decision);
    void switchToMpv(const std::string &reason);
    bool createPlayer();
    void destroyPlayer();

    // mpv plays the audio of a file on the engine: the path mpv loads, or empty.
    std::string companionTarget() const;
    void updateCompanion();
    void syncCompanionClock();
    void syncEngineToMaster(double target, bool dirty, bool paused);
    // Playing without new frames for stall_timeout: seek to target to restart the engine.
    void checkEngineStall(double target, bool seeked);
    double loopLength() const;

    // GL side (render thread with the context current)
    void renderVulkanFrame();
    bool ensureHostResources(const cpvk_status &status);
    bool ensureInteropResources(const cpvk_status &status);
    bool importInteropImages();
    void releaseGLResources();
    void releaseInteropFrames();
    void serviceHostUploads(bool waitAll);
    void serviceInteropReleases();
    void uploadHostFrame();
    void presentInteropFrame();
    void deleteTextures();
    bool vulkanTextureActive() const;
    int textureIndex(unsigned int texId) const;

    cpvk_player *m_player = nullptr;

    // Routing (render thread writes; effectiveFilePath() may be read elsewhere)
    mutable std::mutex m_routeMutex;
    bool m_direct = false;          // driven by loadFile()/initializeAndLoad()
    std::string m_requestedPath;    // direct mode: the file to play
    bool m_reloadPending = false;
    std::string m_routedPath;       // the path the decision belongs to
    bool m_routePending = false;    // probing: mpv opens the file meanwhile, the engine waits
    std::string m_speculativePath;  // direct mode: mpv opened this file during the probe (render thread)
    std::atomic_bool m_useVulkan{false};
    std::string m_failedPath;       // engine failed on this file: mpv plays it
    std::future<Decision> m_routeFuture;
    bool m_engineOpened = false;
    std::string m_companionPath;    // what mpv plays while the engine plays (audio only)
    bool m_companionApplied = false; // m_companionPath was given to mpv for the current file
    bool m_suppressEngineSeek = false;
    double m_lastEnginePos = 0.0;
    double m_lastFramePts = -1.0;   // of the newest frame taken from the engine, -1 = none
    std::chrono::steady_clock::time_point m_lastCompanionSync{};

    // Stall watchdog (render thread)
    std::chrono::steady_clock::time_point m_lastRenderAttempt{}; // frames are only taken while rendering
    std::chrono::steady_clock::time_point m_stallSince{};
    uint64_t m_stallPresented = 0;
    double m_stallBackoff = 1.0; // grows while restarts bring no frame

    // OpenGL interop
    cplay::glinterop::Functions m_gl;
    bool m_glInteropLoaded = false;
    bool m_glInteropFailed = false; // OpenGL could not import the images: host memory from now on
    struct InteropImage {
        unsigned int memory = 0;
        unsigned int ready = 0;
        unsigned int done = 0;
    };
    std::vector<InteropImage> m_interopImages; // parallel to m_textures in interop mode
    uint32_t m_interopGeneration = 0;
    bool m_interopMode = false;                // textures are imported engine images
    int m_frontSlot = -1;                      // engine id of the image in m_front
    struct PendingRelease {
        int image;
        int slot;
    };
    std::vector<PendingRelease> m_pendingReleases;

    // Host memory fallback: mapped pixel unpack buffers, written by the engine thread
    struct UploadSlot {
        unsigned int pbo = 0;
        void *mapped = nullptr;
        struct __GLsync *fence = nullptr; // upload from this slot in flight
        int acquiredSlot = -1;            // engine slot to release once the fence signals
    };
    std::vector<UploadSlot> m_slots;
    size_t m_slotBytes = 0;

    // Textures shown (host: 2 ping-pong, interop: one per engine image), guarded by
    // m_vkReadMutex. Reads from other windows' contexts (LayerView) hold them as in VideoLayer.
    mutable std::mutex m_vkReadMutex;
    std::vector<unsigned int> m_textures;
    std::vector<int> m_vkReadHolds;
    std::vector<std::vector<struct __GLsync *>> m_vkReadFences;
    std::atomic_int m_front{-1};          // texture holding the newest frame, -1 = none yet
    std::atomic_int m_texWidth{0};
    std::atomic_int m_texHeight{0};
    int m_texFormat = 0;                  // cpvk_pixel_format of the textures
    std::atomic_uint m_glInternalFormat{0};

    // Status cache of the engine, refreshed on the render thread.
    cpvk_status m_status{};
    std::atomic<double> m_position{0.0};
    std::atomic<double> m_duration{0.0};
    std::atomic_bool m_vkReady{false};    // the engine decoded the first frame of the file
    std::atomic_bool m_vkFailed{false};
};

#endif // VULKANVIDEOLAYER_H
