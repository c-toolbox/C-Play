/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef MPVLAYER_H
#define MPVLAYER_H

#include <client.h>
#include <utils/sharedvalue.h>
#include <layers/baselayer.h>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <render_gl.h>
#include <functional>
#include "utils/catchup.h"
#include "utils/framesynccontroller.h"
#include "utils/loopwait.h"
#include "utils/pausedpicture.h"
#include "utils/stereotag.h"
#include "utils/videotiming.h"

namespace cplay::audio {
class JackAudioInput;
}
namespace nodeaudio {
class LayerAudioRelay;
}

class MpvLayer : public BaseLayer {
public:

    typedef std::function<void(std::string codecName)> onFileLoadedCallback;
    struct mpvData {
        mpv_handle *handle = nullptr;
        mpv_render_context *renderContext = nullptr;
        std::unique_ptr<std::thread> trd;
        std::mutex initializationMutex;
        std::condition_variable initializationCondition;
        bool loggingOn = false;
        // Accessed only by this layer's MPV event thread.
        bool generalLoggingApplied = false;
        std::atomic_bool mediaIsPaused = true;
        std::atomic_bool mediaShouldPause = true;
        std::string logLevel = "info";
        std::string loadedFile = "";
        std::atomic_bool updateRendering = true;
        bool allowDirectRendering = false;
        bool isMaster = false;
        bool isStream = false;
        // True when this stream layer's effective path is a YouTube URL (computed in
        // initializeMpv() before the mpv thread starts; read by initMPV to configure
        // ytdl_hook and skip the live-stream low-latency/untimed options).
        bool isYoutube = false;
        std::shared_ptr<nodeaudio::LayerAudioRelay> audioRelay;
        bool relayingAudio() const;
        // Value of isYoutube when initMPV() ran. ytdl_hook script-opts are pre-init only,
        // so switching a live layer to/from a YouTube URL cannot fully re-configure mpv.
        bool isYoutubeAtInit = false;
        // Why the stream layer's web page gave no stream address (set in the on_load hook,
        // read on END_FILE; both on the mpv event thread). Empty when no page was involved.
        std::string streamPageError;
        bool supportVideo = true;
        // Written by the mpv event thread (track-list changes) and read by the GUI thread.
        std::mutex tracksMutex;
        std::vector<Track> audioTracks; // guarded by tracksMutex
        bool audioEnabled = false;
        bool audioEnabled_Dec = false;
        int audioId = -1;
        std::atomic_int selectedAudioId = 0; // the track mpv plays, 0 for none
        int audioId_Dec = -1;
        int volume = 100;
        int volume_Dec = 100;
        bool volumeMute = false;
        bool volumeMute_Dec = false;
        bool loadAudioInVidFolder = false;
        bool loadAudioInVidFolder_Dec = false;
        // Route the audio (ao=jack) into C-Play's channel mapping (see setJackAudioRouting).
        bool jackAudio = false;
        bool jackAudio_Dec = false;
        std::string jackClientName; // our JACK client receiving mpv's output ports
        std::string jackMpvName;    // mpv's own JACK client name

        // Optional separate audio file to pass via loadfile command (mirrors MpvObject behavior)
        SharedValue<std::string> audioFile;
        // Optional list of audio files for the next loadFile() (node media folders). When set,
        // it replaces audioFile and the automatic loading of audio files from the video folder.
        std::vector<std::string> audioFiles;
        // Open the next file without video (audio-only node in a node media folder).
        std::atomic_bool videoDisabled = false;
        // Select the audio track by the file it comes from instead of by audioId (node media
        // folders): the track from audioTrackFile (a file name, no folder), else the track from
        // audioFiles[0]. Read by the mpv event thread; guarded by audioSelectMutex.
        mutable std::mutex audioSelectMutex;
        bool selectAudioByFile = false;
        std::string audioTrackFile;
        // Optional per-layer mpv options identifier (base name of <id>_<suffix>.json in data/mpv-conf)
        SharedValue<std::string> mpvOptionsName;
        std::string mpvOptionsName_Dec = "";
        // Last options identifier actually pushed to mpv, to avoid redundant re-loads
        std::string mpvOptionsNameApplied = "";
        bool mpvOptionsApplied = false;
        // No player slot was free (see GpuPlayerSlot): decode on the CPU, whatever the options say.
        std::atomic_bool decodeOnCpuOnly = false;
        int layerType = 0;
        int fboWidth = 0;
        int fboHeight = 0;
        int pendingWidth = 0;
        int pendingHeight = 0;
        // Stereoscopic 3D tag of the loaded file. Written by the mpv event thread, read by the
        // render thread. frameFit belongs to the mpv event thread.
        std::atomic_int taggedStereoMode = -1;
        std::atomic_bool taggedRightEyeFirst = false;
        StereoTag::FrameFit frameFit;
        bool fboCreated = false;
        unsigned int fboId = 0;
        int reconfigs = 0;
        int reconfigsBeforeUpdate = 0;
        // Incremented by every loadFile() and unload(), so a frame drawn for an earlier load
        // is not taken for one of the current load (see VideoLayer::nodeFrameReady()).
        int loadCount = 0;
        cplay::sync::RejoinPicture rejoinPicture;
        int advancedControl = 0;
        std::atomic_int eofMode = -1;
        std::mutex loopMutex; // Consistent section bounds for the mpv event thread.
        int eofMode_Dec = -1;
        std::atomic_bool loopTimeEnabled = false;
        bool loopTimeEnabled_Dec = false;
        double loopTimeA = 0.0;
        double loopTimeA_Dec = 0.0;
        double loopTimeB = 0.0;
        double loopTimeB_Dec = 0.0;
        // What the player is doing, as reported to the mpv event thread. For every other thread,
        // which must not ask mpv every frame: mpv can be waiting for the render thread to draw
        // (e.g. when the media loops), and both then stand still until mpv gives up after 0.2 s.
        std::atomic<double> mediaDuration = 0.0;
        std::atomic<double> nominalFps = 0.; // From the video track, no guessed fallback.
        std::atomic<double> playerPosition = 0.;
        std::atomic<std::chrono::steady_clock::time_point> playerPositionAt{};
        std::atomic_bool playerHasPosition = false;
        // The position now. mpv reports it with each frame of a video, but only about 15 times a
        // second without one, so the time since is added for those.
        double currentPosition() const;
        // mpv has closed the last file, and its video output with it.
        std::atomic_bool playerIdle = false;
        std::atomic<double> playerSpeed = 1.;
        // Seconds per frame, updated only when mpv reports a frame rate change.
        std::atomic<double> frameDuration = 1. / 30.;
        std::atomic_bool playerSeeking = true;
        // Where the player is held until the master gets there, or -1. See updateCatchUp().
        std::atomic<double> heldPosition = -1.;
        std::atomic<double> timePos = 0;
        std::mutex seekMutex;
        double timeToSet = 0;
        bool timeIsDirty = false;
        // Node: the master does not play this layer (receiveOnNodesOnly), so its position is no
        // time reference. Only explicit seeks and pause/play are followed. Written by the render
        // thread, read by the mpv event thread.
        std::atomic_bool freeRunning = false;
        bool typePropertiesDecode = false;
        std::atomic_bool threadRunning = false;
        std::atomic_bool initializationDone = false;
        std::atomic_bool mpvInitialized = false;
        std::atomic_bool mpvInitializedGL = false;
        std::atomic_bool threadDone = false;
        std::atomic_bool terminate = false;
        onFileLoadedCallback fileLoadedCallback = nullptr;

        // Loader failure state. The mpv event thread (on_mpv_events) writes pendingLoadError /
        // fileLoaded; the render thread reads them in collectLoadStatus() and syncs them into
        // BaseLayer's load-status members. Guarded by loadStatusMutex, which also guards writes of
        // loadedFile (read by the mpv event thread).
        std::mutex loadStatusMutex;
        // Read alone without taking the mutex during normal playback.
        std::atomic_bool fileLoaded = false; // MPV_EVENT_FILE_LOADED received for loadedFile
        // The loaded file has a video track. Assumed until the track list says otherwise, so a
        // file is not taken as ready before its first frame renders.
        std::atomic_bool hasVideo = true;
        std::string pendingLoadError;                // "" = no failure reported by the event thread
        std::chrono::steady_clock::time_point loadRequestedTime{}; // when loadfile was issued
        // Quick-check mirror of pendingLoadError for ready() gating on the render thread
        // (collectLoadStatus only runs on nodes). Written by the mpv event thread on
        // MPV_EVENT_END_FILE reason=error, cleared on FILE_LOADED and by loadFile().
        std::atomic_bool loadFailed = false;
        // Set while an intentional unload()/stop() is in flight, so the END_FILE it produces
        // is not reported as a load failure.
        std::atomic_bool intentionalStop = false;
    };

    MpvLayer(gl_adress_func_v1 opa,
             bool allowDirectRendering = false,
             bool loggingOn = false,
             std::string logLevel = "info",
             onFileLoadedCallback flc = nullptr);

    virtual ~MpvLayer() = 0; //This is an abstract class

    virtual void initialize();
    void initializeMpv();
    virtual void initializeGL();
    virtual void cleanup();
    bool closesSlowly() const override { return m_data.trd || m_data.handle || m_jackInput; }
    void closeSlowParts() override { MpvLayer::cleanup(); }
    virtual void updateFrame();
    virtual bool ready() const;
    bool hasTexture() const override;

    // Called after a frame has been presented to report swap to MPV.
    void reportSwap() override;

    // Syncs the mpv event thread's failure state into BaseLayer's load-status members and
    // cross-checks the idle-active timeout for loads that never produced FILE_LOADED.
    void collectLoadStatus() override;

    void initializeAndLoad(std::string filePath);
    void update(bool updateRendering = true);

    // The file path that should actually be loaded on this machine. Defaults to the synced filepath(); StreamLayer overrides it to resolve a per-machine path from its local predefined stream list. An empty return value means no media should be loaded (and any previously loaded media is unloaded).
    virtual std::string effectiveFilePath() const { return mediaPath(); }
    // A composition's file on disk and the video played for its preview differ.
    virtual std::string mediaPath() const { return filepath(); }

    // True when this layer resolves its media through mpv's ytdl_hook.lua / the external
    // yt-dlp tool (YoutubeLayer). Drives the ytdl_hook script-opts and the live-stream
    // low-latency/untimed skip in initMPV(). Stream layers may also auto-detect YouTube
    // URLs via YtdlpResolver::isYouTubeUrl().
    virtual bool usesYtdl() const { return false; }

    // Stop playback and clear all loaded media, so that ready()/loadedFile() report nothing loaded.
    void unload();
    // The outgoing main deck keeps playing against its own clock during a dissolve.
    void setFreeRunning(bool enabled);
    void setMasterHasAudio(bool active) { m_masterHasAudio = active; }
    void setLoadStart(double seconds) { m_loadStart = seconds; }

    void start();
    void stop();

    bool pause();
    void setPause(bool pause);

    double position();
    void setPosition(double pos);

    double duration();
    virtual cplay::sync::VideoTiming videoTiming() const;
    double remaining();

    int taggedStereoMode() const override { return m_data.taggedStereoMode; }
    bool taggedRightEyeFirst() const override { return m_data.taggedRightEyeFirst; }

    bool hasAudio() const;
    int audioId();
    void setAudioId(int id);
    void enableAudio(bool enabled = true);
    std::vector<Track> audioTracks();
    void updateAudioOutput();
    void setVolume(int v, bool storeLevel = true);
    void setVolumeMute(bool v);
    void setLoadAudioInVidFolder(bool v);
    void setAudioFile(const std::string &audioFile);
    // Audio files and video on/off for the next loadFile() (see mpvData::audioFiles / videoDisabled).
    void setAudioFiles(const std::vector<std::string> &audioFiles);
    void setVideoDisabled(bool disabled);
    // Select the audio track by source file name instead of by audioId (see mpvData::selectAudioByFile).
    // fileName is the file name of the master's current audio track ("" = none or embedded).
    void setAudioTrackByFile(bool enabled, const std::string &fileName = "");

    // Per layer, initially taken from AudioSettings (off by default). Only works with mpv's JACK audio output (ao=jack): mpv
    // connects its output ports to a JACK client of this layer instead of the system playback
    // ports, and the audio is mixed (up/down mix and spatial mapping) and played through
    // PortAudio like the live layers.
    static bool jackAudioRoutingSupported();
    bool jackAudioRouting() const;
    void setJackAudioRouting(bool enabled);
    // mpv's JACK client name; call before initializeMpv(). Overrides the type-based name.
    void setJackName(const std::string& name);
    // The JACK client name mpv opens its audio output with (ao=jack).
    const std::string& jackName() const { return m_data.jackMpvName; }
    bool hasAudioLevels() const override;
    void updateAudioSpatialSource() override;

    std::string mpvOptionsName() const;
    void setMpvOptionsName(const std::string &name);
    void applyMpvOptions();

    void encodeTypeAlways(std::vector<std::byte>& data);
    void encodeNodeStreamAudio(std::vector<std::byte>& data) override;
    void decodeTypeAlways(const std::vector<std::byte>& data, unsigned int& pos);

    void encodeTypeProperties(std::vector<std::byte>& data);
    void decodeTypeProperties(const std::vector<std::byte>& data, unsigned int& pos);

    void loadFile(std::string filePath, bool reload = false);
    std::string loadedFile();

    // How far the file last given to loadFile() is: Ready once mpv opened it and rendered its
    // first frame (at once for a file without video), Failed when it could not be opened.
    enum class LoadProgress { Loading, Ready, Failed };
    LoadProgress loadProgress();

    bool renderingIsOn() const;

    int eofMode() const override;
    void setEOFMode(int eofMode) override;
    void setTimePause(bool paused, bool updateTime = true) override;
    void setTimePosition(double timePos, bool updateTime = true) override;
    bool seekSettledAt(double target) override;
    void catchUpAfterLoad() override { m_catchUp.start(); }
    std::optional<double> leadOverMaster() override;
    void setNodesLead(std::optional<double> seconds) override { m_nodesLead = seconds; }
    bool loopTimeEnabled() const override;
    double loopTimeA() const override;
    double loopTimeB() const override;
    void setLoopTime(double A, double B, bool enabled);
    void setValue(std::string param, int val);
    void setSpeed(double speed);
    double speed();

    // --- Telemetry accessors (used by NodeTelemetryManager on nodes) ---
    // True when this layer has a live mpv handle with media loaded.
    bool telemetryActive() const {
        return m_data.handle && m_data.mpvInitialized && !m_data.loadedFile.empty();
    }
    // The player for another thread, which holds the mutex while it uses the handle. The handle
    // is null once the player has ended.
    struct PlayerAccess {
        std::mutex mutex;
        mpv_handle *handle = nullptr;
    };
    // Render thread, while telemetryActive().
    std::shared_ptr<PlayerAccess> telemetryPlayer();
    // True when this layer plays a live stream (no meaningful sync offset).
    bool telemetryIsStream() const { return m_data.isStream; }

    // Video from a playback engine other than mpv (VulkanVideoLayer's Vulkan engine). While
    // such an engine plays, mpv is idle or audio only and its handle says nothing about the
    // video, so telemetry reads this instead. Counters are cumulative since the file opened.
    struct TelemetryEngineSample {
        uint64_t framesPresented = 0;
        uint64_t framesDropped = 0;
        uint64_t bytesRead = 0;    // from the file; 0 = not reported (older engine DLL)
        bool hwDecoding = false;
        bool gpuInterop = false;
        std::string codec;
        std::string file;          // the file the engine plays
        int width = 0;             // output frame size
        int height = 0;
        double nominalFps = 0.0;   // the stream's frame rate
        std::string outputFormat;  // output pixel format (rgba8, rgba16, rgbaf16)
    };
    // Returns false when mpv renders the video (the default): read telemetryPlayer() then.
    virtual bool telemetryEngineSample(TelemetryEngineSample &) const { return false; }

protected:
    // Per-file options of the loadfile command for filePath ("key=value"). Default: the
    // separate audio file (audio-file=). VulkanVideoLayer uses it for its audio-only mpv.
    virtual std::vector<std::string> loadFileOptions(const std::string &filePath) const;
    double m_loadStart = 0.;
    std::shared_ptr<PlayerAccess> m_telemetryPlayer;
    // Where the next load of this file continues, once: it was closed while it was shown.
    struct Resume {
        std::string file;
        double position = 0.;
    };
    Resume m_resume;
    // False while the layer has to wait before initializeGL() can be called.
    virtual bool readyForGL() { return true; }
    // Node: false where the player only plays the sound of an engine that follows the master itself.
    virtual bool playerFollowsMaster() const { return true; }
    // Played as the main video (or a part of it), not as a layer of a slide.
    bool m_mainVideo = false;
    bool m_masterHasAudio = false;

    mpvData m_data;
    gl_adress_func_v1 m_openglProcAdr;
    FrameSyncController m_frameSyncController;
    // Frame sync gating (nodes): mpv seeks are async and playback start is jittery,
    // so corrections wait for seeks to land and for playback to settle.
    bool m_frameSyncSeekPending = false;
    double m_frameSyncSeekTarget = 0.0;
    std::chrono::steady_clock::time_point m_frameSyncSeekTime{};
    bool m_frameSyncNeedsSettle = true;
    bool m_frameSyncAdjusting = false; // Playing at another speed than the master.
    std::chrono::steady_clock::time_point m_frameSyncHoldUntil{};
    std::chrono::steady_clock::time_point m_frameSyncLastCheck{};
    // Node started during the show, render thread: see catchUpAfterLoad().
    cplay::sync::CatchUp m_catchUp;
    std::optional<double> m_nodesLead;
    // Render thread only: exists while JACK routing is on and audio is enabled.
    std::unique_ptr<cplay::audio::JackAudioInput> m_jackInput;

private:
    void updateCatchUp();
    // Node, with every frame in which the master did not seek: see setTimePosition().
    void followMaster();
    void updateLoopWait(cplay::sync::LoopReference master);
    void applyThresholdCorrection();
    std::chrono::steady_clock::time_point m_lastThresholdSample{};
    int m_thresholdSkips = 0;
    bool m_waitsAfterLoop = false;
    void matchPausedPicture();
    bool usesFrameSync() const;
    void updateFrameSyncSettings();
    void applyFrameSyncCorrection();
    void frameSyncSeek(double target, double baseSpeed);
    // The speed at which the master plays this layer.
    double masterSpeed() const;
    void holdPlayer(bool paused);
    void seekPlayer(double position);
    cplay::sync::LoopWait m_loopWait;
    cplay::sync::PausedPicture m_pausedPicture;
    // The pause state the master asked for, while m_catchUp or m_loopWait can hold the player paused.
    bool m_masterPaused = true;
    void updateAudioRelay(bool reapply = false);
    void releaseJackNumber();
    // Per-type number in the JACK name (cplay-<type>-layer-<n>); 0 when none is held.
    std::string m_jackType;
    int m_jackNumber = 0;
};

#endif // MPVLAYER_H
