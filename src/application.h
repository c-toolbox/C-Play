/*
 * SPDX-FileCopyrightText:
 * 2021-2026 Erik Sunden <eriksunden85@gmail.com>
 * 2020 George Florea Bănuș <georgefb899@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef APPLICATION_H
#define APPLICATION_H

#include "renderthread.h"
#include "utils/mainvideomix.h"
#include <QMap>
#include <QVariantList>
#include <QVariantMap>
#include <QUrl>
#include <KSharedConfig>
#include <QElapsedTimer>
#include <QVector3D>
#include <atomic>
#include <mutex>

class QAbstractItemModel;
class QAction;
class QKeySequence;
class QApplication;
class QElapsedTimer;
class QObject;
class QQmlApplicationEngine;
class QFontDatabase;
class QThread;
class Worker;
class PlayerController;
class NdiSenderModel;
Q_MOC_INCLUDE("playercontroller.h")
Q_MOC_INCLUDE("ndi/ndisendermodel.h")
class KAboutData;
class KActionCollection;
class KConfigDialog;
class KConfigGroup;
class KColorSchemeManager;
class BaseLayer;
class LayersRendererQtItem;
class QOffscreenSurface;
class QOpenGLContext;

// Makes an OpenGL context current that shares its objects with the Qt Quick windows, while
// in scope on the GUI thread of the master and no other context is current. With the
// threaded Qt Quick render loop the GUI thread has no context of its own, so this is needed
// to really release OpenGL objects (and mpv render contexts) of objects destroyed there.
// Does nothing elsewhere (render threads, nodes); nested guards are fine.
class ScopedSharedGLContext {
public:
    ScopedSharedGLContext();
    ~ScopedSharedGLContext();
    ScopedSharedGLContext(const ScopedSharedGLContext &) = delete;
    ScopedSharedGLContext &operator=(const ScopedSharedGLContext &) = delete;

private:
    bool m_current = false;
};
#include "screensmodel.h"
#include "slidesmodel.h"
#include <layers/streammodel.h>
#include <layers/mpvoptionsmodel.h>
#include "httpclientmodel.h"
#include "tcp/tcpcontrolmanager.h"
#include "utils/ytdlpmetadata.h"
#ifdef CLUX_SUPPORT
#include <clux/cluxclient.h>
#endif
#include "wwsclientmodel.h"
#include "audio/audiomappingmodel.h"
#ifdef MEDIA_MTX_SUPPORT
#include "mediamtxmodel.h"
#endif
#ifdef WEBRTC_SUPPORT
#include "vdoninjaroommodel.h"
#endif
#ifdef NDI_SUPPORT
#include <ndi/ndimodel.h>
#endif
#ifdef SPOUT_SUPPORT
#include <layers/spoutmodel.h>
#endif
#ifdef DIRECTSHOW_SUPPORT
#include <layers/directshowmodel.h>
#include <layers/directshowpresetsmodel.h>
#endif
#ifdef OMT_SUPPORT
#include <omt/omtmodel.h>
#endif
#ifdef CAPTURE_SUPPORT
#include <capture/capturemodel.h>
#endif

#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
#ifndef OPAQUE_PTR_QAbstractItemModel
#define OPAQUE_PTR_QAbstractItemModel
Q_DECLARE_OPAQUE_POINTER(QAbstractItemModel*)
#endif
#ifndef OPAQUE_PTR_BaseLayer
#define OPAQUE_PTR_BaseLayer
Q_DECLARE_OPAQUE_POINTER(BaseLayer*)
#endif
#ifndef METATYPE_ScreensModel
#define METATYPE_ScreensModel
Q_DECLARE_METATYPE(ScreensModel*)
#endif
#ifndef METATYPE_SlidesModel
#define METATYPE_SlidesModel
Q_DECLARE_METATYPE(SlidesModel*)
#endif
#ifndef METATYPE_StreamModel
#define METATYPE_StreamModel
Q_DECLARE_METATYPE(StreamModel*)
#endif
#ifndef METATYPE_MpvOptionsModel
#define METATYPE_MpvOptionsModel
Q_DECLARE_METATYPE(MpvOptionsModel*)
#endif
#ifndef METATYPE_HttpClientModel
#define METATYPE_HttpClientModel
Q_DECLARE_METATYPE(HttpClientModel*)
#endif
#ifndef METATYPE_YtdlpMetadataModel
#define METATYPE_YtdlpMetadataModel
Q_DECLARE_METATYPE(YtdlpMetadataModel*)
#endif
#ifdef CLUX_SUPPORT
#ifndef METATYPE_CLuxClient
#define METATYPE_CLuxClient
Q_DECLARE_METATYPE(CLuxClient*)
#endif
#endif
#ifndef METATYPE_WwsClientModel
#define METATYPE_WwsClientModel
Q_DECLARE_METATYPE(WwsClientModel*)
#endif
#ifndef METATYPE_AudioMappingModel
#define METATYPE_AudioMappingModel
Q_DECLARE_METATYPE(AudioMappingModel*)
#endif
#ifdef MEDIA_MTX_SUPPORT
#ifndef METATYPE_MediaMtxModel
#define METATYPE_MediaMtxModel
Q_DECLARE_METATYPE(MediaMtxModel*)
Q_DECLARE_METATYPE(MediaMtxServersModel*)
#endif
#endif
#ifdef WEBRTC_SUPPORT
#ifndef METATYPE_VdoNinjaRoomsModel
#define METATYPE_VdoNinjaRoomsModel
Q_DECLARE_METATYPE(VdoNinjaRoomsModel*)
Q_DECLARE_METATYPE(VdoNinjaSlotsModel*)
#endif
#endif
#ifdef NDI_SUPPORT
#ifndef METATYPE_NDIModels
#define METATYPE_NDIModels
Q_DECLARE_METATYPE(NDISendersModel*)
Q_DECLARE_METATYPE(PortAudioModel*)
#endif
#endif
#ifdef SPOUT_SUPPORT
#ifndef METATYPE_SpoutSendersModel
#define METATYPE_SpoutSendersModel
Q_DECLARE_METATYPE(SpoutSendersModel*)
#endif
#endif
#ifdef DIRECTSHOW_SUPPORT
#ifndef METATYPE_DirectShowModel
#define METATYPE_DirectShowModel
Q_DECLARE_METATYPE(DirectShowModel*)
#endif
#ifndef METATYPE_DirectShowPresetsModel
#define METATYPE_DirectShowPresetsModel
Q_DECLARE_METATYPE(DirectShowPresetsModel*)
#endif
#endif
#ifdef OMT_SUPPORT
#ifndef METATYPE_OMTSendersModel
#define METATYPE_OMTSendersModel
Q_DECLARE_METATYPE(OMTSendersModel*)
#endif
#endif
#ifdef CAPTURE_SUPPORT
#ifndef METATYPE_CaptureModels
#define METATYPE_CaptureModels
Q_DECLARE_METATYPE(CaptureModel*)
Q_DECLARE_METATYPE(CapturePresetsModel*)
#endif
#endif
#endif

class ApplicationEventFilter : public QObject{
    Q_OBJECT

public:
    // True while a key is held down long enough to repeat.
    bool keyIsRepeating() const { return m_keyIsRepeating; }

Q_SIGNALS:
    void applicationInteraction();

protected:
    bool eventFilter(QObject* obj, QEvent* event) override;

private:
    bool m_keyIsRepeating = false;
};

class Application : public QObject {
    Q_OBJECT
    Q_PROPERTY(PlayerController *player MEMBER m_player CONSTANT)
    Q_PROPERTY(NdiSenderModel *ndiSender MEMBER m_ndiSender CONSTANT)
    Q_PROPERTY(bool hasPdf MEMBER m_hasPdf CONSTANT)
    Q_PROPERTY(bool hasNdi MEMBER m_hasNdi CONSTANT)
    Q_PROPERTY(bool hasSpout MEMBER m_hasSpout CONSTANT)
    Q_PROPERTY(bool hasOmt MEMBER m_hasOmt CONSTANT)
    Q_PROPERTY(bool hasCapture MEMBER m_hasCapture CONSTANT)
    Q_PROPERTY(bool hasJackAudioMapping MEMBER m_hasJackAudioMapping CONSTANT)
    Q_PROPERTY(bool hasJack MEMBER m_hasJack CONSTANT)
    Q_PROPERTY(bool hasClux MEMBER m_hasClux CONSTANT)
    Q_PROPERTY(bool hasNodeStream MEMBER m_hasNodeStream CONSTANT)
    Q_PROPERTY(bool hasWebViews MEMBER m_hasWebViews CONSTANT)
    Q_PROPERTY(bool hasWebView MEMBER m_hasWebView CONSTANT)
    Q_PROPERTY(QAbstractItemModel *colorSchemesModel READ colorSchemesModel CONSTANT)
    Q_PROPERTY(QUrl configFilePath READ configFilePath CONSTANT)
    Q_PROPERTY(QUrl configFolderPath READ configFolderPath CONSTANT)

public:
    explicit Application(int &argc, char **argv, const QString &applicationName);
    static void create(int &argc, char **argv, const QString &applicationName);
    static Application &instance();
    static bool isCreated();
    ~Application();

    int run();
    QUrl configFilePath();
    QUrl configFolderPath();
    // Blocking fallback: sets the sync terminate flag and waits until no node is connected.
    Q_INVOKABLE void sendQuitToNodes();
    // Non-blocking cluster shutdown over the DataTransfer channel: asks the nodes to close and
    // follows them (NodeShutdown in QML; its finished() signal tells when to quit). Returns
    // false when no node is connected over DataTransfer - use sendQuitToNodes() then.
    Q_INVOKABLE bool beginNodeShutdown();
    Q_INVOKABLE void quitApp();
    Q_INVOKABLE QUrl parentUrl(const QString &path);
    Q_INVOKABLE QUrl pathToUrl(const QString &path);
    // Local path for a file url or path from QML (selectedFile, drop urls). Do not strip
    // "file:///" in QML: it leaves "%23" for '#' and misses network shares ("file://server/...").
    Q_INVOKABLE QString urlToPath(const QString &url);
    Q_INVOKABLE QUrl documentIcon(const QString &path) const;
    Q_INVOKABLE QString argument(int key);
    Q_INVOKABLE void addArgument(int key, const QString &value);
    Q_INVOKABLE QAction *action(const QString &name);
    // The enabled action with this (single key) shortcut, or nullptr; its objectName() is its
    // name. Used for keys a Web layer's page did not use while interacting with it.
    QAction *actionForShortcut(const QKeySequence &sequence) const;
    Q_INVOKABLE QString getFileContent(const QString &file);
    Q_INVOKABLE QStringList availableGuiStyles();
    Q_INVOKABLE void setGuiStyle(const QString &style);
    Q_INVOKABLE void activateColorScheme(const QString &name);
    Q_INVOKABLE void configureShortcuts();
    Q_INVOKABLE void updateAboutOtherText(const QString &mpvVersion, const QString &ffmpegVersion);
    Q_INVOKABLE bool openFileAssociations();
    Q_INVOKABLE QString mpvOptionsPath(const QString &name, const QString &suffix);
    // Global mpv configurations: the folders in data/mpv-conf (each with an all.json), and
    // the one loaded at startup (from --mpvconf, else the saved PlaybackSettings choice).
    Q_INVOKABLE QStringList mpvConfigurations();
    Q_INVOKABLE QString loadedMpvConfiguration();
    // YouTube support for Stream layers: URL detection (same host patterns as mpv's
    // ytdl_hook) and yt-dlp discovery (settings path, next to C-Play.exe, working directory
    // plugins folder, or PATH).
    // Used by the layer properties UI to show a hint/warning for YouTube URLs.
    Q_INVOKABLE bool isYouTubeUrl(const QString &path);
    Q_INVOKABLE QString resolveYtdlpPath();
    // Probes for a running JACK server (never starts one): {"running": bool, "text": QString}
    // with the sample rate, buffer size and physical ports when it runs.
    Q_INVOKABLE QVariantMap jackServerStatus();

    // 3D view camera state bridge: main.qml registers the LayersRendererQtItem here so that
    // the settings dialog (a separate QML document) can read the live camera pose.
    Q_INVOKABLE void setLayersRenderer(LayersRendererQtItem* item);
    Q_INVOKABLE QVector3D layersCameraPosition() const;
    Q_INVOKABLE QVector3D layersCameraRotation() const;

    static QString version();
    Q_INVOKABLE static QString formatTime(const double time);
    Q_INVOKABLE static double timeToSeconds(const QString &time);
    Q_INVOKABLE static void hideCursor();
    Q_INVOKABLE static void showCursor();
    // Copies text to the system clipboard, e.g. a stream address from the MediaMTX editor.
    Q_INVOKABLE static void copyToClipboard(const QString &text);
    // For actions whose shortcut is a modifier held while clicking (e.g. listMarkRange = Shift):
    // the number of modifiers in the best shortcut of the action that is held right now, 0 if none is.
    Q_INVOKABLE int heldActionModifierCount(const QString &name);
    // Tells a shortcut triggered by a held key from one triggered by a new key press.
    Q_INVOKABLE bool keyIsRepeating() const;
    // Autosaved presentations, playlists and C-Play files (see utils/autosave.h) for the File menu,
    // newest first within each type. Each entry has type ("cplaypres", "cplaylist" or "cplayfile"),
    // path and text.
    Q_INVOKABLE static QVariantList autosavedFiles();
    Q_INVOKABLE static void clearAutosavedFiles();
    Q_INVOKABLE static QString mimeType(QUrl url);

    bool getFontPath(const std::string& inFontName, std::string& outPath);
    int getFadeDurationCurrentTime(bool restart);
    int getFadeDurationSetting();

    Q_PROPERTY(QStringList fonts
        READ fonts
        NOTIFY fontsChanged)
    QStringList fonts();
    Q_INVOKABLE void updateFonts();

    Q_PROPERTY(ScreensModel* screensModel
                   READ screensModel
                   NOTIFY screensModelChanged)
    ScreensModel *screensModel();

    Q_PROPERTY(SlidesModel *slides
                   READ slidesModel
                   NOTIFY slidesModelChanged)
    SlidesModel *slidesModel();
    PlayerController *player() const { return m_player; }

    Q_PROPERTY(StreamModel* streamsModel
        READ streamsModel
        WRITE setStreamsModel
        NOTIFY streamsModelChanged)

    StreamModel* streamsModel();
    void setStreamsModel(StreamModel* model);

    Q_PROPERTY(MpvOptionsModel* mpvOptionsModel
        READ mpvOptionsModel
        WRITE setMpvOptionsModel
        NOTIFY mpvOptionsModelChanged)

    MpvOptionsModel* mpvOptionsModel();
    void setMpvOptionsModel(MpvOptionsModel* model);

    Q_PROPERTY(HttpClientModel* httpClientModel
        READ httpClientModel
        WRITE setHttpClientModel
        NOTIFY httpClientModelChanged)

    HttpClientModel* httpClientModel();
    Q_PROPERTY(TcpControlManager *tcpControlManager READ tcpControlManager CONSTANT)
    TcpControlManager *tcpControlManager() const { return m_tcpControlManager; }
    void setHttpClientModel(HttpClientModel* model);

    // Fetches yt-dlp metadata (video formats / audio tracks / subtitle languages) for a stream
    // URL without starting playback; the layer properties UI uses it to offer quality, audio and
    // subtitle selection before a YouTube/stream layer is created.
    Q_PROPERTY(YtdlpMetadataModel* ytdlpMetadataModel
        READ ytdlpMetadataModel
        NOTIFY ytdlpMetadataModelChanged)

    YtdlpMetadataModel* ytdlpMetadataModel();

#ifdef CLUX_SUPPORT
    // Client for the C-Lux light server, used by the C-Lux Editor dialog.
    Q_PROPERTY(CLuxClient* cluxClient
        READ cluxClient
        WRITE setCluxClient
        NOTIFY cluxClientChanged)

    CLuxClient* cluxClient();
    void setCluxClient(CLuxClient* client);

    // Runtime-only toggle for the C-Lux live light-color overlay in the 3D view. It is never
    // persisted (always off at startup) and is flipped from the C-Lux Editor during a session;
    // main.qml binds the renderer item to it.
    Q_PROPERTY(bool cluxPreviewVisible
        READ cluxPreviewVisible
        WRITE setCluxPreviewVisible
        NOTIFY cluxPreviewVisibleChanged)

    bool cluxPreviewVisible();
    void setCluxPreviewVisible(bool visible);
#endif

    Q_PROPERTY(WwsClientModel* wwsClientModel
        READ wwsClientModel
        WRITE setWwsClientModel
        NOTIFY wwsClientModelChanged)

    WwsClientModel* wwsClientModel();
    void setWwsClientModel(WwsClientModel* model);

    // Spatial audio mapping of the PortAudio layers (Audio mapping dialog).
    Q_PROPERTY(AudioMappingModel* audioMapping READ audioMapping CONSTANT)
    AudioMappingModel* audioMapping();

#ifdef MEDIA_MTX_SUPPORT
    Q_PROPERTY(MediaMtxServersModel* mediaMtxServersModel
        READ mediaMtxServersModel
        NOTIFY mediaMtxModelChanged)

    MediaMtxServersModel* mediaMtxServersModel();

    Q_PROPERTY(MediaMtxModel* mediaMtxModel
        READ mediaMtxModel
        NOTIFY mediaMtxModelChanged)

    MediaMtxModel* mediaMtxModel();
#endif

#ifdef WEBRTC_SUPPORT
    // VDO.Ninja arena rooms (Arena-Call) whose caller streams are pulled by WebRTC layers.
    Q_PROPERTY(VdoNinjaRoomsModel* vdoNinjaRoomsModel READ vdoNinjaRoomsModel CONSTANT)
    VdoNinjaRoomsModel* vdoNinjaRoomsModel();

    Q_PROPERTY(VdoNinjaSlotsModel* vdoNinjaSlotsModel READ vdoNinjaSlotsModel CONSTANT)
    VdoNinjaSlotsModel* vdoNinjaSlotsModel();
#endif

#ifdef NDI_SUPPORT
    Q_PROPERTY(NDISendersModel* ndiSendersModel
        READ ndiSendersModel
        WRITE setNdiSendersModel
        NOTIFY ndiSendersModelChanged)

    NDISendersModel* ndiSendersModel();
    void setNdiSendersModel(NDISendersModel* model);

    Q_PROPERTY(PortAudioModel* portAudioModel
        READ portAudioModel
        WRITE setPortAudioModel
        NOTIFY portAudioModelChanged)

    PortAudioModel* portAudioModel();
    void setPortAudioModel(PortAudioModel* model);
#endif

#ifdef SPOUT_SUPPORT
    Q_PROPERTY(SpoutSendersModel* spoutSendersModel
        READ spoutSendersModel
        WRITE setSpoutSendersModel
        NOTIFY spoutSendersModelChanged)

    SpoutSendersModel* spoutSendersModel();
    void setSpoutSendersModel(SpoutSendersModel* model);
#endif

#ifdef DIRECTSHOW_SUPPORT
    Q_PROPERTY(DirectShowModel* directShowModel
        READ directShowModel
        WRITE setDirectShowModel
        NOTIFY directShowModelChanged)

    DirectShowModel* directShowModel();
    void setDirectShowModel(DirectShowModel* model);

    Q_PROPERTY(DirectShowPresetsModel* directShowPresetsModel
        READ directShowPresetsModel
        WRITE setDirectShowPresetsModel
        NOTIFY directShowPresetsModelChanged)

    DirectShowPresetsModel* directShowPresetsModel();
    void setDirectShowPresetsModel(DirectShowPresetsModel* model);
#endif

#ifdef OMT_SUPPORT
    Q_PROPERTY(OMTSendersModel* omtSendersModel
        READ omtSendersModel
        WRITE setOmtSendersModel
        NOTIFY omtSendersModelChanged)

    OMTSendersModel* omtSendersModel();
    void setOmtSendersModel(OMTSendersModel* model);
#endif

    Q_PROPERTY(QVariantList captureNodes READ captureNodes NOTIFY captureNodesChanged)
    QVariantList captureNodes() const;
    Q_INVOKABLE void refreshCaptureNodes();

#ifdef CAPTURE_SUPPORT
    Q_PROPERTY(CaptureModel* captureModel READ captureModel CONSTANT)
    CaptureModel* captureModel() { return m_captureModel; }

    Q_PROPERTY(CapturePresetsModel* capturePresetsModel READ capturePresetsModel CONSTANT)
    CapturePresetsModel* capturePresetsModel() { return m_capturePresetsModel; }
#endif

Q_SIGNALS:
    void fileOpenRequested(const QString &path);
    void captureNodesChanged();
    void actionsUpdated();
    void applicationInteraction();
    void fontsChanged();
    void screensModelChanged();
    void slidesModelChanged();
    void streamsModelChanged();
    void mpvOptionsModelChanged();
    void httpClientModelChanged();
    void ytdlpMetadataModelChanged();
#ifdef CLUX_SUPPORT
    void cluxClientChanged();
    void cluxPreviewVisibleChanged();
#endif
    void wwsClientModelChanged();
#ifdef MEDIA_MTX_SUPPORT
    void mediaMtxModelChanged();
#endif
#ifdef NDI_SUPPORT
    void ndiSendersModelChanged();
    void portAudioModelChanged();
#endif
#ifdef SPOUT_SUPPORT
    void spoutSendersModelChanged();
#endif
#ifdef DIRECTSHOW_SUPPORT
    void directShowModelChanged();
    void directShowPresetsModelChanged();
#endif
#ifdef OMT_SUPPORT
    void omtSendersModelChanged();
#endif

private:
    void shutdownLayers();
    void shutdownWorkerThread();
    void setupWorkerThread();
    void setupAboutData();
    void registerQmlTypes();
    void setupQmlSettingsTypes();
    void setupQmlControllers();
    void aboutApplication();
    void setupActions(const QString &actionName);

    QAbstractItemModel *colorSchemesModel();
    QApplication *m_app;
    bool m_eventLoopEnded = false;
    QQmlApplicationEngine *m_engine;
    PlayerController *m_player = nullptr;
    NdiSenderModel *m_ndiSender = nullptr;
    bool m_hasPdf = false;
    bool m_hasNdi = false;
    bool m_hasSpout = false;
    bool m_hasOmt = false;
    bool m_hasCapture = false;
    bool m_hasJackAudioMapping = false;
    bool m_hasJack = false;
    bool m_hasClux = false;
    bool m_hasNodeStream = false;
    bool m_hasWebViews = false;
    bool m_hasWebView = false;
    std::unique_ptr<ApplicationEventFilter> m_appEventFilter;
    QThread* m_workerThread = nullptr;
    Worker* m_worker = nullptr;

    struct FontScanResult {
        QMap<QString, QString> familyToPath;
        QStringList families;
    };
    FontScanResult m_fontScanResult;
    QFontDatabase* m_fontDatabase;
    FontScanResult scanFonts(QFontDatabase* db);

    ScreensModel* m_screensModel;
    SlidesModel* m_slidesModel;
    StreamModel* m_streamsModel;
    MpvOptionsModel* m_mpvOptionsModel;
    HttpClientModel* m_httpClientModel;
    TcpControlManager *m_tcpControlManager = nullptr;
    YtdlpMetadataModel* m_ytdlpMetadataModel;
#ifdef CLUX_SUPPORT
    CLuxClient* m_cluxClient;
    bool m_cluxPreviewVisible = false;   // runtime-only, always off at startup (not persisted)
#endif
    WwsClientModel* m_wwsClientModel;
    AudioMappingModel* m_audioMappingModel = nullptr;
#ifdef MEDIA_MTX_SUPPORT
    MediaMtxServersModel* m_mediaMtxServersModel;
    MediaMtxModel* m_mediaMtxModel;
#endif
#ifdef WEBRTC_SUPPORT
    VdoNinjaRoomsModel* m_vdoNinjaRoomsModel = nullptr;
    VdoNinjaSlotsModel* m_vdoNinjaSlotsModel = nullptr;
#endif
#ifdef NDI_SUPPORT
    NDISendersModel* m_ndiSendersModel;
    PortAudioModel* m_portAudioModel;
#endif
#ifdef SPOUT_SUPPORT
    SpoutSendersModel* m_spoutSendersModel;
#endif
#ifdef DIRECTSHOW_SUPPORT
    DirectShowModel* m_directShowModel;
    DirectShowPresetsModel* m_directShowPresetsModel;
#endif
#ifdef OMT_SUPPORT
    OMTSendersModel* m_omtSendersModel;
#endif
#ifdef CAPTURE_SUPPORT
    CaptureModel* m_captureModel = nullptr;
    CapturePresetsModel* m_capturePresetsModel = nullptr;
#endif
    KAboutData* m_aboutData;
    KActionCollection* m_collection;
    KSharedConfig::Ptr m_config;
    KConfigGroup* m_shortcuts;
    KColorSchemeManager* m_schemes;
    LayersRendererQtItem* m_layersRenderer = nullptr;

    QMap<int, QString> m_args;
    QString m_systemDefaultStyle;
    RenderThread renderThread;
    QElapsedTimer fadeDurationTimer;
    static Application *_instance;

    // Used by ScopedSharedGLContext, created on first use.
    friend class ScopedSharedGLContext;
    QOpenGLContext *m_sharedGLContext = nullptr;
    QOffscreenSurface *m_sharedGLSurface = nullptr;
};

class SyncHelper {
public:
    struct SyncVariables {
        std::string loadedFile;
        // Node media folder map of the main video (NodeMediaFolder::buildMapJson), sent with
        // loadedFile; "" when the file has no <name>_NODES folder.
        std::string nodeMediaMap;
        // File name (no folder) of the master's current audio track when it comes from a
        // separate file; "" otherwise. Nodes with a node media folder select their track by it.
        std::string audioTrackFile;
        std::string overlayFile;
        std::string bgImageFile;
        std::string fgImageFile;
        BaseLayer* subtitleText;
        bool loadFile;
        // Id of the main video load sent with loadFile; nodes report its load progress back.
        int loadFileId;
        bool overlayFileDirty;
        bool bgImageFileDirty;
        bool fgImageFileDirty;
        bool paused;
        bool masterHasAudio; // Active track, independent of the node's audio routing.
        double masterDuration; // Whole main file in seconds, zero until known.
        bool enableAudioOnNodes;
        int audioId;
        int volume;
        bool volumeMute;
        bool loadAudioInVidFolder;
        double timePosition;
        double timeThreshold;
        int timeThresholdSetSkips;
        bool timeThresholdEnabled;
        bool timeThresholdOnLoopOnly;
        double timeThresholdOnLoopCheckTime;
        bool timeDirty;
        // Id of the master's last seek that it waits for (fade to here) and the time it seeks to,
        // sent with the time. Nodes report back once their main video shows that time
        // (NodeLoaderVerifier::reportSeek). 0: none yet.
        int seekId;
        double seekTarget;
        bool timeThresholdDirty;
        // Frame sync correction (ported decision logic from mpv-udp-framesync).
        bool frameSyncEnabled;
        double frameSyncSeekThreshold;
        double frameSyncSpeedAdjustThreshold;
        double frameSyncMaxSpeedAdjust;
        double frameSyncInitialOffset;
        bool frameSyncDirty;
        double frameSyncSyncInterval;
        std::atomic_bool syncOn;
        std::atomic_bool terminateNodes;
        float alpha;
        float alphaBg;
        float alphaFg;
        // Fades everything shown (background, layers, video) to black: 1 = as it is, 0 = black.
        // Fade to here (MpvObject::fadeToPosition) fades through black with it, so the
        // background never shows between the two places of the video.
        float blackFade;
        int gridToMapOn;
        int gridToMapOnBg;
        int gridToMapOnFg;
        int stereoscopicMode;
        int stereoscopicModeBg;
        int stereoscopicModeFg;
        // 0 = background image, 1 = background color (bgColor, 0xRRGGBB).
        int backgroundMode;
        int bgColor;
        int eofMode;
        int viewMode;
        // 0 = normal layer composition on the nodes, 1-4 = show the master "C-Play" NDI stream
        // (1 main video, 2 perspective 3D view, 3 fisheye 3D view, 4 sphere 3D view).
        int masterNdiOnNodes;
        // Full NDI name of the master sender, which includes the master machine name.
        std::string masterNdiName;
        double radius;
        double fov;
        double angle;
        double rotateX;
        double rotateY;
        double rotateZ;
        double translateX;
        double translateY;
        double translateZ;
        bool circularEnabled = false;
        double circularSurfaceWidthCM = 1480.0;
        double circularSeamDegrees = 0.0;
        bool circularClockwise = true;
        bool autoAspectRoi = false;
        double planeWidth;
        double planeHeight;
        double planeElevation;
        double planeDistance;
        double planeAzimuth;
        double planeHorizontal;
        double planeVertical;
        int planeConsiderAspectRatio;
        bool eqDirty;
        int eqContrast;
        int eqBrightness;
        int eqGamma;
        int eqSaturation;
        bool speedDirty;
        double playbackSpeed;
        bool loopTimeDirty;
        bool loopTimeEnabled;
        double loopTimeA;
        double loopTimeB;
        std::atomic_bool windowOnTop;
        float windowOpacity;
        bool windowOpacityContentBased;
        // Nodes fade their content to black and hide their windows instead of using
        // window transparency (works without desktop composition).
        bool windowHideInsteadOfFade;
        bool takeScreenshot;
        std::string screenshotPath;
        bool captureBackBuffer;
        bool mpvNeedSync;
        bool playerControllerNeedSync;
        std::string multiVideoConfig;
        bool multiVideoConfigDirty;
        bool multiVideoEnabled;
        std::string noSignalImageCapture;
        bool noSignalImageCaptureDirty;
        std::string noSignalImageDirectShow;
        bool noSignalImageDirectShowDirty;
        // Published to MPV event threads; also synchronized independently of playback.
        std::atomic_bool generalLoggingEnabled = false;
        // Sync test pattern drawn by the nodes themselves (no video decoding), synchronized
        // independently of playback: 0 = off, 1 = pattern only, 2 = pattern over the content.
        std::atomic_int syncTestMode = 0;
        // Frame counter the pattern is drawn from: the master counts its frames while the
        // pattern is on, so every node draws the same number for the same synced frame.
        std::atomic_uint32_t syncTestFrame = 0;
        // Fisheye crop of the main video (Dome grid), see BaseLayer::FisheyeCrop. Synced
        // with the main video's grid and orientation (mpvNeedSync).
        bool fisheyeCropEnabled = false;
        float fisheyeCropFov = 180.f;
        float fisheyeCropYaw = 0.f;
        float fisheyeCropPitch = 0.f;
        float fisheyeCropRoll = 0.f;
        float fisheyeCropLeft = 0.f;
        float fisheyeCropRight = 0.f;
        float fisheyeCropBottom = 0.f;
        float fisheyeCropTop = 0.f;
    };

    // Publish a take with the main file and transport under stateMutex.
    cplay::sync::MainVideoMix mix;

    struct ConfigurationVariables {
        std::string confAll;
        std::string confMasterOnly;
        std::string confNodesOnly;
        std::string logLevel;
        std::string logFile;
        std::string mpvApiOverride;  // "opengl" or "opengl-next" from --mpvapi command line
        std::string mpvConfFolder;   // Folder in data/mpv-conf the conf* files above point into
    };

    SyncHelper();
    ~SyncHelper();

    static SyncHelper &instance();

    // The GUI publishes a change and its dirty flags together. The SGCT
    // render thread holds this same lock while writing and consuming them.
    // Keep callbacks, signal delivery and player operations outside the lock.
    std::recursive_mutex stateMutex;
    template <class F>
    void update(F edit) {
        std::lock_guard lock(stateMutex);
        edit(variables);
    }

    template <class F>
    void updateMpv(F edit) {
        update([&](SyncVariables& v) {
            edit(v);
            v.mpvNeedSync = true;
        });
    }

    template <class F>
    void updateController(F edit) {
        update([&](SyncVariables& v) {
            edit(v);
            v.playerControllerNeedSync = true;
        });
    }

    // Points the global mpv configuration files at ./data/mpv-conf/<folder>/. Nodes switch
    // folder at runtime (the master's saved startup choice arrives in decode()) while mpv
    // threads read the paths, so such threads read them through configurationSnapshot().
    // Keep this separate: MpvLayer::loadFile() also reads these paths from worker threads.
    std::mutex configurationMutex;
    void setMpvConfFolder(const std::string &folder) {
        std::lock_guard<std::mutex> lock(configurationMutex);
        configuration.mpvConfFolder = folder;
        configuration.confAll = "./data/mpv-conf/" + folder + "/all.json";
        configuration.confMasterOnly = "./data/mpv-conf/" + folder + "/master-only.json";
        configuration.confNodesOnly = "./data/mpv-conf/" + folder + "/nodes-only.json";
    }
    ConfigurationVariables configurationSnapshot() {
        std::lock_guard<std::mutex> lock(configurationMutex);
        return configuration;
    }

    SyncVariables variables = {
        /*loadedFile*/ "",
        /*nodeMediaMap*/ "",
        /*audioTrackFile*/ "",
        /*overlayFile*/ "",
        /*bgImageFile*/ "",
        /*fgImageFile*/ "",
        /*subtitleText*/ nullptr,
        /*loadFile*/ false,
        /*loadFileId*/ 0,
        /*overlayFileDirty*/ false,
        /*bgImageFileDirty*/ false,
        /*fgImageFileDirty*/ false,
        /*paused*/ false,
        /*masterHasAudio*/ false,
        /*masterDuration*/ 0.,
        /*enableAudioOnNodes*/ false,
        /*audioId*/ -1,
        /*volume*/ 0,
        /*volumeMute*/ false,
        /*loadAudioInVidFolder*/ false,
        /*timePosition*/ 0.0,
        /*timeThreshold*/ 1.0,
        /*timeThresholdSetSkips*/ 0,
        /*timeThresholdEnabled*/ false,
        /*timeThresholdOnLoopOnly*/ false,
        /*timeThresholdOnLoopCheckTime*/ 1.0,
        /*timeDirty*/ false,
        /*seekId*/ 0,
        /*seekTarget*/ 0.0,
        /*timeThresholdDirty*/ false,
        /*frameSyncEnabled*/ true,
        /*frameSyncSeekThreshold*/ 0.0,
        /*frameSyncSpeedAdjustThreshold*/ 0.025,
        /*frameSyncMaxSpeedAdjust*/ 0.03,
        /*frameSyncInitialOffset*/ 0.0,
        /*frameSyncDirty*/ false,
        /*frameSyncSyncInterval*/ 0.5,
        /*syncOn*/ true,
        /*terminateNodes*/ false,
        /*alpha*/ 1.f,
        /*alphaBg*/ 1.f,
        /*alphaFg*/ 0.f,
        /*blackFade*/ 1.f,
        /*gridToMapOn*/ 0,
        /*gridToMapOnBg*/ 0,
        /*gridToMapOnFg*/ 0,
        /*stereoscopicMode*/ 0,
        /*stereoscopicModeBg*/ 0,
        /*stereoscopicModeFg*/ 0,
        /*backgroundMode*/ 0,
        /*bgColor*/ 0x000000,
        /*eofMode*/ 0,
        /*viewMode*/ 0,
        /*masterNdiOnNodes*/ 0,
        /*masterNdiName*/ "",
        /*radius*/ 740,
        /*fov*/ 165,
        /*angle*/ 27.f,
        /*rotateX*/ 0,
        /*rotateY*/ 0,
        /*rotateZ*/ 0,
        /*translateX*/ 0,
        /*translateY*/ 0,
        /*translateZ*/ 0,
        /*circularEnabled*/ false,
        /*circularSurfaceWidthCM*/ 1480.0,
        /*circularSeamDegrees*/ 0.0,
        /*circularClockwise*/ true,
        /*autoAspectRoi*/ false,
        /*planeWidth*/ 0,
        /*planeHeight*/ 0,
        /*planeElevation*/ 0,
        /*planeDistance*/ 0,
        /*planeAzimuth*/ 0,
        /*planeHorizontal*/ 0,
        /*planeVertical*/ 0,
        /*planeConsiderAspectRatio*/ 0,
        /*eqDirty*/ false,
        /*eqContrast*/ 0,
        /*eqBrightness*/ 0,
        /*eqGamma*/ 0,
        /*eqSaturation*/ 0,
        /*speedDirty*/ false,
        /*playbackSpeed*/ 1.0,
        /*loopTimeDirty*/ false,
        /*loopTimeEnabled*/ false,
        /*loopTimeA*/ 0,
        /*loopTimeB*/ 0,
        /*windowOnTop*/ false,
        /*windowOpacity*/ 1.f,
        /*windowOpacityContentBased*/ false,
        /*windowHideInsteadOfFade*/ false,
        /*takeScreenshot*/ false,
        /*screenshotPath*/ "",
        /*captureBackBuffer*/ false,
        /*mpvNeedSync*/ true,
        /*playerControllerNeedSync*/ true,
        /*multiVideoConfig*/ "",
        /*multiVideoConfigDirty*/ false,
        /*multiVideoEnabled*/ false,
        /*noSignalImageCapture*/ "",
        /*noSignalImageCaptureDirty*/ false,
        /*noSignalImageDirectShow*/ "",
        /*noSignalImageDirectShowDirty*/ false };

    ConfigurationVariables configuration = {
        /*confAll*/ "./data/mpv-conf/default/all.json",
        /*confMasterOnly*/ "./data/mpv-conf/default/master-only.json",
        /*confNodesOnly*/ "./data/mpv-conf/default/nodes-only.json",
        /*logLevel*/ "",
        /*logFile*/ "",
        /*mpvApiOverride*/ "",
        /*mpvConfFolder*/ "default"};

private:
    static SyncHelper *_instance;
};

#endif // APPLICATION_H
