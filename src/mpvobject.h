/*
 * SPDX-FileCopyrightText:
 * 2021-2026 Erik Sunden <eriksunden85@gmail.com>
 * 2020 George Florea Bănuș <georgefb899@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef MPVOBJECT_H
#define MPVOBJECT_H

#include <QQuickFramebufferObject>
#include <QOpenGLTextureBlitter>
#include <QElapsedTimer>
#include <QTimer>
#include <QVector3D>

#include "playlistitem.h"
#include "playlistmodel.h"
#include "qthelper.h"
#include "tracksmodel.h"
#include "utils/framesynccontroller.h"
#include "utils/stereotag.h"
#include <atomic>
#include <client.h>
#include <list>
#include <memory>
#include <mutex>
#include <optional>
#include <render_gl.h>
#include <utils/gpuplayerslots.h>
#include <utils/mpvglsync.h>
#include <utils/planegrid.h>

class MpvView;
class MpvRenderer;
class LayersRendererQtOpenGLObject;
class Track;

class MpvObject : public QQuickItem {
    Q_OBJECT
    QML_ELEMENT

public:
    Q_PROPERTY(TracksModel *audioTracksModel READ audioTracksModel NOTIFY audioTracksModelChanged)
    Q_PROPERTY(TracksModel *subtitleTracksModel READ subtitleTracksModel NOTIFY subtitleTracksModelChanged)

    Q_PROPERTY(QString mediaTitle
                   READ mediaTitle
                       NOTIFY mediaTitleChanged)

    Q_PROPERTY(double position
                   READ position
                       WRITE setPosition
                           NOTIFY positionChanged)

    Q_PROPERTY(double duration
                   READ duration
                       NOTIFY durationChanged)

    Q_PROPERTY(double remaining
                   READ remaining
                       NOTIFY remainingChanged)

    Q_PROPERTY(bool pause
                   READ pause
                       WRITE setPause
                           NOTIFY pauseChanged)

    // False while the cluster nodes load the main video file (tracked over DataTransfer); a
    // play meanwhile is held and starts once they have it.
    Q_PROPERTY(bool nodesLoadReady
                   READ nodesLoadReady
                       NOTIFY nodesLoadReadyChanged)

    // The nodes still loading the main video file.
    Q_PROPERTY(QStringList nodesLoadWaiting
                   READ nodesLoadWaiting
                       NOTIFY nodesLoadReadyChanged)

    // The nodes that failed to load the main video file.
    Q_PROPERTY(QStringList nodesLoadFailed
                   READ nodesLoadFailed
                       NOTIFY nodesLoadReadyChanged)
    Q_PROPERTY(QStringList nodesTimingWarnings
                   READ nodesTimingWarnings
                       NOTIFY nodesLoadReadyChanged)

    // The number of nodes the current main video load waits for (0 when no node is connected
    // or the file is not synced to the nodes).
    Q_PROPERTY(int nodesLoadCount
                   READ nodesLoadCount
                       NOTIFY nodesLoadReadyChanged)

    // True when the nodes did not all answer in time and playback was allowed anyway.
    Q_PROPERTY(bool nodesLoadTimedOut
                   READ nodesLoadTimedOut
                       NOTIFY nodesLoadReadyChanged)

    // True while fadeToPosition() runs (fade out, seek, play, fade up).
    Q_PROPERTY(bool fadeToHereActive
                   READ fadeToHereActive
                       NOTIFY fadeToHereActiveChanged)

    Q_PROPERTY(QVariantMap standby READ standby NOTIFY standbyChanged)
    Q_PROPERTY(QVariantList preparedSections READ preparedSections NOTIFY preparedSectionsChanged)
    QVariantMap standby() const;
    QVariantList preparedSections() const;
    Q_INVOKABLE int prepareVideo(int index, int section = -2, double position = -1, int audio = -1);
    Q_INVOKABLE int seekPreparedVideo(int id, double position);
    Q_INVOKABLE int selectPreparedSection(int id, int section);
    Q_INVOKABLE bool takeVideo(int id, int play = -1);
    Q_INVOKABLE bool discardVideo(int id);

    Q_PROPERTY(bool autoPlay
                   READ autoPlay
                       WRITE setAutoPlay
                           NOTIFY autoPlayChanged)

    Q_PROPERTY(int volume
                   READ volume
                       WRITE setVolume
                           NOTIFY volumeChanged)

    Q_PROPERTY(bool mute
                    READ mute
                       WRITE setMute
                            NOTIFY muteChanged)

    Q_PROPERTY(int chapter
                   READ chapter
                       WRITE setChapter
                           NOTIFY chapterChanged)

    Q_PROPERTY(int audioId
                   READ audioId
                       WRITE setAudioId
                           NOTIFY audioIdChanged)

    Q_PROPERTY(int subtitleId
                    READ subtitleId
                        WRITE setSubtitleId
                            NOTIFY subtitleIdChanged)

    Q_PROPERTY(int contrast
                   READ contrast
                       WRITE setContrast
                           NOTIFY contrastChanged)

    Q_PROPERTY(int brightness
                   READ brightness
                       WRITE setBrightness
                           NOTIFY brightnessChanged)

    Q_PROPERTY(int gamma
                   READ gamma
                       WRITE setGamma
                           NOTIFY gammaChanged)

    Q_PROPERTY(int saturation
                   READ saturation
                       WRITE setSaturation
                           NOTIFY saturationChanged)

    Q_PROPERTY(double watchPercentage
                   MEMBER m_watchPercentage
                       READ watchPercentage
                           WRITE setWatchPercentage
                               NOTIFY watchPercentageChanged)

    Q_PROPERTY(bool loggingEnabled
                   READ loggingEnabled
                       WRITE setLoggingEnabled
                           NOTIFY loggingEnabledChanged)

    Q_PROPERTY(bool performanceMetricsEnabled
                   READ performanceMetricsEnabled
                       WRITE setPerformanceMetricsEnabled
                           NOTIFY performanceMetricsEnabledChanged)

    Q_PROPERTY(QVariantMap performanceStats
                   READ performanceStats
                       NOTIFY performanceStatsChanged)

    Q_PROPERTY(bool hwDecoding
                   READ hwDecoding
                       WRITE setHWDecoding
                           NOTIFY hwDecodingChanged)

    Q_PROPERTY(int stereoscopicMode
                   READ stereoscopicMode
                       WRITE setStereoscopicMode
                           NOTIFY stereoscopicModeChanged)

    Q_PROPERTY(bool syncVolumeVisibilityFading
                   READ syncVolumeVisibilityFading
                       WRITE setSyncVolumeVisibilityFading
                           NOTIFY syncVolumeVisibilityFadingChanged)

    Q_PROPERTY(int visibility
                   READ visibility
                       WRITE setVisibility
                           NOTIFY visibilityChanged)

    Q_PROPERTY(int eofMode
                   READ eofMode
                       WRITE setEofMode
                           WRITE setEofMode
                               NOTIFY eofModeChanged)

    Q_PROPERTY(int gridToMapOn
                   READ gridToMapOn
                       WRITE setGridToMapOn
                           NOTIFY gridToMapOnChanged)

    Q_PROPERTY(double rotationSpeed
                   MEMBER m_rotationSpeed
                       READ rotationSpeed
                           WRITE setRotationSpeed
                               NOTIFY rotationSpeedChanged)

    Q_PROPERTY(double radius
                   MEMBER m_radius
                       READ radius
                           WRITE setRadius
                               NOTIFY radiusChanged)

    Q_PROPERTY(double fov
                   MEMBER m_fov
                       READ fov
                           WRITE setFov
                               NOTIFY fovChanged)

    Q_PROPERTY(double angle
                   MEMBER m_angle
                       READ angle
                           WRITE setAngle
                               NOTIFY angleChanged)

    Q_PROPERTY(QVector3D rotate
                   MEMBER m_rotate
                       READ rotate
                           WRITE setRotate
                               NOTIFY rotateChanged)

    // Fisheye crop of the main video (Dome grid): enabled, fov, yaw, pitch, roll, left,
    // right, bottom, top. See BaseLayer::FisheyeCrop.
    Q_PROPERTY(QVariantMap fisheyeCrop
                   READ fisheyeCrop
                       WRITE setFisheyeCrop
                           NOTIFY fisheyeCropChanged)

    Q_PROPERTY(QVector3D translate
                   MEMBER m_translate
                       READ translate
                           WRITE setTranslate
                               NOTIFY translateChanged)

    Q_PROPERTY(double planeWidth
                   MEMBER m_planeWidth
                       READ planeWidth
                           WRITE setPlaneWidth
                               NOTIFY planeChanged)

    Q_PROPERTY(double planeHeight
                   MEMBER m_planeHeight
                       READ planeHeight
                           WRITE setPlaneHeight
                               NOTIFY planeChanged)

    Q_PROPERTY(double planeElevation
                   MEMBER m_planeElevation
                       READ planeElevation
                           WRITE setPlaneElevation
                               NOTIFY planeChanged)

    Q_PROPERTY(double planeDistance
                   MEMBER m_planeDistance
                       READ planeDistance
                           WRITE setPlaneDistance
                               NOTIFY planeChanged)

    // Main video plane placement beyond elevation/distance, like a flat layer's: azimuth
    // (degrees, turning the plane around the dome's vertical axis) and horizontal/vertical
    // offsets (cm) along the plane's own axes. Synced to the nodes with the other plane values.
    Q_PROPERTY(double planeAzimuth
                   READ planeAzimuth
                       WRITE setPlaneAzimuth
                           NOTIFY planeChanged)

    Q_PROPERTY(double planeHorizontal
                   READ planeHorizontal
                       WRITE setPlaneHorizontal
                           NOTIFY planeChanged)

    Q_PROPERTY(double planeVertical
                   READ planeVertical
                       WRITE setPlaneVertical
                           NOTIFY planeChanged)

    Q_PROPERTY(int planeConsiderAspectRatio
                   MEMBER m_planeConsiderAspectRatio
                       READ planeConsiderAspectRatio
                           WRITE setPlaneConsiderAspectRatio
                               NOTIFY planeChanged)

    Q_PROPERTY(int surfaceTransitionTime
                   MEMBER m_surfaceTransitionTime
                       READ surfaceTransitionTime
                           WRITE setSurfaceTransitionTime
                               NOTIFY surfaceTransitionTimeChanged)

    Q_PROPERTY(bool surfaceTransitionOnGoing
                   MEMBER m_surfaceTransitionOnGoing
                       READ surfaceTransitionOnGoing
                           WRITE setSurfaceTransitionOnGoing
                               NOTIFY surfaceTransitionOnGoingChanged)

    Q_PROPERTY(PlayListModel *playlistModel
                   READ playlistModel
                       WRITE setPlaylistModel
                           NOTIFY playlistModelChanged)

    PlayListModel *playlistModel();
    void setPlaylistModel(PlayListModel *model);

    Q_PROPERTY(PlaySectionsModel *playSectionsModel
                   READ playSectionsModel
                       WRITE setPlaySectionsModel
                           NOTIFY playSectionsModelChanged)

    PlaySectionsModel *playSectionsModel();
    void setPlaySectionsModel(PlaySectionsModel *model);

    Q_PROPERTY(QVariantList audioDevices
                   READ audioDevices
                       WRITE setAudioDevices
                           NOTIFY audioDevicesChanged)

    QVariantList audioDevices() const;
    void setAudioDevices(QVariantList devices);

    Q_PROPERTY(QStringList recentMediaFiles
                   READ recentMediaFiles
                       WRITE setRecentMediaFiles
                           NOTIFY recentMediaFilesChanged)

    QStringList recentMediaFiles() const;
    void setRecentMediaFiles(QStringList list);

    Q_PROPERTY(QStringList recentPlaylists
                   READ recentPlaylists
                       WRITE setRecentPlaylists
                           NOTIFY recentPlaylistsChanged)

    QStringList recentPlaylists() const;
    void setRecentPlaylists(QStringList list);

    QString mediaTitle();
    QString separateAudioFile();

    // Raw mpv handle for read-only telemetry collection by NodeTelemetryManager's
    // master row (nullptr before initialization). mpv's client API is thread-safe.
    mpv_handle *telemetryHandle() const { return mpv; }

    double position();
    void setPosition(double value);

    double remaining();
    double duration();

    bool pause();
    void setPause(bool value);

    bool nodesLoadReady() const;
    QStringList nodesLoadWaiting() const;
    QStringList nodesLoadFailed() const;
    QStringList nodesTimingWarnings() const;
    int nodesLoadCount() const;
    bool nodesLoadTimedOut() const;

    bool autoPlay();
    void setAutoPlay(bool value);

    double speed();
    void setSpeed(double factor);

    int volume();
    void setVolume(int value);

    bool mute();
    void setMute(bool value);

    int chapter();
    void setChapter(int value);

    int audioId();
    void setAudioId(int value);

    int subtitleId();
    void setSubtitleId(int value);

    int contrast();
    void setContrast(int value);

    int brightness();
    void setBrightness(int value);

    int gamma();
    void setGamma(int value);

    int saturation();
    void setSaturation(int value);

    double watchPercentage();
    void setWatchPercentage(double value);

    bool loggingEnabled() const;
    void setLoggingEnabled(bool enabled);

    bool performanceMetricsEnabled() const;
    void setPerformanceMetricsEnabled(bool enabled);

    QVariantMap performanceStats() const;

    bool hwDecoding();
    void setHWDecoding(bool value);

    bool syncVolumeVisibilityFading();
    void setSyncVolumeVisibilityFading(bool value);

    int visibility();
    void setVisibility(int value);

    int eofMode();
    void setEofMode(int value);

    int stereoscopicMode();
    void setStereoscopicMode(int value);

    int gridToMapOn();
    void setGridToMapOn(int value);

    double rotationSpeed();
    void setRotationSpeed(double value);

    double radius();
    void setRadius(double value);

    double fov();
    void setFov(double value);

    double angle();
    void setAngle(double value);

    QVector3D rotate();
    void setRotate(QVector3D value);

    QVariantMap fisheyeCrop() const;
    // Sets the keys present in m, keeps the others.
    void setFisheyeCrop(const QVariantMap &m);
    Q_INVOKABLE void setFisheyeCropValue(const QString &key, const QVariant &value);
    const BaseLayer::FisheyeCrop &fisheyeCropData() const;
    void setFisheyeCropData(const BaseLayer::FisheyeCrop &c);
    // The FisheyeProjection windows of an SGCT config file (see FisheyeCropUtils).
    Q_INVOKABLE QVariantList fisheyeWindowsInSgctConfig(const QUrl &file) const;

    QVector3D translate();
    void setTranslate(QVector3D value);

    double planeWidth();
    void setPlaneWidth(double value, bool updatePlane = true);

    double planeHeight();
    void setPlaneHeight(double value, bool updatePlane = true);

    double planeElevation();
    void setPlaneElevation(double value);

    double planeDistance();
    void setPlaneDistance(double value);

    double planeAzimuth();
    void setPlaneAzimuth(double value);

    double planeHorizontal();
    void setPlaneHorizontal(double value);

    double planeVertical();
    void setPlaneVertical(double value);

    // Main video plane placement as saved in C-Play files: the current values, putting the
    // plane at saved values, and back to the startup values of the grid settings.
    PlayListItemData::PlanePlacement currentPlanePlacement() const;
    void applyPlanePlacement(const PlayListItemData::PlanePlacement &placement);
    Q_INVOKABLE void resetPlanePlacement();

    int planeConsiderAspectRatio();
    void setPlaneConsiderAspectRatio(int value);

    int surfaceTransitionTime();
    void setSurfaceTransitionTime(int value);

    bool surfaceTransitionOnGoing();
    void setSurfaceTransitionOnGoing(bool value);

    QVariant getAudioDeviceList();
    void updateAudioDeviceList();

    MpvObject(QQuickItem *parent = 0);
    virtual ~MpvObject();

    TracksModel *audioTracksModel() const;
    TracksModel* subtitleTracksModel() const;

    PlayListModel *getPlayListModel() const;
    PlaySectionsModel *getPlaySectionsModel() const;

    Q_INVOKABLE void updateAudioOutput();
    Q_INVOKABLE void enableAudioOnNodes(bool enabled);
    Q_INVOKABLE void setLoadAudioInVidFolder(bool enabled);
    Q_INVOKABLE QString checkAndCorrectPath(const QString &filePath, const QStringList &searchPaths);
    // guessGridMode: set the grid from the video size once it is known (a dropped media file).
    Q_INVOKABLE void loadFile(const QString &file, bool updateLastPlayedFile = true, bool guessGridMode = false);
    // Reads the stereoscopic 3D tag of file off the GUI thread and emits layoutProbed() with
    // the stereo mode it stands for, or -1 when the file has none. guessGridMode: also with
    // the grid mode guessed from the video size, or -1 when the size gives no hint or guessing
    // is turned off.
    Q_INVOKABLE void probeLayoutForFile(const QString &file, bool guessGridMode);
    // Sets a stereo mode nobody chose for the file being loaded: its 3D tag still replaces it.
    Q_INVOKABLE void setDefaultStereoscopicMode(int value);
    // The stereo and grid mode last shown for a recent media file: {stereo, grid}, or an
    // empty map when none is remembered for it.
    Q_INVOKABLE QVariantMap recentMediaLayout(const QString &file) const;
    // Loads a recent media file with the layout last shown for it. A playlist or C-Play
    // file is loaded as it is (it has its own modes). Returns false, loading nothing, for
    // a media file with no remembered layout.
    Q_INVOKABLE bool loadRecentMediaFile(const QString &file);
    Q_INVOKABLE void loadMultiVideo(const QString &jsonPath, bool updateLastPlayedFile = true);
    // Adds the file at row index of the playlist, or appends it when index is out of range.
    // Returns the row the file landed on, or -1 when it could not be loaded.
    // guessGridMode: a media file gets its grid from the video size the first time it is played.
    Q_INVOKABLE int addFileToPlaylist(const QString &file, int index = -1, bool guessGridMode = false);
    Q_INVOKABLE void clearPlaylist();
    Q_INVOKABLE void setLoadedAsCurrentEditItem();
    Q_INVOKABLE void loadSection(int playSectionsIndex);
    Q_INVOKABLE void loadItem(int playListIndex, bool updateLastPlayedFile = true);
    Q_INVOKABLE QUrl getOverlayFileUrl() const;
    // The loaded global configuration files, or those of another data/mpv-conf folder.
    Q_INVOKABLE QString getReadableExternalConfiguration(const QString &folder = QString());
    Q_INVOKABLE QVariant command(const QVariant &params, bool debug = false);
    Q_INVOKABLE QVariant getProperty(const QString &name, bool debug = false);
    Q_INVOKABLE int setProperty(const QString &name, const QVariant &value, bool debug = false);
    Q_INVOKABLE void togglePlayPause();
    Q_INVOKABLE void clearRecentMediaFilelist();
    Q_INVOKABLE void clearRecentPlaylist();
    Q_INVOKABLE void performRewind();
    Q_INVOKABLE void seek(int timeInSec);
    // Fade to here: fades everything to black (SyncVariables::blackFade, not the visibility, so
    // no background shows) and the audio out (see PlaybackSettings::fadeToHereAudio), seeks to
    // seconds, waits until the master and the nodes show that time, plays (only if it played
    // before) and fades up again, with the short PlaybackSettings::fadeToHereDuration. Called
    // again while it fades out or waits, it seeks to the new time instead; while it fades up,
    // it starts over.
    Q_INVOKABLE void fadeToPosition(double seconds);
    // The same to the start of a section: the section is loaded (as loadSection()) while all
    // is black, instead of a plain seek.
    Q_INVOKABLE void fadeToSection(int playSectionsIndex);
    // Stops fadeToPosition() where it is: a part faded to black becomes the same visibility, and
    // the volume stays as it is. For the user's own fades, play/pause and loads.
    Q_INVOKABLE void cancelFadeToHere();
    bool fadeToHereActive() const;
    Q_INVOKABLE static void mpvEvents(void *ctx);
    Q_INVOKABLE void eventHandler();
    Q_INVOKABLE void performSurfaceTransition();
    Q_INVOKABLE void setSubtitleFont(const QString& subFont);
    Q_INVOKABLE void setSubtitleFontSize(int subSize);
    Q_INVOKABLE void setSubtitleTextureSize(int width, int height);
    Q_INVOKABLE void setSubtitleAlignment(int alignment);
    Q_INVOKABLE QString setSubtitleColor(const QColor& subColor);
    Q_INVOKABLE void setSubtitleRelativePlaneElevation(double value);
    Q_INVOKABLE bool renderApiOpenglNextSupported() const;
    Q_INVOKABLE void setSubtitleRelativePlaneDistance(double value);
    Q_INVOKABLE void onFrameSwapped();

    // Set the render API type from command line (--mpvapi)
    Q_INVOKABLE void setRenderApiFromCommandLine(const QString &apiType);
    Q_INVOKABLE bool commandLineApiOverride() const;
    Q_INVOKABLE int commandLineApiType() const;

    void updatePlaybackThresholdSettings();
    void updateFrameSyncSettings();
    void applyFrameSyncCorrection(double masterPos, double slavePos, double baseSpeed);

    // FBO texture access for LayersRendererQtItem
    unsigned int fboTextureId() const;
    int fboWidth() const;
    int fboHeight() const;

    // PlaneGrid for flat/plane rendering in LayersRendererQtOpenGLObject
    void drawPlane() const;
    bool hasPlane() const;
    void updatePlane();
    // Render thread: the OpenGL context of this window goes away. The player continues at the same
    // position as soon as a view has a new one.
    void releaseGraphics(QQuickWindow *window);
    
Q_SIGNALS:
    void standbyChanged();
    void preparedSectionsChanged();
    void mediaTitleChanged();
    void positionChanged();
    void durationChanged();
    void remainingChanged();
    void speedChanged();
    void volumeChanged();
    void volumeUpdate(int);
    void muteChanged();
    void pauseChanged();
    void nodesLoadReadyChanged();
    void autoPlayChanged();
    void chapterChanged();
    void audioIdChanged();
    void subtitleIdChanged();
    void contrastChanged();
    void brightnessChanged();
    void gammaChanged();
    void saturationChanged();
    void fileStarted();
    void fileLoaded();
    void sectionLoaded(int);
    void endFile(QString reason);
    void playlistLoadFailed(QString path);
    void layoutProbed(QString file, int gridMode, int stereoMode);
    void watchPercentageChanged();
    void loggingEnabledChanged();
    void performanceMetricsEnabledChanged();
    void performanceStatsChanged();
    void ready();
    void audioTracksModelChanged();
    void subtitleTracksModelChanged();
    void hwDecodingChanged();
    void stereoscopicModeChanged();
    void syncVolumeVisibilityFadingChanged();
    void visibilityChanged();
    void eofModeChanged();
    void gridToMapOnChanged();
    void resetOrientation();
    void rotationSpeedChanged();
    void radiusChanged();
    void fovChanged();
    void angleChanged();
    void rotateChanged();
    void fisheyeCropChanged();
    void translateChanged();
    void planeChanged();
    void surfaceTransitionTimeChanged();
    void surfaceTransitionOnGoingChanged();
    void playlistModelChanged();
    void playSectionsModelChanged();
    void audioDevicesChanged();
    void audioOutputChanged();
    void recentPlaylistsChanged();
    void recentMediaFilesChanged();
    void youtubePlaylistLoaded();
    void surfaceTransitionPerformed();
    void fadeVolumeDown();
    void fadeVolumeUp();
    void fadeImageDown();
    void fadeImageUp();
    void rewind();
    void fadeDownTheRewind();
    void fadeToHereActiveChanged();
    // fadeToPosition() starts: other fades of the main video stop.
    void fadeToHereStarted();

private:
    PlayListItem *loadMediaFileDescription(const QString &file);
    bool loadJSONPlayList(const QString &file, bool updateLastPlayedFile);
    void resetFileSelection();
    void loadUniviewPlaylist(const QString &file, bool updateLastPlayedFile = true);

    void loadItem(PlayListItemData itemData, bool updateLastPlayedFile = true, QString flag = QStringLiteral("replace"));
    void applyGuessedGridMode();

    struct SecondDeck;
    std::unique_ptr<SecondDeck> m_deck;
    int seekPrepared(int id, int section, std::optional<double> position);
    void deckTick();
    void resetDeck(bool failed = false);
    void renderSecondDeck(QOpenGLFramebufferObject *target, QOpenGLTextureBlitter &blitter);
    bool createRenderContext(mpv_handle *handle, mpv_render_context **context, MpvGlSync::FenceTracker &fences);
    void applyItem(const PlayListItemData& itemData, bool updateLastPlayedFile);
    void applySection(int index, bool seek);
    mpv_handle *mpv;
    // The player's values that are read often: by QML bindings, the control API and the event
    // feed ten times a second. Asking mpv makes the GUI thread wait whenever the player is busy.
    // Kept up to date by eventHandler() and setProperty(). Any thread, with the mutex.
    mutable std::mutex m_playerValuesMutex;
    QVariantHash m_playerValues;
    // The next position that mpv reports can be from before the seek.
    bool m_checkNextPosition = false;
    QVariant playerValue(const QString &name) const;
    void setPlayerValue(const QString &name, const QVariant &value);
    void readPlayerValue(const QString &name);
    void readPlayerValues();
    mpv_render_context *mpv_gl;
    // mpv's per-frame vsync fences, which libmpv never deletes itself (see utils/mpvglsync.h).
    MpvGlSync::FenceTracker m_mpvFences;
    // Set by releaseGraphics() until a view has a new context: where to continue, or negative when
    // nothing was loaded. Guarded by m_renderMutex.
    std::optional<double> m_resumeAt;
    QStringList m_loadCommand; // the last one, for resumeAfterGraphicsLoss()
    std::optional<bool> m_pausedBeforeResume; // until that file is loaded
    void resumeAfterGraphicsLoss();
    std::list<GpuPlayerSlot> m_playerSlots; // one per drawing context, until both are freed
    QOpenGLFramebufferObject* mpv_fbo;
    std::vector<MpvView*> mpv_views;
    // The view whose OpenGL context mpv_gl was created in.
    MpvView* m_contextView = nullptr;
    // Recursive + mutable so it can be locked from const getters and from
    // addView()/removeView() without risking self-deadlock when those are
    // reached from an already-locked call stack (e.g. updatePlane()).
    mutable std::recursive_mutex m_renderMutex;
    std::atomic<bool> m_fboReady = false;

    friend class MpvRenderer;
    friend class MpvView;
    friend class LayersRendererQtOpenGLObject;

    void addView(MpvView* view);
    void removeView(MpvView* view);
    MpvView* primaryView() const;
    static void mpvRedraw(void* ctx);

    void sectionPositionCheck(double position);

    TracksModel *m_audioTracksModel;
    std::vector<Track> m_audioTracks;

    TracksModel *m_subtitleTracksModel;
    std::vector<Track> m_subtitleTracks;

    QList<int> m_secondsWatched;
    double m_watchPercentage = 0.0;
    double m_rotationSpeed;
    double m_radius;
    double m_fov;
    double m_angle;
    QVector3D m_rotate;
    BaseLayer::FisheyeCrop m_fisheyeCrop;
    QVector3D m_translate;
    double m_planeWidth;
    double m_planeHeight;
    double m_planeElevation;
    double m_planeDistance;
    double m_planeAzimuth = 0.0;
    double m_planeHorizontal = 0.0;
    double m_planeVertical = 0.0;
    // True while the plane placement comes from the loaded C-Play file (see loadItem).
    bool m_planePlacedByFile = false;
    int m_planeConsiderAspectRatio;
    int m_surfaceTransitionTime;
    bool m_surfaceTransitionOnGoing;
    double m_lastSetPosition = 0.0;
    FrameSyncController m_frameSyncController;
    PlayListModel *m_playlistModel;
    PlaySectionsModel *m_playSectionsModel;
    int m_currentSectionsIndex;
    PlayListItemData::Section m_currentSection;
    QString m_loadedFileStructure;
    // The standalone media file shown now, whose stereo/grid mode is remembered in the
    // recent media list as it changes; empty for playlist items and C-Play files.
    QString m_layoutRememberFile;
    QString m_separateAudioFile;
    QString m_multiVideoConfigPath;  // Stores cplaymulti file path for SaveAsCPlayFile dialog
    double m_startTime = -1.0;
    double m_endTime = -1.0;
    bool m_eofHandled = false;
    void handleEndOfFile();
    void syncPlayingSection();
    QVariantList m_audioDevices;
    int m_videoWidth = 0;
    int m_videoHeight = 0;
    int m_pendingVideoWidth = 0;
    int m_pendingVideoHeight = 0;
    // The stereoscopic 3D tag of the video (StereoTag). A file loaded without a stereo mode of
    // its own waits for its tag, which is known once its first frame is decoded.
    enum class StereoTagWait { None, Loading, Started };
    StereoTagWait m_stereoTagWait = StereoTagWait::None;
    // The mode a tag replaced, for the next file that has neither a tag nor a mode. -1: none.
    int m_stereoModeBeforeTag = -1;
    StereoTag::FrameFit m_frameFit;
    // Fits the video to the render target and applies its tag. Returns the tag, if known yet.
    std::optional<StereoTag::Tag> updateStereoTag();
    void applyStereoTag(const StereoTag::Tag &tag);
    void applyStereoscopicMode(int value);
    // Armed when a dropped media file is loaded, consumed by the first video reconfig.
    bool m_guessGridModeOnVideoReconfig = false;
    QPointer<PlayListItem> m_gridGuessPlaylistItem;
    bool m_syncVolumeVisibilityFading;
    bool m_autoPlay;
    // A play asked for while the nodes load the main video, done once they have it.
    bool m_playWhenNodesReady = false;

    // Fade to here (fadeToPosition()), on the GUI thread.
    enum class FadeToHereStage { Idle, FadeOut, Seek, FadeIn };
    void fadeToHereTick();
    void fadeToHereSeek();
    void fadeToHereFadeIn();
    void setFadeToHereStage(FadeToHereStage stage);
    FadeToHereStage m_fthStage = FadeToHereStage::Idle;
    QTimer *m_fthTimer = nullptr;
    QElapsedTimer m_fthClock;      // since the stage began
    qint64 m_fthStageMs = 0;       // length of the fade of the stage
    double m_fthTarget = 0.0;
    int m_fthSeekId = 0;
    bool m_fthAudio = true;        // the volume fades too
    bool m_fthWasPaused = false;   // paused when it began: stays paused at the new time
    int m_fthSection = -1;         // section to load at the seek (fadeToSection()), -1: none
    void startFadeToHere(double seconds, int section);
    int m_fthVisibilityLevel = 100; // the visibility it plays at
    int m_fthVolumeLevel = 100;    // what the volume fades up to
    float m_fthFromBlack = 1.f;    // where the fade starts (SyncVariables::blackFade)
    int m_fthFromVolume = 0;
    bool m_fthInternal = false;    // setPause() calls of the sequence itself

    // Flags the main video file for the nodes, with a new load id the nodes report back on.
    void syncMainVideoLoad(const QString& mediaFile, const QString& overlayFile = {});
    // Sends the file name of the current audio track to the nodes (node media folders).
    void syncAudioTrackFile();

    // Command-line API override
    bool m_apiOverrideFromCommandLine = false;
    int m_commandLineApiType = -1;  // -1 = not set, 0 = OpenGL, 1 = OpenGL-NexT

    // Logging settings (Settings > Logging)
    bool m_loggingEnabled = false;
    std::string m_mpvLogLevel;    // mpv log level requested for both main players
    int m_generalLogFileId = -1;  // LogFileWriter id of data/log/cplay_general.log while general logging is on
    bool m_performanceMetricsEnabled = false;
    QTimer *m_perfTimer = nullptr;
    QVariantMap m_performanceStats;
    int64_t m_frameDropBaseline = 0;
    int64_t m_decoderFrameDropBaseline = 0;

    mutable std::unique_ptr<PlaneGrid> m_planeGrid;
    mutable float m_planeGridWidth = 0.f;
    mutable float m_planeGridHeight = 0.f;
    float m_planeGridPendingWidth = 0.f;
    float m_planeGridPendingHeight = 0.f;
    mutable bool m_planeGridDirty = true;

    void loadTracks(bool fileJustLoaded = false);
    void updateRecentLoadedMediaFiles(QString path);
    // False for playlists and C-Play files, which carry their own stereo/grid mode.
    static bool isPlainMediaFile(const QString &file);
    // Saves the current stereo/grid mode for m_layoutRememberFile, if set.
    void rememberMediaLayout();
    // Drops remembered layouts of files no longer in the recent media list.
    void pruneRecentMediaLayouts(QStringList layouts) const;
    void updateRecentLoadedPlaylists(QString path);
    QString md5(const QString &str);

    // Logging / performance metrics (Settings > Logging)
    void applyGeneralLogging();
    void requestLogMessages(const std::string &level);
    void updatePerformanceStats();
};

class MpvView;

// Links an MpvView to its renderer, which Qt destroys on the render thread after the item.
// The renderer holds the mutex while it uses the view; ~MpvView, MpvView::setMpvObject() and
// ~MpvObject take it to detach, so the view (and its MpvObject) are not destroyed or swapped
// while the renderer uses them.
struct MpvViewLink {
    std::mutex mutex;
    MpvView *view = nullptr;
    bool preview = false;
};

class MpvView : public QQuickFramebufferObject {
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(MpvObject* mpvObject READ mpvObject WRITE setMpvObject NOTIFY mpvObjectChanged)
    Q_PROPERTY(int renderingPriority READ renderingPriority WRITE setRenderingPriority NOTIFY renderingPriorityChanged)

public:
    MpvView(QQuickItem* parent = 0);
    ~MpvView() override;
    Renderer* createRenderer() const override;

    MpvObject* mpvObject() const;
    void setMpvObject(MpvObject* mpv);

    QOpenGLFramebufferObject* fboObject() const;

    int renderingPriority() const;
    void setRenderingPriority(int rp);

Q_SIGNALS:
    void mpvObjectChanged();
    void renderingPriorityChanged();

protected:
    MpvView(QQuickItem *parent, bool preview);

private:
    friend class MpvRenderer;
    friend class MpvObject;  // Allow MpvObject to access obj for onFrameSwapped

    QOpenGLFramebufferObject* fbo;
    MpvObject* obj;
    int m_renderingPriority;
    std::shared_ptr<MpvViewLink> m_link;

};

// A read-only view of the paused deck. Never used as a program or output view.
class PreparedVideoView : public MpvView {
    Q_OBJECT
    QML_ELEMENT
public:
    explicit PreparedVideoView(QQuickItem *parent = nullptr) : MpvView(parent, true) {}
};

class MpvRenderer : public QQuickFramebufferObject::Renderer {
public:
    MpvRenderer(std::shared_ptr<MpvViewLink> link);
    ~MpvRenderer();

    // The view is only used while holding m_link->mutex; it is null once the view is gone.
    std::shared_ptr<MpvViewLink> m_link;

    // This function is called when a new FBO is needed.
    // This happens on the initial frame.
    QOpenGLFramebufferObject* createFramebufferObject(const QSize& size);

    void render();

private:
    // The VAO belongs to this view's GL context and must die on its render thread.
    QOpenGLTextureBlitter m_blitter;
};

#endif // MPVOBJECT_H
