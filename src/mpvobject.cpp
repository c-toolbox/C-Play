/*
 * SPDX-FileCopyrightText:
 * 2021-2026 Erik Sunden <eriksunden85@gmail.com>
 * 2020 George Florea Bănuș <georgefb899@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma warning(disable : 4996)

#include "mpvobject.h"
#include "utils/guardedthread.h"
#include "_debug.h"
#include "application.h"
#include "audiosettings.h"
#include "gridsettings.h"
#include "imagesettings.h"
#include "locationsettings.h"
#include "loggingsettings.h"
#include "playbacksettings.h"
#include "playlistitem.h"
#include "playlistsettings.h"
#include "presentationsettings.h"
#include "subtitlesettings.h"
#include "userinterfacesettings.h"
#include "track.h"
#include "tracksmodel.h"
#include "audio/jackroutemirror.h"
#include "layers/textlayer.h"
#include "ndi/ndisendermodel.h"
#include "telemetry/nodeloaderverifier.h"
#ifdef MOVIE_PREVIEW_SUPPORT
#include "webrtc/moviepreviewstreamer.h"
#endif
#include "utils/autosave.h"
#include "utils/documentvalidation.h"
#include "utils/fisheyecrop.h"
#include "utils/logfilewriter.h"
#include "utils/mainvideoclock.h"
#include "utils/mediasizeprobe.h"
#include "utils/nodemediafolder.h"
#include "utils/pathutils.h"
#include "utils/showpackage.h"
#include "utils/textencoding.h"
#include <algorithm>
#include <cmath>
#include <format>
#include <iostream>
#include <limits>
#include <thread>
#include <utility>
#ifdef MULTI_VIDEO_LAYER
#include <nlohmann/json.hpp>
#include <QFile>
#include <sgct/sgct.h>
#endif

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QColor>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QObject>
#include <QOpenGLContext>
#include <QQuickOpenGLUtils>
#include <QOpenGLFramebufferObject>
#include <QOpenGLExtraFunctions>
#include <QProcess>
#include <QQuickWindow>
#include <QStandardPaths>
#include <QtGlobal>
#ifdef CPLAY_PLAYBACK_TESTS
#include "../tests/clusterplayback.h"
#endif

static void *get_proc_address_mpv(void *ctx, const char *name) {
    Q_UNUSED(ctx)

    if (!name)
        return nullptr;

    QOpenGLContext *glctx = QOpenGLContext::currentContext();
    if (!glctx)
        return nullptr;

    return reinterpret_cast<void *>(glctx->getProcAddress(QByteArray(name)));
}

// The values MpvObject keeps (see m_playerValues). They must be observed below.
static const QStringList &keptPlayerValues() {
    static const QStringList names{QStringLiteral("time-pos"), QStringLiteral("duration"), QStringLiteral("pause"),
                                   QStringLiteral("volume"), QStringLiteral("mute"), QStringLiteral("speed"),
                                   QStringLiteral("aid"), QStringLiteral("media-title")};
    return names;
}

static void observePlayer(mpv_handle *mpv) {
    mpv_observe_property(mpv, 0, "audio-device-list", MPV_FORMAT_NODE);
    mpv_observe_property(mpv, 0, "media-title", MPV_FORMAT_STRING);
    mpv_observe_property(mpv, 0, "time-pos", MPV_FORMAT_DOUBLE);
    mpv_observe_property(mpv, 0, "time-remaining", MPV_FORMAT_DOUBLE);
    mpv_observe_property(mpv, 0, "duration", MPV_FORMAT_DOUBLE);
    mpv_observe_property(mpv, 0, "volume", MPV_FORMAT_INT64);
    mpv_observe_property(mpv, 0, "mute", MPV_FORMAT_FLAG);
    mpv_observe_property(mpv, 0, "speed", MPV_FORMAT_DOUBLE);
    mpv_observe_property(mpv, 0, "pause", MPV_FORMAT_FLAG);
    mpv_observe_property(mpv, 0, "chapter", MPV_FORMAT_INT64);
    mpv_observe_property(mpv, 0, "aid", MPV_FORMAT_INT64);
    mpv_observe_property(mpv, 0, "sid", MPV_FORMAT_INT64);
    mpv_observe_property(mpv, 0, "secondary-sid", MPV_FORMAT_INT64);
    mpv_observe_property(mpv, 0, "contrast", MPV_FORMAT_INT64);
    mpv_observe_property(mpv, 0, "brightness", MPV_FORMAT_INT64);
    mpv_observe_property(mpv, 0, "gamma", MPV_FORMAT_INT64);
    mpv_observe_property(mpv, 0, "saturation", MPV_FORMAT_INT64);
    mpv_observe_property(mpv, 0, "track-list", MPV_FORMAT_NODE);
    mpv_observe_property(mpv, 0, "video-params", MPV_FORMAT_NODE);
    mpv_observe_property(mpv, 0, "sub-text", MPV_FORMAT_STRING);
}

// Forwards an MPV_EVENT_LOG_MESSAGE to the application log. The second main player
// prefixes its messages, since it is not the one on air while it is drained by deckTick().
static void logMpvMessage(const mpv_event *event, const char *prefix = "") {
    if (event->event_id != MPV_EVENT_LOG_MESSAGE || !event->data)
        return;
    const auto *message = static_cast<const mpv_event_log_message *>(event->data);
    switch (message->log_level) {
    case MPV_LOG_LEVEL_FATAL:
        sgct::Log::Error(std::format("{}FATAL: {}", prefix, message->text));
        break;
    case MPV_LOG_LEVEL_ERROR:
        sgct::Log::Error(std::format("{}{}", prefix, message->text));
        break;
    case MPV_LOG_LEVEL_WARN:
        sgct::Log::Warning(std::format("{}{}", prefix, message->text));
        break;
    case MPV_LOG_LEVEL_INFO:
    case MPV_LOG_LEVEL_V:
        sgct::Log::Info(std::format("{}{}", prefix, message->text));
        break;
    case MPV_LOG_LEVEL_DEBUG:
        sgct::Log::Debug(std::format("{}{}", prefix, message->text));
        break;
    default:
        break;
    }
}

static constexpr const char *StandbyLogPrefix = "Standby player: ";

// Empties the second player's event queue, logging its messages and dropping the rest.
static void drainStandbyEvents(mpv_handle *handle) {
    if (!handle)
        return;
    for (;;) {
        const mpv_event *event = mpv_wait_event(handle, 0);
        if (event->event_id == MPV_EVENT_NONE)
            break;
        logMpvMessage(event, StandbyLogPrefix);
    }
}

// An option for loadfile. %<bytes>% quotes the value, as titles and paths can hold commas, which
// separate the options: without it mpv refuses the whole command, and nothing is loaded.
static QString loadOption(const char *name, const QString &value) {
    return QStringLiteral("%1=%%2%%3").arg(QLatin1String(name), QString::number(value.toUtf8().size()), value);
}

static QStringList mediaCommand(const PlayListItemData &itemData, const QString &flag, double start = -1) {
    // Apply list audio file override if enabled
    QString audioFile = (itemData.useListAudioFile() && !itemData.listAudioFile().isEmpty())
        ? itemData.listAudioFile()
        : itemData.separateAudioFile();

    QStringList optionsList;

    if (itemData.separateOverlayFile() != QStringLiteral("")) {
        optionsList << loadOption("external-file", itemData.separateOverlayFile());
    }

    if (!audioFile.isEmpty()) {
        optionsList << loadOption("audio-file", audioFile);
    }

    if (itemData.mediaTitle() != QStringLiteral("")) {
        optionsList << loadOption("force-media-title", itemData.mediaTitle());
    }

    if (start >= 0)
        optionsList << QStringLiteral("start=") + QString::number(start, 'f', 6);

    const QString options = optionsList.join(QStringLiteral(","));

    QStringList newCommand = QStringList() << QStringLiteral("loadfile") << itemData.mediaFile() << flag;

#if MPV_CLIENT_API_VERSION >= MPV_MAKE_VERSION(2, 3)
    newCommand << QStringLiteral("0");
#endif
    newCommand << options;

    return newCommand;
}

struct MpvObject::SecondDeck {
    enum Stage { Idle, Loading, Ready, Fading, Failed };
    Stage stage = Idle;
    int id = 0, index = -1, section = -1, audio = -1, seekFromId = 0;
    double start = 0, rangeStart = 0, rangeEnd = 0, mediaDuration = 0;
    bool seekable = false;
    QPointer<PlayListItem> item;
    PlayListItemData data;
    QElapsedTimer clock;
    QTimer timer;
    int duration = 0, volume = 0;
    qint64 lastPublish = 0;
    bool started = false, restarted = false;
    int64_t entry = -1;
    // Each player keeps its JACK client name; the names trade places at Take with the players.
    std::string liveJackName = "cplay-main", jackName = "cplay-main-b";

    // GL state is used under m_renderMutex. These resources trade places with
    // the live player's at Take, so neither decoder needs to reopen or seek.
    mpv_handle *handle = nullptr;
    mpv_render_context *gl = nullptr;
    MpvGlSync::FenceTracker fences;
    QOpenGLFramebufferObject *fbo = nullptr;
    StereoTag::FrameFit frameFit;
    std::vector<MpvView*> previews;
    QSize size;
    bool initFailed = false, rendered = false;
    float progress = 1.f;
};

MpvObject::MpvObject(QQuickItem *parent)
    : QQuickItem(parent), 
    m_deck(std::make_unique<SecondDeck>()),
    mpv{mpv_create()}, 
    mpv_gl(nullptr),
    mpv_fbo(nullptr),
    m_audioTracksModel(new TracksModel(this)), 
    m_subtitleTracksModel(new TracksModel(this)),
    m_playlistModel(new PlayListModel(this)), 
    m_playSectionsModel(new PlaySectionsModel(this)), 
    m_currentSectionsIndex(-1), 
    m_currentSection(QStringLiteral(""), 0, 0, 0), 
    m_loadedFileStructure(QStringLiteral("")) 
{
    if (!mpv)
        throw std::runtime_error("could not create mpv context");

    connect(m_playSectionsModel, &PlaySectionsModel::playingSectionChanged, this, &MpvObject::syncPlayingSection);

    mpv_set_option_string(mpv, "vo", "libmpv");
    mpv::qt::set_frame_timing(mpv);
    mpv_set_option_string(mpv, "jack-name", "cplay-main");

    const bool cliLogging = !SyncHelper::instance().configuration.logFile.empty()
                            || !SyncHelper::instance().configuration.logLevel.empty();
    if (cliLogging) {
        mpv_set_option_string(mpv, "terminal", "yes");
        mpv_set_option_string(mpv, "msg-level", "all=v");
        requestLogMessages(SyncHelper::instance().configuration.logLevel);
    }

    // General logging (Settings > Logging). Command-line --loglevel/--logfile take precedence at startup.
    m_loggingEnabled = cliLogging || LoggingSettings::generalLoggingEnabled();
    SyncHelper::instance().variables.generalLoggingEnabled = LoggingSettings::generalLoggingEnabled();
    if (!cliLogging) {
        applyGeneralLogging();
    }

    m_rotationSpeed = GridSettings::surfaceRotationSpeed();
    m_radius = GridSettings::surfaceRadius();
    m_fov = GridSettings::surfaceFov();
    m_angle = GridSettings::surfaceAngle();
    m_rotate = QVector3D(GridSettings::surfaceRotateX(), GridSettings::surfaceRotateY(), GridSettings::surfaceRotateZ());
    m_translate = QVector3D(GridSettings::surfaceTranslateX(), GridSettings::surfaceTranslateY(), GridSettings::surfaceTranslateZ());
    m_surfaceTransitionTime = GridSettings::surfaceTransitionTime();
    m_surfaceTransitionOnGoing = false;
    m_planeWidth = GridSettings::plane_Width_CM();
    m_planeHeight = GridSettings::plane_Height_CM();
    m_planeElevation = GridSettings::plane_Elevation_Degrees();
    m_planeDistance = GridSettings::plane_Distance_CM();
    m_planeAzimuth = GridSettings::plane_Azimuth_Degrees();
    m_planeHorizontal = GridSettings::plane_Horizontal_CM();
    m_planeVertical = GridSettings::plane_Vertical_CM();
    m_planeConsiderAspectRatio = GridSettings::plane_Calculate_Size_Based_on_Video();
    updatePlane();

    m_syncVolumeVisibilityFading = PlaybackSettings::syncVolumeVisibilityFading();
    m_autoPlay = PlaylistSettings::autoPlayOnLoad();

    SyncHelper::instance().variables.radius = m_radius;
    SyncHelper::instance().variables.fov = m_fov;
    SyncHelper::instance().variables.angle = m_angle;
    SyncHelper::instance().variables.rotateX = m_rotate.x();
    SyncHelper::instance().variables.rotateY = m_rotate.y();
    SyncHelper::instance().variables.rotateZ = m_rotate.z();
    SyncHelper::instance().variables.translateX = m_translate.x();
    SyncHelper::instance().variables.translateY = m_translate.y();
    SyncHelper::instance().variables.translateZ = m_translate.z();
    SyncHelper::instance().variables.planeWidth = m_planeWidth;
    SyncHelper::instance().variables.planeHeight = m_planeHeight;
    SyncHelper::instance().variables.planeElevation = m_planeElevation;
    SyncHelper::instance().variables.planeDistance = m_planeDistance;
    SyncHelper::instance().variables.planeAzimuth = m_planeAzimuth;
    SyncHelper::instance().variables.planeHorizontal = m_planeHorizontal;
    SyncHelper::instance().variables.planeVertical = m_planeVertical;
    SyncHelper::instance().variables.alpha = float(PlaybackSettings::visibility()) / 100.f;
   
    QString loadSubtitleInVidFolder = SubtitleSettings::loadSubtitleFileInVideoFolder() ? QStringLiteral("all") : QStringLiteral("no");
    setProperty(QStringLiteral("sub-auto"), loadSubtitleInVidFolder);
    setProperty(QStringLiteral("slang"), SubtitleSettings::preferredLanguage());
    SyncHelper::instance().variables.subtitleText = new TextLayer();
    SyncHelper::instance().variables.subtitleText->setPlaneAzimuth(m_planeAzimuth);
    SyncHelper::instance().variables.subtitleText->setPlaneHorizontal(m_planeHorizontal);
    SyncHelper::instance().variables.subtitleText->setPlaneVertical(m_planeVertical);
    
    setProperty(QStringLiteral("volume-max"), QStringLiteral("100"));
    setProperty(QStringLiteral("keep-open"), QStringLiteral("yes"));
    setLoadAudioInVidFolder(AudioSettings::loadAudioFileInVideoFolder());
    if (!AudioSettings::enableAudioOnMaster()) {
        setProperty(QStringLiteral("mute"), true);
    }
    readPlayerValues();
    setVolume(AudioSettings::volume());
    enableAudioOnNodes(AudioSettings::enableAudioOnNodes());

    setStereoscopicMode(ImageSettings::stereoModeForBackground());
    setGridToMapOn(ImageSettings::gridToMapOnForBackground());

    mpv::qt::load_configurations(mpv, QString::fromStdString(SyncHelper::instance().configuration.confAll),
                                 !SyncHelper::instance().configuration.logFile.empty() || !SyncHelper::instance().configuration.logLevel.empty());
    mpv::qt::load_configurations(mpv, QString::fromStdString(SyncHelper::instance().configuration.confMasterOnly),
                                 !SyncHelper::instance().configuration.logFile.empty() || !SyncHelper::instance().configuration.logLevel.empty());

    updateAudioDeviceList();

    observePlayer(mpv);

    if (mpv_initialize(mpv) < 0)
        throw std::runtime_error("could not initialize mpv context");

    readPlayerValues();
    MainVideoClock::instance().follow(mpv);
    mpv_set_wakeup_callback(mpv, MpvObject::mpvEvents, this);

    m_deck->timer.setTimerType(Qt::PreciseTimer);
    connect(&m_deck->timer, &QTimer::timeout, this, &MpvObject::deckTick);

    // Performance metrics (Settings > Logging), started after mpv is initialized.
    setPerformanceMetricsEnabled(LoggingSettings::performanceMetricsEnabled());

    connect(this, &MpvObject::fileLoaded, this, [this]() { loadTracks(true); });
    // A new file: the time to fade to belonged to the previous one.
    connect(this, &MpvObject::fileLoaded,
            this, &MpvObject::cancelFadeToHere);

    connect(&NodeLoaderVerifier::instance(), &NodeLoaderVerifier::mainVideoLoadChanged, this, [this]() {
        if (m_playWhenNodesReady && nodesLoadReady()) {
            sgct::Log::Info("All nodes have the main video loaded, starting the held playback");
            setPause(false);
        }
        Q_EMIT nodesLoadReadyChanged();
    });

    connect(this, &MpvObject::planeChanged,
            this, &MpvObject::updatePlane);

    connect(this, &MpvObject::stereoscopicModeChanged,
            this, &MpvObject::updatePlane);

    connect(this, &MpvObject::positionChanged, this, [this]() {
        // The event already updated these values. At a loop boundary mpv can be
        // waiting for this same GUI thread to schedule the first frame's redraw.
        const int pos = playerValue(QStringLiteral("time-pos")).toInt();
        const double length = duration();
        if (length <= 0.0) {
            return;
        }
        if (!m_secondsWatched.contains(pos)) {
            m_secondsWatched << pos;
            setWatchPercentage(m_secondsWatched.count() * 100 / length);
        }
    });

    // A *.cplaymulti playlist entry has no duration until its master reference has been
    // played: take it from the master preview once it is known.
    connect(this, &MpvObject::durationChanged, this, [this]() {
        if (!SyncHelper::instance().variables.multiVideoEnabled)
            return;
        const int row = m_playlistModel->getPlayingVideo();
        QPointer<PlayListItem> item = m_playlistModel->getItem(row);
        if (!item || item->duration() > 0.0 || !item->useMultivideoConfig())
            return;
        const double d = duration();
        if (d <= 0.0)
            return;
        item->setDuration(d);
        m_playlistModel->refreshItem(row);
    });

    // Update sync threshold settings when PlaybackSettings change
    connect(PlaybackSettings::self(), &PlaybackSettings::UseThresholdToSyncTimePositionChanged,
            this, &MpvObject::updatePlaybackThresholdSettings);
    connect(PlaybackSettings::self(), &PlaybackSettings::ThresholdToSyncTimePositionChanged,
            this, &MpvObject::updatePlaybackThresholdSettings);
    connect(PlaybackSettings::self(), &PlaybackSettings::ThresholdToSyncTimeSkipSetsChanged,
            this, &MpvObject::updatePlaybackThresholdSettings);
    connect(PlaybackSettings::self(), &PlaybackSettings::ApplyThresholdSyncOnLoopOnlyChanged,
            this, &MpvObject::updatePlaybackThresholdSettings);
    connect(PlaybackSettings::self(), &PlaybackSettings::TimeToCheckThresholdSyncAfterLoopChanged,
            this, &MpvObject::updatePlaybackThresholdSettings);
    connect(PlaybackSettings::self(), &PlaybackSettings::UseFrameSyncCorrectionChanged,
            this, &MpvObject::updateFrameSyncSettings);
    connect(PlaybackSettings::self(), &PlaybackSettings::FrameSyncSeekThresholdChanged,
            this, &MpvObject::updateFrameSyncSettings);
    connect(PlaybackSettings::self(), &PlaybackSettings::FrameSyncSpeedAdjustThresholdChanged,
            this, &MpvObject::updateFrameSyncSettings);
    connect(PlaybackSettings::self(), &PlaybackSettings::FrameSyncMaxSpeedAdjustChanged,
            this, &MpvObject::updateFrameSyncSettings);
    connect(PlaybackSettings::self(), &PlaybackSettings::FrameSyncInitialOffsetChanged,
            this, &MpvObject::updateFrameSyncSettings);

    // Initialize threshold + frame sync settings
    updatePlaybackThresholdSettings();
    updateFrameSyncSettings();

    // Apply command-line API override if set
    if (!SyncHelper::instance().configuration.mpvApiOverride.empty()) {
        setRenderApiFromCommandLine(QString::fromStdString(SyncHelper::instance().configuration.mpvApiOverride));
    }

    // Set up frame swapped handler for MPV swap reporting in Qt Quick master path
    if (window()) {
        connect(window(), &QQuickWindow::frameSwapped, this, &MpvObject::onFrameSwapped);
    }
    connect(this, &QQuickItem::windowChanged, this, [this](QQuickWindow *win) {
        if (win) {
            disconnect(win, &QQuickWindow::frameSwapped, this, &MpvObject::onFrameSwapped);
            connect(win, &QQuickWindow::frameSwapped, this, &MpvObject::onFrameSwapped);
        }
    });

    // Offer this player as the source for the NDI output.
    if (NdiSenderModel::instance()) {
        NdiSenderModel::instance()->setMpvObject(this);
    }
}

MpvObject::~MpvObject() {
    mpv_set_wakeup_callback(mpv, nullptr, nullptr);

    // Detach the views, waiting for a renderer that is using one of them.
    std::vector<MpvView*> views;
    {
        std::lock_guard<std::recursive_mutex> lock(m_renderMutex);
        views.swap(mpv_views);
        views.insert(views.end(), m_deck->previews.begin(), m_deck->previews.end());
        m_deck->previews.clear();
        m_contextView = nullptr;
    }
    for (MpvView* view : views) {
        std::lock_guard<std::mutex> linkLock(view->m_link->mutex);
        view->obj = nullptr;
    }

    // Usually destroyed on the GUI thread, where no OpenGL context is current otherwise.
    ScopedSharedGLContext glContext;
    {
        std::lock_guard<std::recursive_mutex> lock(m_renderMutex);
        // only initialized if something got drawn
        if (mpv_gl) {
            mpv_render_context_set_update_callback(mpv_gl, nullptr, nullptr);
            {
                MpvGlSync::FreeScope fenceScope(m_mpvFences);
                mpv_render_context_free(mpv_gl);
            }
            mpv_gl = nullptr;
        }
    }
    if (m_deck->gl) {
        mpv_render_context_set_update_callback(m_deck->gl, nullptr, nullptr);
        MpvGlSync::FreeScope fenceScope(m_deck->fences);
        mpv_render_context_free(m_deck->gl);
    }
    delete m_deck->fbo;
    if (m_deck->handle)
        mpv_terminate_destroy(m_deck->handle);
    MainVideoClock::instance().follow(nullptr);
    mpv_terminate_destroy(mpv);
    mpv = nullptr;

    {
        std::lock_guard<std::recursive_mutex> lock(m_renderMutex);
        m_fboReady = false;
        if (mpv_fbo) {
            delete mpv_fbo;
            mpv_fbo = nullptr;
        }
    }

    SyncHelper::instance().update([&](auto& v) {
        if (v.subtitleText) {
            delete v.subtitleText;
            v.subtitleText = nullptr;
        }
    });

    // Make sure the general logging file is closed even if it was still enabled at shutdown.
    if (m_generalLogFileId >= 0) {
        LogFileWriter::close(m_generalLogFileId);
        m_generalLogFileId = -1;
    }
}

PlayListModel *MpvObject::playlistModel() {
    return m_playlistModel;
}

void MpvObject::setPlaylistModel(PlayListModel *model) {
    m_playlistModel = model;
    Q_EMIT playlistModelChanged();
}

PlaySectionsModel *MpvObject::playSectionsModel() {
    return m_playSectionsModel;
}

void MpvObject::syncPlayingSection() {
    // A completed section can stay selected. Moving it must not reactivate it.
    if (m_currentSectionsIndex < 0)
        return;
    m_currentSectionsIndex = m_playSectionsModel->getPlayingSection();
    if (m_currentSectionsIndex < 0)
        loadSection(-1); // also release an active A/B loop
}

void MpvObject::setPlaySectionsModel(PlaySectionsModel *model) {
    if (model == m_playSectionsModel)
        return;
    disconnect(m_playSectionsModel, &PlaySectionsModel::playingSectionChanged, this, &MpvObject::syncPlayingSection);
    m_currentSectionsIndex = -1;
    m_playSectionsModel = model;
    if (model)
        connect(model, &PlaySectionsModel::playingSectionChanged, this, &MpvObject::syncPlayingSection);
    Q_EMIT playSectionsModelChanged();
}

QVariantList MpvObject::audioDevices() const {
    return m_audioDevices;
}

void MpvObject::setAudioDevices(QVariantList devices) {
    m_audioDevices = devices;
}

QStringList MpvObject::recentMediaFiles() const {
    return LocationSettings::recentLoadedMediaFiles();
}

void MpvObject::setRecentMediaFiles(QStringList list) {
    LocationSettings::setRecentLoadedMediaFiles(list);
    LocationSettings::self()->save();
    Q_EMIT recentMediaFilesChanged();
}

QStringList MpvObject::recentPlaylists() const {
    return LocationSettings::recentLoadedPlaylists();
}

void MpvObject::setRecentPlaylists(QStringList list) {
    LocationSettings::setRecentLoadedPlaylists(list);
    LocationSettings::self()->save();
    Q_EMIT recentPlaylistsChanged();
}

QString MpvObject::mediaTitle() {
    return playerValue(QStringLiteral("media-title")).toString();
}

QString MpvObject::separateAudioFile() {
    if (getProperty(QStringLiteral("current-tracks/audio/external")).toBool()) {
        return getProperty(QStringLiteral("current-tracks/audio/external-filename")).toString();
    }

    return m_separateAudioFile;
}

double MpvObject::position() {
    return playerValue(QStringLiteral("time-pos")).toDouble();
}

void MpvObject::setPosition(double value) {
    SyncHelper::instance().update([&](auto& v) {
        v.timePosition = value;
        v.timeDirty = true;
    });
    MainVideoClock::instance().positionStored();
    if (value == position()) {
        return;
    }
    setProperty(QStringLiteral("time-pos"), value);
    Q_EMIT positionChanged();
}

double MpvObject::remaining() {
    return std::max(0.0, duration() - position());
}

double MpvObject::duration() {
    return playerValue(QStringLiteral("duration")).toDouble();
}

bool MpvObject::pause() {
    return playerValue(QStringLiteral("pause")).toBool();
}

void MpvObject::setPause(bool value) {
    // The user's play/pause while fading to here fades out or waits for the seek: stop it there.
    if (!m_fthInternal && (m_fthStage == FadeToHereStage::FadeOut || m_fthStage == FadeToHereStage::Seek))
        cancelFadeToHere();

    // Playback starts together on all nodes: until they have the main video loaded, a play is
    // held (see the mainVideoLoadChanged connection).
    if (!value && !nodesLoadReady()) {
        if (!m_playWhenNodesReady)
            sgct::Log::Info("Playback held until all nodes have the main video loaded");
        m_playWhenNodesReady = true;
        Q_EMIT pauseChanged();
        return;
    }
    m_playWhenNodesReady = false;

    if (!value)
        m_eofHandled = false;
    SyncHelper::instance().update([&](auto& v) { v.paused = value; });
    setProperty(QStringLiteral("pause"), value);
    Q_EMIT pauseChanged();

    // If playing again and no visibility -> Fade up (fade to here fades up itself)
    if (!value && (visibility() == 0) && m_fthStage == FadeToHereStage::Idle) {
        Q_EMIT fadeImageUp();
    }
}

bool MpvObject::nodesLoadReady() const {
    return NodeLoaderVerifier::instance().mainVideoReady();
}

QStringList MpvObject::nodesLoadWaiting() const {
    QStringList waiting;
    const auto names = NodeLoaderVerifier::instance().mainVideoLoadState().value(QStringLiteral("waiting")).toArray();
    for (const auto &name : names)
        waiting.append(name.toString());
    return waiting;
}

QStringList MpvObject::nodesLoadFailed() const {
    QStringList failed;
    const auto names = NodeLoaderVerifier::instance().mainVideoLoadState().value(QStringLiteral("failed")).toArray();
    for (const auto &name : names)
        failed.append(name.toString());
    return failed;
}

QStringList MpvObject::nodesTimingWarnings() const {
    return NodeLoaderVerifier::instance().mainVideoLoadState().value(QStringLiteral("timingWarnings"))
        .toVariant().toStringList();
}

int MpvObject::nodesLoadCount() const {
    return NodeLoaderVerifier::instance().mainVideoLoadState().value(QStringLiteral("nodes")).toInt();
}

bool MpvObject::nodesLoadTimedOut() const {
    return NodeLoaderVerifier::instance().mainVideoLoadState().value(QStringLiteral("timedOut")).toBool();
}

static void nodeMainVideoFiles(const QString& mediaFile, std::string& file, std::string& map) {
    NodeMediaFolder::filesForNodes(mediaFile, file, map);
    if (!map.empty()) {
        sgct::Log::Info(std::format("Main video: node media folder '{}'",
            NodeMediaFolder::folderFor(mediaFile).toStdString()));
    }
}

void MpvObject::syncMainVideoLoad(const QString& mediaFile, const QString& overlayFile) {
    std::string nodeFile, nodeMediaMap;
    nodeMainVideoFiles(mediaFile, nodeFile, nodeMediaMap);
    auto& verifier = NodeLoaderVerifier::instance();
    const int id = verifier.beginMainVideoLoad(SyncHelper::instance().variables.syncOn);
    SyncHelper::instance().update([&](auto& v) {
        SyncHelper::instance().mix.takeId = 0;
        v.loadedFile = std::move(nodeFile);
        v.masterDuration = 0.;
        v.nodeMediaMap = std::move(nodeMediaMap);
        v.overlayFile = overlayFile.toStdString();
        v.overlayFileDirty = true;
        v.loadFileId = id;
        v.loadFile = true;
        v.multiVideoEnabled = false;
        v.multiVideoConfigDirty = false;
    });
    // Already playing (e.g. the next playlist item): hold the new file until the nodes have it.
    if (!verifier.mainVideoReady() && !pause()) {
        setPause(true);
        m_playWhenNodesReady = true;
    }
}

void MpvObject::syncAudioTrackFile() {
    std::string fileName;
    if (getProperty(QStringLiteral("current-tracks/audio/external")).toBool()) {
        fileName = QFileInfo(getProperty(QStringLiteral("current-tracks/audio/external-filename")).toString())
                       .fileName().toStdString();
    }
    if (fileName == SyncHelper::instance().variables.audioTrackFile)
        return;
    SyncHelper::instance().updateMpv([&](auto& v) { v.audioTrackFile = fileName; });
}

bool MpvObject::autoPlay() {
    return m_autoPlay;
}

void MpvObject::setAutoPlay(bool value) {
    m_autoPlay = value;
    Q_EMIT autoPlayChanged();
}

void MpvObject::togglePlayPause() {
    setPause(!pause());
}

void MpvObject::clearRecentMediaFilelist() {
    QStringList empty;
    LocationSettings::setRecentLoadedMediaFiles(empty);
    LocationSettings::setRecentLoadedMediaLayouts(empty);
    Q_EMIT recentMediaFilesChanged();
    LocationSettings::self()->save();
}

void MpvObject::clearRecentPlaylist() {
    QStringList empty;
    LocationSettings::setRecentLoadedPlaylists(empty);
    Q_EMIT recentPlaylistsChanged();
    LocationSettings::self()->save();
}

void MpvObject::performRewind() {
    if (PlaybackSettings::fadeDownBeforeRewind()) {
        Q_EMIT fadeDownTheRewind();
    } else {
        setPause(true);
        setPosition(0);
        Q_EMIT rewind();
    }
}

void MpvObject::seek(int timeInSec) {
    setPause(true);
    command(QStringList() << QStringLiteral("seek") << QString::number(timeInSec) << QStringLiteral("exact"));
    SyncHelper::instance().update([&](auto& v) { v.timeDirty = true; });
}

// --- Fade to here ---------------------------------------------------------------------------

bool MpvObject::fadeToHereActive() const {
    return m_fthStage != FadeToHereStage::Idle;
}

void MpvObject::setFadeToHereStage(FadeToHereStage stage) {
    const bool wasActive = fadeToHereActive();
    m_fthStage = stage;
    m_fthClock.start();
    if (stage == FadeToHereStage::Idle) {
        if (m_fthTimer)
            m_fthTimer->stop();
    } else {
        if (!m_fthTimer) {
            m_fthTimer = new QTimer(this);
            m_fthTimer->setTimerType(Qt::PreciseTimer);
            m_fthTimer->setInterval(15);
            connect(m_fthTimer, &QTimer::timeout, this, &MpvObject::fadeToHereTick);
        }
        if (!m_fthTimer->isActive())
            m_fthTimer->start();
    }
    if (wasActive != fadeToHereActive())
        Q_EMIT fadeToHereActiveChanged();
}

void MpvObject::fadeToPosition(double seconds) {
    startFadeToHere(seconds, -1);
}

void MpvObject::fadeToSection(int playSectionsIndex) {
    if (!m_playSectionsModel || playSectionsIndex < 0 || playSectionsIndex >= m_playSectionsModel->getNumberOfSections())
        return;
    startFadeToHere(m_playSectionsModel->sectionStartTime(playSectionsIndex), playSectionsIndex);
}

void MpvObject::startFadeToHere(double seconds, int section) {
    const double length = duration();
    if (!std::isfinite(seconds) || length <= 0.0 || !getProperty(QStringLiteral("seekable")).toBool())
        return;
    m_fthTarget = std::clamp(seconds, 0.0, std::max(0.0, length - 0.05));
    m_fthSection = section;
    if (section >= 0)
        sgct::Log::Info(std::format("Fade to here: section {} at {:.3f} s", section + 1, m_fthTarget));
    else
        sgct::Log::Info(std::format("Fade to here: {:.3f} s", m_fthTarget));

    switch (m_fthStage) {
    case FadeToHereStage::FadeOut:
        return; // seeks to the new time when the fade out ends
    case FadeToHereStage::Seek:
        fadeToHereSeek(); // seeks again
        return;
    case FadeToHereStage::Idle: {
        // Plays at the levels of now. Faded out already: at full again, also the volume when
        // it was faded out with the picture (not a volume turned down on its own).
        m_fthAudio = PlaybackSettings::fadeToHereAudio();
        // Goes on as it was: playing, or paused at the new time.
        m_fthWasPaused = pause();
        const int visibilityNow = visibility();
        const int volumeNow = volume();
        m_fthVisibilityLevel = visibilityNow > 0 ? visibilityNow : 100;
        m_fthVolumeLevel = volumeNow > 0 ? volumeNow : (visibilityNow == 0 ? 100 : 0);
        break;
    }
    case FadeToHereStage::FadeIn:
        break; // fades out from where the fade up is, then up to the same levels
    }

    Q_EMIT fadeToHereStarted();
    // Fades to black whatever shows, the background too when the video is not fully visible.
    m_fthFromBlack = std::clamp(SyncHelper::instance().variables.blackFade, 0.f, 1.f);
    m_fthFromVolume = volume();
    // A partly faded picture fades out in the same part of the time.
    const qint64 fadeMs = std::max(0, PlaybackSettings::fadeToHereDuration());
    m_fthStageMs = qint64(std::lround(fadeMs * double(m_fthFromBlack)));
    if (m_fthFromBlack <= 0.f && (!m_fthAudio || m_fthFromVolume <= 0)) {
        fadeToHereSeek();
        return;
    }
    if (m_fthFromBlack <= 0.f)
        m_fthStageMs = fadeMs; // only the volume fades out
    setFadeToHereStage(FadeToHereStage::FadeOut);
}

void MpvObject::cancelFadeToHere() {
    if (m_fthStage == FadeToHereStage::Idle)
        return;
    sgct::Log::Info("Fade to here: stopped");
    setFadeToHereStage(FadeToHereStage::Idle);
    // The black fade has no control of its own: a part faded to black goes on as the same
    // visibility (the background may show through it then, as with any visibility).
    const float black = std::clamp(SyncHelper::instance().variables.blackFade, 0.f, 1.f);
    if (black < 1.f) {
        setVisibility(int(std::lround(visibility() * black)));
        SyncHelper::instance().update([&](auto& v) { v.blackFade = 1.f; });
    }
}

void MpvObject::fadeToHereSeek() {
    setFadeToHereStage(FadeToHereStage::Seek);
    // All black: the visibility to play at can be set without being seen.
    SyncHelper::instance().update([&](auto& v) { v.blackFade = 0.f; });
    if (visibility() != m_fthVisibilityLevel)
        setVisibility(m_fthVisibilityLevel);
    if (m_fthAudio)
        setVolume(0);
    m_fthInternal = true;
    setPause(true);
    m_fthInternal = false;
    // The nodes report back once their main video shows the target (see main.cpp); the target
    // goes first, so a sync frame never carries the new id with an old target.
    m_fthSeekId = NodeLoaderVerifier::instance().beginSeek(SyncHelper::instance().variables.syncOn);
    SyncHelper::instance().update([&](auto& v) {
        v.seekTarget = m_fthTarget;
        v.seekId = m_fthSeekId;
    });
    // A section seeks to its start itself, and sets its loop.
    if (m_fthSection >= 0 && m_fthSection < m_playSectionsModel->getNumberOfSections())
        loadSection(m_fthSection);
    else
        setPosition(m_fthTarget);
}

void MpvObject::fadeToHereFadeIn() {
    m_fthFromBlack = std::clamp(SyncHelper::instance().variables.blackFade, 0.f, 1.f);
    m_fthFromVolume = volume();
    m_fthStageMs = std::max(0, PlaybackSettings::fadeToHereDuration());
    // The stage first: playing at no visibility starts no fade of its own then (see setPause).
    // Paused before the fade to here: stays paused, showing the new time.
    setFadeToHereStage(FadeToHereStage::FadeIn);
    if (!m_fthWasPaused) {
        m_fthInternal = true;
        setPause(false);
        m_fthInternal = false;
    }
}

void MpvObject::fadeToHereTick() {
    const qint64 elapsed = m_fthClock.elapsed();
    const double t = m_fthStageMs > 0 ? std::min(1.0, double(elapsed) / double(m_fthStageMs)) : 1.0;
    switch (m_fthStage) {
    case FadeToHereStage::Idle:
        return;
    case FadeToHereStage::FadeOut:
        SyncHelper::instance().update([&](auto& v) { v.blackFade = float(m_fthFromBlack * (1.0 - t)); });
        if (m_fthAudio)
            setVolume(int(std::lround(m_fthFromVolume * (1.0 - t))));
        if (t >= 1.0)
            fadeToHereSeek();
        return;
    case FadeToHereStage::Seek: {
        // The master: done seeking and at the target (time-pos reads the target while seeking).
        // A target past the last frame stops at the last frame.
        const double target = std::min(m_fthTarget, duration());
        const bool masterDone = elapsed >= 30 && !getProperty(QStringLiteral("seeking")).toBool()
                                && std::abs(position() - target) <= 0.25;
        const QStringList waiting = NodeLoaderVerifier::instance().seekWaiting();
        if (masterDone && waiting.isEmpty()) {
            sgct::Log::Info(std::format("Fade to here: master and nodes at {:.3f} s after {} ms", m_fthTarget, elapsed));
            fadeToHereFadeIn();
        } else if (elapsed >= PlaybackSettings::fadeToHereTimeout()) {
            QStringList late = waiting;
            if (!masterDone)
                late.prepend(QStringLiteral("master"));
            sgct::Log::Warning(std::format("Fade to here: no seek to {:.3f} s from {} after {} ms, playing anyway",
                                           m_fthTarget, late.join(QStringLiteral(", ")).toStdString(), elapsed));
            fadeToHereFadeIn();
        }
        return;
    }
    case FadeToHereStage::FadeIn:
        SyncHelper::instance().update([&](auto& v) { v.blackFade = float(m_fthFromBlack + (1.0 - m_fthFromBlack) * t); });
        if (m_fthAudio)
            setVolume(int(std::lround(m_fthFromVolume + (m_fthVolumeLevel - m_fthFromVolume) * t)));
        if (t >= 1.0)
            setFadeToHereStage(FadeToHereStage::Idle);
        return;
    }
}

int MpvObject::volume() {
    if (m_deck->stage == SecondDeck::Fading)
        return m_deck->volume;
    return playerValue(QStringLiteral("volume")).toInt();
}

void MpvObject::setVolume(int value) {
    if (value == volume()) {
        return;
    }
    if (m_deck->stage == SecondDeck::Fading)
        m_deck->volume = value;
    else
        setProperty(QStringLiteral("volume"), value);
    SyncHelper::instance().updateMpv([&](auto& v) { v.volume = value; });
    Q_EMIT volumeChanged();
    Q_EMIT volumeUpdate(value);
}

bool MpvObject::mute() {
    if (AudioSettings::enableAudioOnMaster()) {
        return playerValue(QStringLiteral("mute")).toBool();
    }
    else if (AudioSettings::enableAudioOnNodes() || SyncHelper::instance().variables.multiVideoEnabled) {
        return SyncHelper::instance().variables.volumeMute;
    }
    return true;
}

void MpvObject::setMute(bool value) {
    if (value == mute()) {
        return;
    }
    if (AudioSettings::enableAudioOnMaster()) {
        setProperty(QStringLiteral("mute"), value);
        if (m_deck->stage == SecondDeck::Fading)
            mpv::qt::set_property(m_deck->handle, QStringLiteral("mute"), value);
    }
    // A multi-video composition can play audio on nodes regardless of "audio on nodes".
    const bool nodesMayPlayAudio = AudioSettings::enableAudioOnNodes() || SyncHelper::instance().variables.multiVideoEnabled;
    if (nodesMayPlayAudio) {
        SyncHelper::instance().updateMpv([&](auto& v) { v.volumeMute = value; });
    }
    if (AudioSettings::enableAudioOnMaster() || nodesMayPlayAudio) {
        Q_EMIT muteChanged();
    }
}

int MpvObject::chapter() {
    return getProperty(QStringLiteral("chapter")).toInt();
}

void MpvObject::setChapter(int value) {
    if (value == chapter()) {
        return;
    }
    setProperty(QStringLiteral("chapter"), value);
    Q_EMIT chapterChanged();
}

int MpvObject::audioId() {
    return playerValue(QStringLiteral("aid")).toInt();
}

void MpvObject::setAudioId(int value) {
    if (value == audioId()) {
        return;
    }
    if (value < 0) {
        setProperty(QStringLiteral("aid"), QStringLiteral("auto"));
    }
    else {
        setProperty(QStringLiteral("aid"), value);
    }

    SyncHelper::instance().updateMpv([&](auto& v) { v.audioId = value; });
    Q_EMIT audioIdChanged();
}

int MpvObject::subtitleId() {
    return getProperty(QStringLiteral("sid")).toInt();
}

void MpvObject::setSubtitleId(int value) {
    if (value == subtitleId()) {
        return;
    }
    if (value < 0) {
        setProperty(QStringLiteral("sid"), QStringLiteral("auto"));
    }
    else {
        setProperty(QStringLiteral("sid"), value);
    }

    Q_EMIT subtitleIdChanged();
}

int MpvObject::contrast() {
    return getProperty(QStringLiteral("contrast")).toInt();
}

void MpvObject::setContrast(int value) {
    SyncHelper::instance().updateMpv([&](auto& v) {
        v.eqContrast = value;
        v.eqDirty = true;
    });
    if (value == contrast()) {
        return;
    }
    setProperty(QStringLiteral("contrast"), value);
    Q_EMIT contrastChanged();
}

int MpvObject::brightness() {
    return getProperty(QStringLiteral("brightness")).toInt();
}

void MpvObject::setBrightness(int value) {
    SyncHelper::instance().updateMpv([&](auto& v) {
        v.eqBrightness = value;
        v.eqDirty = true;
    });
    if (value == brightness()) {
        return;
    }
    setProperty(QStringLiteral("brightness"), value);
    Q_EMIT brightnessChanged();
}

int MpvObject::gamma() {
    return getProperty(QStringLiteral("gamma")).toInt();
}

void MpvObject::setGamma(int value) {
    SyncHelper::instance().updateMpv([&](auto& v) {
        v.eqGamma = value;
        v.eqDirty = true;
    });
    if (value == gamma()) {
        return;
    }
    setProperty(QStringLiteral("gamma"), value);
    Q_EMIT gammaChanged();
}

int MpvObject::saturation() {
    return getProperty(QStringLiteral("saturation")).toInt();
}

void MpvObject::setSaturation(int value) {
    SyncHelper::instance().updateMpv([&](auto& v) {
        v.eqSaturation = value;
        v.eqDirty = true;
    });
    if (value == saturation()) {
        return;
    }
    setProperty(QStringLiteral("saturation"), value);
    Q_EMIT saturationChanged();
}

double MpvObject::speed() {
    return playerValue(QStringLiteral("speed")).toDouble();
}

void MpvObject::setSpeed(double factor) {
    SyncHelper::instance().updateMpv([&](auto& v) {
        v.playbackSpeed = factor;
        v.speedDirty = true;
    });
    if (factor == speed()) {
        return;
    }
    setProperty(QStringLiteral("speed"), factor);
    Q_EMIT speedChanged();
}

bool MpvObject::hwDecoding() {
    if (getProperty(QStringLiteral("hwdec")) == QStringLiteral("yes")) {
        return true;
    } else {
        return false;
    }
}

void MpvObject::setHWDecoding(bool value) {
    if (value) {
        setProperty(QStringLiteral("hwdec"), QStringLiteral("yes"));
    } else {
        setProperty(QStringLiteral("hwdec"), QStringLiteral("no"));
    }
    Q_EMIT hwDecodingChanged();
}

double MpvObject::watchPercentage() {
    return m_watchPercentage;
}

void MpvObject::setWatchPercentage(double value) {
    if (m_watchPercentage == value) {
        return;
    }
    m_watchPercentage = value;
    Q_EMIT watchPercentageChanged();
}

bool MpvObject::syncVolumeVisibilityFading() {
    return m_syncVolumeVisibilityFading;
}

void MpvObject::setSyncVolumeVisibilityFading(bool value) {
    m_syncVolumeVisibilityFading = value;
    Q_EMIT syncVolumeVisibilityFadingChanged();
}

int MpvObject::visibility() {
    return qRound(SyncHelper::instance().variables.alpha * 100.f);
}

void MpvObject::setVisibility(int value) {
    SyncHelper::instance().update([&](auto& v) { v.alpha = float(value) / 100.f; });
    Q_EMIT visibilityChanged();
}

int MpvObject::eofMode() {
    return SyncHelper::instance().variables.eofMode;
}

void MpvObject::setEofMode(int value) {
    SyncHelper::instance().updateMpv([&](auto& v) { v.eofMode = value; });

    if (value == 0) { // Pause
        setProperty(QStringLiteral("loop-file"), QStringLiteral("no"));
        setProperty(QStringLiteral("keep-open"), QStringLiteral("yes"));
    } else if (value == 1) { // Continue
        setProperty(QStringLiteral("loop-file"), QStringLiteral("no"));
        setProperty(QStringLiteral("keep-open"), QStringLiteral("yes"));
    } else { // Loop
        setProperty(QStringLiteral("loop-file"), QStringLiteral("inf"));
        setProperty(QStringLiteral("keep-open"), QStringLiteral("yes"));
    }
    Q_EMIT eofModeChanged();
}

int MpvObject::stereoscopicMode() {
    return SyncHelper::instance().variables.stereoscopicMode;
}

void MpvObject::setStereoscopicMode(int value) {
    // Chosen by the user, a playlist or a C-Play file: stronger than the tag of the video.
    m_stereoTagWait = StereoTagWait::None;
    m_stereoModeBeforeTag = -1;
    applyStereoscopicMode(value);
}

void MpvObject::setDefaultStereoscopicMode(int value) {
    m_stereoModeBeforeTag = -1;
    applyStereoscopicMode(value);
}

void MpvObject::applyStereoscopicMode(int value) {
    SyncHelper::instance().updateMpv([&](auto& v) { v.stereoscopicMode = value; });
    Q_EMIT stereoscopicModeChanged();
    rememberMediaLayout();
}

std::optional<StereoTag::Tag> MpvObject::updateStereoTag() {
    const auto tag = StereoTag::read(mpv);
    if (!tag)
        return std::nullopt;
    m_frameFit.apply(mpv, *tag);
    if (m_stereoTagWait == StereoTagWait::Started)
        applyStereoTag(*tag);
    return tag;
}

void MpvObject::applyStereoTag(const StereoTag::Tag &tag) {
    m_stereoTagWait = StereoTagWait::None;
    int mode = tag.stereoMode;
    if (mode >= 0) {
        if (m_stereoModeBeforeTag < 0)
            m_stereoModeBeforeTag = stereoscopicMode();
        sgct::Log::Info(std::format("The video is tagged as stereoscopic 3D: {}, {} eye first",
            mode == BaseLayer::SBS_3D ? "side-by-side" : "top-bottom", tag.rightEyeFirst ? "right" : "left"));
    } else if (m_stereoModeBeforeTag >= 0) {
        // The mode still comes from the tag of an earlier video.
        mode = m_stereoModeBeforeTag;
        m_stereoModeBeforeTag = -1;
    } else {
        return;
    }
    if (mode != stereoscopicMode())
        applyStereoscopicMode(mode);
    if (m_playSectionsModel->currentEditItem())
        m_playSectionsModel->currentEditItem()->setStereoVideo(mode);
}

int MpvObject::gridToMapOn() {
    return SyncHelper::instance().variables.gridToMapOn;
}

void MpvObject::setGridToMapOn(int value) {
    if (SyncHelper::instance().variables.gridToMapOn != value) {
        SyncHelper::instance().updateMpv([&](auto& v) { v.gridToMapOn = value; });
        Q_EMIT gridToMapOnChanged();
        rememberMediaLayout();
    }
}

double MpvObject::rotationSpeed() {
    return m_rotationSpeed;
}

void MpvObject::setRotationSpeed(double value) {
    if (m_rotationSpeed == value) {
        return;
    }
    m_rotationSpeed = value;
    Q_EMIT rotationSpeedChanged();
}

double MpvObject::radius() {
    return m_radius;
}

void MpvObject::setRadius(double value) {
    SyncHelper::instance().updateMpv([&](auto& v) { v.radius = value; });
    if (m_radius == value) {
        return;
    }
    m_radius = value;
    Q_EMIT radiusChanged();
}

double MpvObject::fov() {
    return m_fov;
}

void MpvObject::setFov(double value) {
    SyncHelper::instance().updateMpv([&](auto& v) { v.fov = value; });
    if (m_fov == value) {
        return;
    }
    m_fov = value;
    Q_EMIT fovChanged();
}

double MpvObject::angle() {
    return m_angle;
}

void MpvObject::setAngle(double value) {
    if (qFuzzyCompare(m_angle, value)) {
        return;
    }
    SyncHelper::instance().updateMpv([&](auto& v) { v.angle = value; });
    m_angle = value;
    Q_EMIT angleChanged();
}

QVector3D MpvObject::rotate() {
    return m_rotate;
}

void MpvObject::setRotate(QVector3D value) {
    if (qFuzzyCompare(m_rotate, value)) {
        return;
    }
    m_rotate = value;
    SyncHelper::instance().updateMpv([&](auto& v) {
        v.rotateX = value.x();
        v.rotateY = value.y();
        v.rotateZ = value.z();
    });
    Q_EMIT rotateChanged();
}

QVariantMap MpvObject::fisheyeCrop() const {
    return FisheyeCropUtils::toMap(m_fisheyeCrop);
}

void MpvObject::setFisheyeCrop(const QVariantMap &m) {
    BaseLayer::FisheyeCrop c = m_fisheyeCrop;
    if (FisheyeCropUtils::applyMap(m, c))
        setFisheyeCropData(c);
}

void MpvObject::setFisheyeCropValue(const QString &key, const QVariant &value) {
    setFisheyeCrop({ { key, value } });
}

const BaseLayer::FisheyeCrop &MpvObject::fisheyeCropData() const {
    return m_fisheyeCrop;
}

void MpvObject::setFisheyeCropData(const BaseLayer::FisheyeCrop &c) {
    if (FisheyeCropUtils::equal(c, m_fisheyeCrop))
        return;
    m_fisheyeCrop = c;
    SyncHelper::instance().updateMpv([&](auto& v) {
        v.fisheyeCropEnabled = c.enabled;
        v.fisheyeCropFov = c.fov;
        v.fisheyeCropYaw = c.orientation.x;
        v.fisheyeCropPitch = c.orientation.y;
        v.fisheyeCropRoll = c.orientation.z;
        v.fisheyeCropLeft = c.crop.x;
        v.fisheyeCropRight = c.crop.y;
        v.fisheyeCropBottom = c.crop.z;
        v.fisheyeCropTop = c.crop.w;
    });
    Q_EMIT fisheyeCropChanged();
}

QVariantList MpvObject::fisheyeWindowsInSgctConfig(const QUrl &file) const {
    return FisheyeCropUtils::windowsInSgctConfig(file.isLocalFile() ? file.toLocalFile() : file.toString());
}

QVector3D MpvObject::translate() {
    return m_translate;
}

void MpvObject::setTranslate(QVector3D value) {
    if (qFuzzyCompare(m_translate, value)) {
        return;
    }
    m_translate = value;
    SyncHelper::instance().updateMpv([&](auto& v) {
        v.translateX = value.x();
        v.translateY = value.y();
        v.translateZ = value.z();
    });
    Q_EMIT translateChanged();
}

double MpvObject::planeWidth() {
    return m_planeWidth;
}

void MpvObject::setPlaneWidth(double value, bool updatePlane) {
    m_planeWidth = value;

    if (updatePlane)
        Q_EMIT planeChanged();
}

double MpvObject::planeHeight() {
    return m_planeHeight;
}

void MpvObject::setPlaneHeight(double value, bool updatePlane) {
    m_planeHeight = value;

    if (updatePlane)
        Q_EMIT planeChanged();
}

double MpvObject::planeElevation() {
    return m_planeElevation;
}

void MpvObject::setPlaneElevation(double value) {
    SyncHelper::instance().updateMpv([&](auto& v) {
        v.planeElevation = value;
        if (v.subtitleText) {
            v.subtitleText->setPlaneElevation(value + SubtitleSettings::subtitlePlaneElevationDegrees());
        }
    });
    const bool changed = m_planeElevation != value;
    m_planeElevation = value;
    if (changed)
        Q_EMIT planeChanged();
}

double MpvObject::planeDistance() {
    return m_planeDistance;
}

void MpvObject::setPlaneDistance(double value) {
    SyncHelper::instance().updateMpv([&](auto& v) {
        v.planeDistance = value;
        if (v.subtitleText) {
            v.subtitleText->setPlaneDistance(value + SubtitleSettings::subtitlePlaneDistanceCM());
        }
    });
    const bool changed = m_planeDistance != value;
    m_planeDistance = value;
    if (changed)
        Q_EMIT planeChanged();
}

PlayListItemData::PlanePlacement MpvObject::currentPlanePlacement() const {
    PlayListItemData::PlanePlacement p;
    p.azimuth = m_planeAzimuth;
    p.elevation = m_planeElevation;
    p.distance = m_planeDistance;
    p.horizontal = m_planeHorizontal;
    p.vertical = m_planeVertical;
    p.width = m_planeWidth;
    p.height = m_planeHeight;
    p.sizeFromVideo = m_planeConsiderAspectRatio;
    return p;
}

void MpvObject::applyPlanePlacement(const PlayListItemData::PlanePlacement &p) {
    setPlaneAzimuth(p.azimuth);
    setPlaneElevation(p.elevation);
    setPlaneDistance(p.distance);
    setPlaneHorizontal(p.horizontal);
    setPlaneVertical(p.vertical);
    if (p.width > 0.0)
        setPlaneWidth(p.width, false);
    if (p.height > 0.0)
        setPlaneHeight(p.height, false);
    m_planeConsiderAspectRatio = p.sizeFromVideo;
    Q_EMIT planeChanged();
}

void MpvObject::resetPlanePlacement() {
    PlayListItemData::PlanePlacement p;
    p.azimuth = GridSettings::plane_Azimuth_Degrees();
    p.elevation = GridSettings::plane_Elevation_Degrees();
    p.distance = GridSettings::plane_Distance_CM();
    p.horizontal = GridSettings::plane_Horizontal_CM();
    p.vertical = GridSettings::plane_Vertical_CM();
    p.width = GridSettings::plane_Width_CM();
    p.height = GridSettings::plane_Height_CM();
    p.sizeFromVideo = GridSettings::plane_Calculate_Size_Based_on_Video();
    applyPlanePlacement(p);
}

double MpvObject::planeAzimuth() {
    return m_planeAzimuth;
}

void MpvObject::setPlaneAzimuth(double value) {
    SyncHelper::instance().updateMpv([&](auto& v) {
        v.planeAzimuth = value;
        // The subtitles stay on the main video plane: same azimuth and offsets.
        if (v.subtitleText)
            v.subtitleText->setPlaneAzimuth(value);
    });
    if (m_planeAzimuth == value)
        return;
    m_planeAzimuth = value;
    Q_EMIT planeChanged();
}

double MpvObject::planeHorizontal() {
    return m_planeHorizontal;
}

void MpvObject::setPlaneHorizontal(double value) {
    SyncHelper::instance().updateMpv([&](auto& v) {
        v.planeHorizontal = value;
        if (v.subtitleText)
            v.subtitleText->setPlaneHorizontal(value);
    });
    if (m_planeHorizontal == value)
        return;
    m_planeHorizontal = value;
    Q_EMIT planeChanged();
}

double MpvObject::planeVertical() {
    return m_planeVertical;
}

void MpvObject::setPlaneVertical(double value) {
    SyncHelper::instance().updateMpv([&](auto& v) {
        v.planeVertical = value;
        if (v.subtitleText)
            v.subtitleText->setPlaneVertical(value);
    });
    if (m_planeVertical == value)
        return;
    m_planeVertical = value;
    Q_EMIT planeChanged();
}

int MpvObject::planeConsiderAspectRatio() {
    return m_planeConsiderAspectRatio;
}

void MpvObject::setPlaneConsiderAspectRatio(int value) {
    m_planeConsiderAspectRatio = value;
    Q_EMIT planeChanged();
}

int MpvObject::surfaceTransitionTime() {
    return m_surfaceTransitionTime;
}

void MpvObject::setSurfaceTransitionTime(int value) {
    m_surfaceTransitionTime = value;
    Q_EMIT surfaceTransitionTimeChanged();
}

bool MpvObject::surfaceTransitionOnGoing() {
    return m_surfaceTransitionOnGoing;
}

void MpvObject::setSurfaceTransitionOnGoing(bool value) {
    m_surfaceTransitionOnGoing = value;
    Q_EMIT surfaceTransitionOnGoingChanged();
}

QVariant MpvObject::getAudioDeviceList() {
    return getProperty(QStringLiteral("audio-device-list"));
}

void MpvObject::updateAudioDeviceList() {
    QVariantList audioDevicesList;
    QVariant list = getAudioDeviceList();
    for (const QVariant &audioDevice : list.toList()) {
        Q_ASSERT(audioDevice.type() == QVariant::Map);
        QVariantMap dmap = audioDevice.toMap();
        audioDevicesList << dmap;
    }
    m_audioDevices = audioDevicesList;

    updateAudioOutput();

    Q_EMIT audioDevicesChanged();
}

PlayListModel *MpvObject::getPlayListModel() const {
    return m_playlistModel;
}

PlaySectionsModel *MpvObject::getPlaySectionsModel() const {
    return m_playSectionsModel;
}

void MpvObject::updateAudioOutput() {
    bool preferredDeviceFound = false;
    bool savedFirstDevice = false;
    QString firstDevice;
    for (const QVariant& audioDevice : m_audioDevices) {
        Q_ASSERT(audioDevice.type() == QVariant::Map);
        QVariantMap dmap = audioDevice.toMap();

        if (!preferredDeviceFound) {
            QString device = dmap[QStringLiteral("name")].toString();
            if (device == AudioSettings::preferredAudioOutputDevice()) {
                preferredDeviceFound = true;
            }
            if (!savedFirstDevice) {
                firstDevice = device;
                savedFirstDevice = true;
            }
        }
    }

    if (AudioSettings::useCustomAudioOutput()) {
        if (AudioSettings::useAudioDevice()) {
            if (preferredDeviceFound) {
                setProperty(QStringLiteral("audio-device"), AudioSettings::preferredAudioOutputDevice());
                Q_EMIT audioOutputChanged();
            }
            else {
                // AudioSettings::setPreferredAudioOutputDevice(firstDevice);
            }
        }
        else if (AudioSettings::useAudioDriver()) {
            setProperty(QStringLiteral("ao"), AudioSettings::preferredAudioOutputDriver());
            Q_EMIT audioOutputChanged();
        }
    }
}

void MpvObject::enableAudioOnNodes(bool enabled) {
    SyncHelper::instance().updateMpv([&](auto& v) { v.enableAudioOnNodes = enabled; });
}

void MpvObject::setLoadAudioInVidFolder(bool enabled) {
    SyncHelper::instance().updateMpv([&](auto& v) { v.loadAudioInVidFolder = enabled; });

    QString loadAudioInVidFolder = enabled ? QStringLiteral("all") : QStringLiteral("no");
    setProperty(QStringLiteral("audio-file-auto"), loadAudioInVidFolder);
}

QString MpvObject::checkAndCorrectPath(const QString &filePath, const QStringList &searchPaths) {
    return PathUtils::checkAndCorrectPath(filePath, searchPaths);
}

void MpvObject::resetFileSelection() {
    resetDeck();
    m_layoutRememberFile.clear();
    m_playlistModel->setPlayingVideo(-1);
    m_currentSectionsIndex = -1;
    m_playSectionsModel->clear();
    m_guessGridModeOnVideoReconfig = false;
    m_gridGuessPlaylistItem.clear();
    m_stereoTagWait = StereoTagWait::None;

    // Reset list file start/end times when loading a standalone file
    m_startTime = -1.0;
    m_endTime = -1.0;
}

void MpvObject::loadFile(const QString &file, bool updateLastPlayedFile, bool guessGridMode) {
    QString fileToLoad = PathUtils::toLocalPath(file);
    QFileInfo fileInfo(fileToLoad);
    const auto suffix = fileInfo.suffix().toLower();
    const bool playlist = suffix == QStringLiteral("cplaylist") || suffix == QStringLiteral("cplay_playlist")
        || suffix == QStringLiteral("cplay_list");
    if (!fileInfo.exists()) {
        QStringList fileSearchPaths;
        fileSearchPaths.append(fileInfo.absoluteDir().absolutePath());
        fileSearchPaths.append(LocationSettings::cPlayFileLocation());
        fileSearchPaths.append(LocationSettings::cPlayMediaLocation());
        fileSearchPaths.append(LocationSettings::univiewVideoLocation());
        fileToLoad = checkAndCorrectPath(file, fileSearchPaths);
        if (fileToLoad.isEmpty()) {
            if (playlist)
                Q_EMIT playlistLoadFailed(file);
            return;
        }
        fileInfo.setFile(fileToLoad);
    }

    const QString ext = fileInfo.suffix().toLower();
    if (playlist) {
        if (!loadJSONPlayList(fileToLoad, updateLastPlayedFile))
            Q_EMIT playlistLoadFailed(fileToLoad);
        return;
    }
    resetFileSelection();
    if (ext == QStringLiteral("cplayfile") || ext == QStringLiteral("cplay_file") || ext == QStringLiteral("fdv")) {
        PlayListItem *videoFile = loadMediaFileDescription(fileToLoad);
        if (videoFile) {
            // For multivideo compositions, loadMultiVideo() (invoked from
            // loadMediaFileDescription()) has already loaded the master reference
            // video into mpv and broadcast the composition JSON to the nodes.
            // Calling loadItem() here would issue a competing "loadfile" command;
            // for multivideo-only cplayfiles there is no "video" key so mediaFile()
            // is empty, which clobbers the just-loaded master preview. Skip it, but
            // still refresh the play-sections UI for this item.
            const bool isMultiVideo = videoFile->useMultivideoConfig() && !videoFile->multivideoConfigFile().isEmpty();
            if (!isMultiVideo) {
                loadItem(videoFile->data(), updateLastPlayedFile);
            }
            m_playSectionsModel->updateCurrentEditItem(*videoFile);
            Q_EMIT playSectionsModelChanged();
        }

        m_playSectionsModel->setCurrentEditItemLoaded(ext == QStringLiteral("cplayfile"));

    } else if (ext == QStringLiteral("playlist")) {
        loadUniviewPlaylist(fileToLoad);
    } else if (ext == QStringLiteral("cplaymulti")) {
        loadMultiVideo(fileToLoad, updateLastPlayedFile);
    } else {
        m_loadedFileStructure = fileToLoad;
        m_separateAudioFile = QStringLiteral("");

        syncMainVideoLoad(fileToLoad);

        // setProperty("lavfi-complex", "");
        setAudioId(-1);
        m_playSectionsModel->setCurrentEditItemLoaded(false);
        command(QStringList() << QStringLiteral("loadfile") << fileToLoad, true);
        m_stereoTagWait = StereoTagWait::Loading;
        m_guessGridModeOnVideoReconfig = guessGridMode && PresentationSettings::guessGridModeOnDragAndDrop();
        setRotate(QVector3D(GridSettings::surfaceRotateX(), GridSettings::surfaceRotateY(), GridSettings::surfaceRotateZ()));

        if (updateLastPlayedFile) {
            LocationSettings::setLastPlayedFile(file);
            updateRecentLoadedMediaFiles(fileToLoad);
            // Remember the layout it is shown with now; later stereo/grid changes
            // (the open dialog, the grid guess, the menus) update it.
            if (!Autosave::isAutosave(fileToLoad)) {
                m_layoutRememberFile = fileToLoad;
                rememberMediaLayout();
            }
            LocationSettings::self()->save();
        } else {
            PlaylistSettings::setLastPlaylistIndex(m_playlistModel->getPlayingVideo());
            PlaylistSettings::self()->save();
        }
    }
}

void MpvObject::loadMultiVideo(const QString &jsonPath, bool updateLastPlayedFile) {
    resetDeck();
#ifdef MULTI_VIDEO_LAYER
    const QString resolvedPath = PathUtils::checkAndCorrectPath(jsonPath, {});
    const QString path = resolvedPath.isEmpty() ? PathUtils::toLocalPath(jsonPath) : resolvedPath;
    m_layoutRememberFile.clear();
    m_guessGridModeOnVideoReconfig = false;
    m_gridGuessPlaylistItem.clear();
    // The composition has its own modes; the tag of its master preview says nothing about them.
    m_stereoTagWait = StereoTagWait::None;

    // Set m_loadedFileStructure so setLoadedAsCurrentEditItem() (called from
    // MPV_EVENT_FILE_LOADED after the master file loads) creates the PlayListItem
    // with the cplaymulti file as filePath(), enabling correct "Save as cplayfile" behaviour.
    m_loadedFileStructure = path;

    // Store the cplaymulti file path for SaveAsCPlayFile dialog
    m_multiVideoConfigPath = jsonPath;

    // Read the JSON content from the file
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        sgct::Log::Warning(std::format("MpvObject::loadMultiVideo: cannot open '{}'",
                                        path.toStdString()));
        return;
    }
    const std::string jsonContent = ShowPackage::compositionForPlayback(TextEncoding::toUtf8(f.readAll()), path).toStdString();
    f.close();

    // Parse to find master.file and optional parameters for the master preview playback
    try {
        nlohmann::json doc = nlohmann::json::parse(jsonContent);
        if (doc.contains("master") && doc["master"].contains("file")) {
            QString masterFile = QString::fromStdString(doc["master"]["file"].get<std::string>());

            // Parse optional master parameters BEFORE loading the file
            int gridVal = 0;
            int stereoVal = 0;
            QString masterAudioFile;
            // An explicit "audio": false silences the master preview, e.g. when the
            // composition plays its audio on a node instead. Absent keeps the app settings.
            bool masterAudioDisabled = false;
            bool hasGridMode = false;
            bool hasStereoMode = false;

            try {
                if (doc["master"].contains("gridMode") && doc["master"]["gridMode"].is_string()) {
                    std::string gm = doc["master"]["gridMode"].get<std::string>();
                    if (gm == "Plane")      gridVal = 1;
                    else if (gm == "Dome")  gridVal = 2;
                    else if (gm == "Sphere_EQR") gridVal = 3;
                    else if (gm == "Sphere_EAC") gridVal = 4;
                    hasGridMode = true;
                }
                if (doc["master"].contains("stereoMode") && doc["master"]["stereoMode"].is_string()) {
                    std::string sm = doc["master"]["stereoMode"].get<std::string>();
                    if (sm == "SBS_3D")  stereoVal = 1;
                    else if (sm == "TB_3D")   stereoVal = 2;
                    else if (sm == "TBF_3D")  stereoVal = 3;
                    hasStereoMode = true;
                }
                if (doc["master"].contains("audio") && doc["master"]["audio"].is_boolean()) {
                    masterAudioDisabled = !doc["master"]["audio"].get<bool>();
                }
                // Parse optional separate audio file for the master reference video
                if (doc["master"].contains("audioFile") && doc["master"]["audioFile"].is_string()) {
                    masterAudioFile = QString::fromStdString(doc["master"]["audioFile"].get<std::string>());
                }
            } catch (...) {
                sgct::Log::Warning("MpvObject::loadMultiVideo: failed to parse master parameters");
            }

            if (!masterFile.isEmpty()) {
                QString fileToLoad = PathUtils::toLocalPath(masterFile);

                QFileInfo jsonFileInfo(path);
                QStringList fileSearchPaths;
                fileSearchPaths.append(jsonFileInfo.absoluteDir().absolutePath());
                fileSearchPaths.append(LocationSettings::cPlayFileLocation());
                fileSearchPaths.append(LocationSettings::cPlayMediaLocation());
                fileSearchPaths.append(LocationSettings::univiewVideoLocation());

                QFileInfo fileInfo(fileToLoad);
                if (!fileInfo.exists()) {
                    fileToLoad = checkAndCorrectPath(masterFile, fileSearchPaths);
                }

                // Build loadfile command with audio-file option (mirrors MpvObject::loadItem behavior)
                QStringList optionsList;
                if (masterAudioDisabled) {
                    // Per-file option: reset by mpv when the next file is loaded.
                    optionsList << QStringLiteral("aid=no");
                }
                else if (!masterAudioFile.isEmpty()) {
                    QString audioFileToLoad = PathUtils::toLocalPath(masterAudioFile);
                    QFileInfo audioFileInfo(audioFileToLoad);
                    if (!audioFileInfo.exists()) {
                        audioFileToLoad = checkAndCorrectPath(masterAudioFile, fileSearchPaths);
                    }

                    if(!audioFileToLoad.isEmpty())
                        optionsList << loadOption("audio-file", audioFileToLoad);
                }

                QString options = optionsList.join(QStringLiteral(","));

                if (!fileToLoad.isEmpty()) {
                    QStringList newCommand = QStringList() << QStringLiteral("loadfile") 
                                                           << fileToLoad 
                                                           << QStringLiteral("replace");
#if MPV_CLIENT_API_VERSION >= MPV_MAKE_VERSION(2, 3)
                    newCommand << QStringLiteral("0");
#endif
                    if (!options.isEmpty()) {
                        newCommand << options;
                    }

                    if (!SyncHelper::instance().configuration.logFile.empty()
                        || !SyncHelper::instance().configuration.logLevel.empty()) {
                        qInfo() << newCommand;
                    }
                    command(newCommand, true);

                    // Store the audio file for reference (used by separateAudioFile() getter)
                    m_separateAudioFile = masterAudioFile;
                } else {
                    sgct::Log::Warning(std::format("MpvObject::loadMultiVideo: could not resolve master preview file '{}'; nodes will still receive the composition", masterFile.toStdString()));
                }

                // Apply optional master parameters AFTER loading (gridMode, stereoMode)
                if (hasGridMode) {
                    setGridToMapOn(gridVal);
                }
                if (hasStereoMode) {
                    setStereoscopicMode(stereoVal);
                }
            }
        }

        m_playSectionsModel->setCurrentEditItemLoaded(false);

        if (updateLastPlayedFile) {
            LocationSettings::setLastPlayedFile(path);
            updateRecentLoadedMediaFiles(path);
        }
        else {
            PlaylistSettings::setLastPlaylistIndex(m_playlistModel->getPlayingVideo());
            PlaylistSettings::self()->save();
        }
    } catch (const std::exception& e) {
        sgct::Log::Error(std::format("MpvObject::loadMultiVideo: JSON parse error: {}", e.what()));
    }

    // In multivideo mode the nodes render per-node sub-players, so they must NOT
    // load any file into their main mpv instance. Clear the regular-file load state
    // (which may be stale from a previously played video) to avoid loading an
    // unrelated file and leaking its audio on the nodes.
    SyncHelper::instance().updateMpv([&](auto& v) {
        v.loadedFile.clear();
        v.nodeMediaMap.clear();
        v.overlayFile.clear();
        v.overlayFileDirty = true;
        v.loadFile = false;
        v.multiVideoConfig = jsonContent;
        v.multiVideoConfigDirty = true;
        v.multiVideoEnabled = true;
    });
    // The nodes do not report the per-node sub-players.
    NodeLoaderVerifier::instance().beginMainVideoLoad(false);
#else
    (void)jsonPath;
#endif
}

void MpvObject::probeLayoutForFile(const QString &file, bool guessGridMode) {
    QString path = PathUtils::toLocalPath(file);
    if (!QFileInfo::exists(path)) {
        Q_EMIT layoutProbed(file, -1, -1);
        return;
    }
    guessGridMode = guessGridMode && PresentationSettings::guessGridModeOnDragAndDrop();

    QPointer<MpvObject> self(this);
    std::thread(guardedThread("video size check", [self, file, path, guessGridMode]() {
        int w = 0, h = 0, stereoMode = -1;
        int gridMode = -1;
        if (MediaSizeProbe::probe(path, w, h, stereoMode) && guessGridMode)
            gridMode = BaseLayer::guessGridModeFromSize(w, h, -1, stereoMode);
        QMetaObject::invokeMethod(QCoreApplication::instance(), [self, file, gridMode, stereoMode]() {
            if (self)
                Q_EMIT self->layoutProbed(file, gridMode, stereoMode);
        }, Qt::QueuedConnection);
    })).detach();
}

int MpvObject::addFileToPlaylist(const QString &file, int index, bool guessGridMode) {
    // Read the file's details without loading it: adding a multi-video entry must not start it.
    QString fileToAdd = PathUtils::toLocalPath(file);
    if (!QFileInfo::exists(fileToAdd))
        return -1;
    auto *item = new PlayListItem(fileToAdd);
    item->loadDetailsFromDisk();
    item->setGuessGridModeOnLoad(guessGridMode && !item->hasDescriptionFile());

    const int row = m_playlistModel->insertItem(index, item);
    Q_EMIT playlistModelChanged();
    return row;
}

void MpvObject::clearPlaylist() {
    resetDeck();
    m_playlistModel->clear();
    Q_EMIT playlistModelChanged();
}

void MpvObject::setLoadedAsCurrentEditItem() {
    if (m_loadedFileStructure.isEmpty())
        return;

    m_currentSectionsIndex = -1;
    PlayListItem newCurrentItem(m_loadedFileStructure);

    if (!m_playSectionsModel->isEmpty())
        newCurrentItem.setData(m_playSectionsModel->currentEditItem()->data());

    newCurrentItem.setMediaFile(QString::fromStdString(SyncHelper::instance().variables.loadedFile));
    newCurrentItem.setSeparateOverlayFile(QString::fromStdString(SyncHelper::instance().variables.overlayFile));
    newCurrentItem.setSeparateAudioFile(separateAudioFile());
    newCurrentItem.setMediaTitle(mediaTitle());
    newCurrentItem.setDuration(duration());
    newCurrentItem.setGridToMapOn(gridToMapOn());
    newCurrentItem.setStereoVideo(stereoscopicMode());
    newCurrentItem.setEofMode(eofMode());
    newCurrentItem.setRotateX(m_rotate.x());
    newCurrentItem.setRotateY(m_rotate.y());
    newCurrentItem.setRotateZ(m_rotate.z());
    newCurrentItem.setPlanePlacementData(currentPlanePlacement());
    newCurrentItem.setFisheyeCropData(m_fisheyeCrop);

    // Set multi-video config file if we're in multi-video mode
    if (SyncHelper::instance().variables.multiVideoEnabled && !m_multiVideoConfigPath.isEmpty()) {
        newCurrentItem.setMultivideoConfigFile(m_multiVideoConfigPath);
        newCurrentItem.setUseMultivideoConfig(true);
    }

    m_playSectionsModel->updateCurrentEditItem(newCurrentItem);
}

QVariantMap MpvObject::standby() const {
    const auto &deck = *m_deck;
    static const QStringList states{QStringLiteral("idle"), QStringLiteral("loading"),
        QStringLiteral("ready"), QStringLiteral("fading"), QStringLiteral("failed")};
    return {{QStringLiteral("state"), states.at(deck.stage)}, {QStringLiteral("id"), deck.id},
            {QStringLiteral("index"), deck.index}, {QStringLiteral("position"), deck.start},
            {QStringLiteral("duration"), deck.mediaDuration},
            {QStringLiteral("section"), deck.section},
            {QStringLiteral("from"), deck.rangeStart}, {QStringLiteral("to"), deck.rangeEnd},
            {QStringLiteral("seekable"), deck.seekable}};
}

QVariantList MpvObject::preparedSections() const {
    QVariantList sections;
    if (m_deck->index >= 0) {
        for (const auto &section : m_deck->data.m_sections)
            sections.append(QVariantMap{{QStringLiteral("title"), section.title},
                                        {QStringLiteral("start"), section.startTime}});
    }
    return sections;
}

// Intersect the section with the playlist trim. Duration is unknown until
// the standby decoder has opened the file.
static std::pair<double, double> preparedRange(const PlayListItemData &data, int section, double duration) {
    double from = data.useListFileStartTime() ? data.listFileStartTime() : 0.;
    double to = duration > 0 ? duration : std::numeric_limits<double>::infinity();
    if (data.useListFileEndTime())
        to = std::min(to, data.listFileEndTime());
    if (section >= 0) {
        const auto &part = data.m_sections.at(section);
        from = std::max(from, part.startTime);
        if (part.endTime > part.startTime)
            to = std::min(to, part.endTime);
    }
    return {from, to};
}

int MpvObject::prepareVideo(int index, int section, double position, int audio) {
    auto &deck = *m_deck;
    auto &sync = SyncHelper::instance();
    auto item = m_playlistModel->getItem(index);
    if (!item || deck.stage == SecondDeck::Fading || sync.variables.multiVideoEnabled
        || !std::isfinite(position) || (position < 0 && position != -1) || section < -2
        || audio < -1 || audio == std::numeric_limits<int>::max())
        return 0;
    item->loadDetailsFromDisk();
    const auto data = item->data();
    if (item->useMultivideoConfig() || data.mediaFile().isEmpty() || section >= data.m_sections.size())
        return 0;
    const auto [from, to] = preparedRange(data, section, 0.);
    const double start = position >= 0 ? position : from;
    if (!std::isfinite(start) || start < 0 || start < from || start >= to)
        return 0;

    resetDeck();
    if (!deck.handle) {
        mpv_handle *handle = mpv_create();
        if (!handle)
            return 0;
        mpv_set_option_string(handle, "vo", "libmpv");
        mpv::qt::set_frame_timing(handle);
        mpv_set_option_string(handle, "jack-name", deck.jackName.c_str());
        // The same logging as the first player, which this one replaces at a Take.
        const bool cliLogging = !sync.configuration.logFile.empty() || !sync.configuration.logLevel.empty();
        if (cliLogging) {
            mpv_set_option_string(handle, "terminal", "yes");
            mpv_set_option_string(handle, "msg-level", "all=v");
        }
        mpv_request_log_messages(handle, m_mpvLogLevel.c_str());
        mpv::qt::load_configurations(handle, QString::fromStdString(sync.configuration.confAll), cliLogging);
        mpv::qt::load_configurations(handle, QString::fromStdString(sync.configuration.confMasterOnly), cliLogging);
        observePlayer(handle);
        if (mpv_initialize(handle) < 0) {
            mpv_terminate_destroy(handle);
            return 0;
        }
        std::lock_guard lock(m_renderMutex);
        deck.handle = handle;
    }

    ++deck.id;
    deck.seekFromId = 0;
    deck.index = index;
    deck.item = item;
    deck.data = data;
    deck.section = std::max(-1, section);
    deck.start = start;
    deck.rangeStart = from;
    deck.rangeEnd = std::isfinite(to) ? to : 0.;
    deck.mediaDuration = 0.;
    deck.seekable = false;
    deck.audio = audio;
    deck.stage = SecondDeck::Loading;
    deck.clock.start();
    deck.started = deck.restarted = false;
    deck.entry = -1;
    deck.timer.start(16);
    mpvRedraw(this); // GL context creation belongs to the primary view's render thread.
    Q_EMIT preparedSectionsChanged();
    Q_EMIT standbyChanged();
    return deck.id;
}

int MpvObject::seekPreparedVideo(int id, double position) {
    const auto &deck = *m_deck;
    if (deck.stage != SecondDeck::Ready || deck.id != id || !std::isfinite(position))
        return 0;

    // The timeline spans the file. Only playlist trims limit a manual cue.
    const auto [from, to] = preparedRange(deck.data, -1, deck.mediaDuration);
    position = std::clamp(position, from, std::max(from, to - 0.001));
    int section = deck.section;
    if (section < 0 || position < deck.rangeStart || position >= deck.rangeEnd) {
        // As in the movie view, prefer the chosen section in an overlap.
        section = -1;
        for (int i = 0; i < deck.data.m_sections.size(); ++i) {
            const auto &part = deck.data.m_sections.at(i);
            if (position >= part.startTime && position < part.endTime) {
                section = i;
                break;
            }
        }
    }
    return seekPrepared(id, section, position);
}

int MpvObject::selectPreparedSection(int id, int section) {
    return seekPrepared(id, section, std::nullopt);
}

int MpvObject::seekPrepared(int id, int section, std::optional<double> requestedPosition) {
    auto &deck = *m_deck;
    if (deck.stage != SecondDeck::Ready || deck.id != id || !deck.seekable
        || section < -1 || section >= deck.data.m_sections.size())
        return 0;
    const auto [from, to] = preparedRange(deck.data, section, deck.mediaDuration);
    const double position = requestedPosition.value_or(from);
    if (!std::isfinite(position) || position < from || position >= to)
        return 0;
    if (position == deck.start && section == deck.section)
        return id;

    // Keep the paused player and its selected tracks. A new token invalidates
    // any queued Take and forces the nodes to acknowledge the new start frame.
    deckTick();
    if (deck.stage != SecondDeck::Ready || deck.id != id)
        return 0;
    const auto result = mpv::qt::command(deck.handle, QStringList{
        QStringLiteral("seek"), QString::number(position, 'f', 6), QStringLiteral("absolute+exact")});
    if (mpv::qt::is_error(result))
        return 0;
    deck.seekFromId = id;
    ++deck.id;
    deck.section = section;
    deck.rangeStart = from;
    deck.rangeEnd = std::isfinite(to) ? to : 0.;
    deck.start = position;
    deck.restarted = false;
    deck.stage = SecondDeck::Loading;
    {
        std::lock_guard lock(m_renderMutex);
        deck.rendered = false;
        deck.size = {};
    }
    deck.clock.restart();
    deck.timer.start(16);
    Q_EMIT standbyChanged();
    return deck.id;
}

bool MpvObject::discardVideo(int id) {
    if (id <= 0 || id != m_deck->id || m_deck->stage == SecondDeck::Fading || m_deck->stage == SecondDeck::Idle)
        return false;
    resetDeck();
    return true;
}

void MpvObject::resetDeck(bool failed) {
    auto &deck = *m_deck;
    if (deck.stage == SecondDeck::Idle)
        return;
    deck.timer.stop();
    if (deck.stage == SecondDeck::Fading)
        setProperty(QStringLiteral("volume"), deck.volume);
    {
        std::lock_guard lock(m_renderMutex);
        deck.progress = 1.f;
        deck.size = {};
        deck.rendered = false;
    }
    {
        auto &sync = SyncHelper::instance();
        std::lock_guard lock(sync.stateMutex);
        // Preserve the promotion token until encode() has sent the load, even
        // when a very short transition finishes between two cluster frames.
        const int pending = sync.variables.loadFile ? sync.mix.takeId : 0;
        sync.mix = {};
        sync.mix.takeId = pending;
    }
    mpv::qt::set_property(deck.handle, QStringLiteral("volume"), 0);
    mpv::qt::command(deck.handle, QStringList{QStringLiteral("stop")});
    // Log what is queued now, such as the error behind a failed load. Callers
    // return right after this, so no event the caller still waits for is lost.
    drainStandbyEvents(deck.handle);
    deck.stage = failed ? SecondDeck::Failed : SecondDeck::Idle;
    if (!failed) {
        deck.index = -1;
        deck.section = -1;
        deck.item.clear();
        Q_EMIT preparedSectionsChanged();
    }
    mpvRedraw(this);
    Q_EMIT standbyChanged();
}

void MpvObject::deckTick() {
    auto &deck = *m_deck;
    auto &sync = SyncHelper::instance();
    if (deck.stage == SecondDeck::Fading) {
        const float t = std::min(1.f, float(deck.clock.elapsed()) / deck.duration);
        // mpv's volume control is cubic. Ramp actual gain, keeping the operator's
        // volume (and the volume seen by other layers) independent of the mix.
        mpv::qt::set_property(deck.handle, QStringLiteral("volume"), deck.volume * std::cbrt(1. - t));
        setProperty(QStringLiteral("volume"), deck.volume * std::cbrt(double(t)));
        {
            std::lock_guard lock(m_renderMutex);
            deck.progress = t;
        }
        {
            std::lock_guard lock(sync.stateMutex);
            sync.mix.progress = t;
        }
        mpvRedraw(this); // also dissolve when both players are paused
        drainStandbyEvents(deck.handle); // the outgoing player's messages
        if (t >= 1.f)
            resetDeck();
        return;
    }
    if (deck.stage != SecondDeck::Loading && deck.stage != SecondDeck::Ready)
        return;
    if (!deck.item || m_playlistModel->getItem(deck.index) != deck.item || deck.item->mediaFile() != deck.data.mediaFile()) {
        resetDeck();
        return;
    }
    if (deck.stage == SecondDeck::Loading && deck.clock.elapsed() > 30000) {
        resetDeck(true);
        return;
    }

    bool rendered, initFailed;
    {
        std::lock_guard lock(m_renderMutex);
        initFailed = deck.initFailed;
        if (!initFailed && !deck.gl)
            return;
        rendered = deck.rendered;
    }
    if (initFailed) {
        resetDeck(true);
        return;
    }
    if (deck.entry < 0) {
        for (auto key : {"audio-device", "ao", "audio-file-auto", "alang", "slang", "sub-auto",
                         "hwdec", "speed", "contrast", "brightness", "gamma", "saturation",
                         "screenshot-template", "screenshot-format"}) {
            const QString name = QString::fromLatin1(key);
            const QVariant value = getProperty(name);
            if (!mpv::qt::is_error(value))
                mpv::qt::set_property(deck.handle, name, value);
        }
        mpv_set_property_string(deck.handle, "pause", "yes");
        mpv_set_property_string(deck.handle, "mute", "yes");
        mpv_set_property_string(deck.handle, "volume", "0");
        mpv_set_property_string(deck.handle, "volume-max", "100");
        mpv_set_property_string(deck.handle, "keep-open", "yes");
        mpv_set_property_string(deck.handle, "loop-file", "no");
        mpv_set_property_string(deck.handle, "ab-loop-a", "no");
        mpv_set_property_string(deck.handle, "ab-loop-b", "no");
        mpv_set_property_string(deck.handle, "aid", "auto");
        if (deck.audio >= 0)
            mpv::qt::set_property(deck.handle, QStringLiteral("aid"), deck.audio + 1);
        drainStandbyEvents(deck.handle);
        const auto result = mpv::qt::command(deck.handle, mediaCommand(deck.data, QStringLiteral("replace"), deck.start));
        if (mpv::qt::is_error(result)) {
            resetDeck(true);
            return;
        }
        // Match START_FILE by playlist entry so a superseded load cannot become ready.
        deck.entry = result.toMap().value(QStringLiteral("playlist_entry_id"), 0).toLongLong();
    }

    for (;;) {
        const auto *event = mpv_wait_event(deck.handle, 0);
        if (event->event_id == MPV_EVENT_NONE)
            break;
        if (event->event_id == MPV_EVENT_LOG_MESSAGE) {
            logMpvMessage(event, StandbyLogPrefix);
        } else if (event->event_id == MPV_EVENT_START_FILE) {
            deck.started = !deck.entry || static_cast<mpv_event_start_file *>(event->data)->playlist_entry_id == deck.entry;
        } else if (deck.started && event->event_id == MPV_EVENT_END_FILE) {
            resetDeck(true);
            return;
        } else if (deck.started && !deck.restarted && event->event_id == MPV_EVENT_PLAYBACK_RESTART) {
            const auto read = [&](const char *key) {
                return mpv::qt::get_property(deck.handle, QString::fromLatin1(key));
            };
            const QSize size(read("width").toInt(), read("height").toInt());
            deck.mediaDuration = read("duration").toDouble();
            if (size.isEmpty() || (deck.audio >= 0 && read("aid").toInt() != deck.audio + 1)
                || (deck.mediaDuration > 0 && deck.start >= deck.mediaDuration)) {
                resetDeck(true);
                return;
            }
            const auto [from, to] = preparedRange(deck.data, deck.section, deck.mediaDuration);
            deck.rangeStart = from;
            deck.rangeEnd = std::isfinite(to) ? to : 0.;
            deck.seekable = read("seekable").toBool() && deck.rangeEnd > deck.rangeStart;
            deck.restarted = true;
            if (const auto tag = StereoTag::read(deck.handle))
                deck.frameFit.apply(deck.handle, *tag);
            {
                std::lock_guard lock(m_renderMutex);
                deck.size = size;
            }
            mpvRedraw(this);
            Q_EMIT standbyChanged();
            cplay::sync::MainVideoMix next;
            next.prepareId = deck.id;
            next.seekFromId = deck.seekFromId;
            next.position = deck.start;
            next.audioId = read("aid").toInt();
            if (read("current-tracks/audio/external").toBool())
                next.audioTrackFile = QFileInfo(read("current-tracks/audio/external-filename").toString()).fileName().toStdString();
            deck.lastPublish = deck.clock.elapsed();
            nodeMainVideoFiles(deck.data.mediaFile(), next.loadedFile, next.nodeMediaMap);
            next.dirty = true;
            std::lock_guard lock(sync.stateMutex);
            next.takeId = sync.mix.takeId;
            sync.mix = std::move(next);
        }
    }

    if (!rendered)
        return;
    using Progress = MpvLayer::LoadProgress;
    const auto progress = sync.variables.syncOn ? NodeLoaderVerifier::instance().standbyProgress(deck.id) : Progress::Ready;
    if (progress == Progress::Loading && deck.clock.elapsed() - deck.lastPublish >= 1000) {
        // A node may join after the initial packet. Already prepared nodes
        // ignore the repeated id, so they keep their decoded frame.
        std::lock_guard lock(sync.stateMutex);
        sync.mix.dirty = true;
        deck.lastPublish = deck.clock.elapsed();
    }
    if (progress == Progress::Failed) {
        resetDeck(true);
    } else if (progress == Progress::Ready && deck.stage != SecondDeck::Ready) {
        deck.stage = SecondDeck::Ready;
        deck.timer.setInterval(250);
        // Its audio output is open now: give it the live player's JACK routing.
        cplay::audio::mirrorJackConnections(deck.liveJackName, deck.jackName);
        Q_EMIT standbyChanged();
    } else if (progress == Progress::Loading && deck.stage == SecondDeck::Ready) {
        deck.stage = SecondDeck::Loading;
        deck.clock.restart();
        deck.lastPublish = 0;
        Q_EMIT standbyChanged();
    }
}

bool MpvObject::takeVideo(int id, int play) {
    auto &deck = *m_deck;
    auto &sync = SyncHelper::instance();
    if (deck.stage != SecondDeck::Ready || id != deck.id || play < -1 || play > 1)
        return false;
    deckTick();
    if (deck.stage != SecondDeck::Ready)
        return false;

    cancelFadeToHere();
    // Again, for routing changed since Ready. The incoming player starts silent.
    cplay::audio::mirrorJackConnections(deck.liveJackName, deck.jackName);
    std::swap(deck.liveJackName, deck.jackName);
    deck.volume = volume();
    const bool muted = getProperty(QStringLiteral("mute")).toBool();
    const bool startPlaying = play < 0 ? autoPlay() : play == 1;
    deck.duration = std::max(1, int(PlaybackSettings::fadeDuration()));
    deck.stage = SecondDeck::Fading;
    m_playWhenNodesReady = false;
    mpv_set_wakeup_callback(mpv, nullptr, nullptr);
    // Keep the swap and placement updates in the same rendered frame.
    std::lock_guard renderLock(m_renderMutex);
    {
        std::swap(mpv, deck.handle);
        std::swap(mpv_gl, deck.gl);
        std::swap(mpv_fbo, deck.fbo);
        std::swap(m_mpvFences, deck.fences);
        std::swap(m_frameFit, deck.frameFit);
        m_videoWidth = deck.size.width();
        m_videoHeight = deck.size.height();
        m_pendingVideoWidth = m_pendingVideoHeight = 0;
        deck.progress = deck.fbo && m_fboReady ? 0.f : 1.f;
        m_fboReady = true;
    }
    readPlayerValues();
    MainVideoClock::instance().follow(mpv);
    // Nodes already acknowledged the standby. Publish the entire promotion
    // without starting another load barrier or seeking the prepared decoder.
    const int loadId = NodeLoaderVerifier::instance().beginMainVideoLoad(false);
    const double startPosition = position();
    const int track = audioId();
    sync.updateMpv([&](auto& v) {
        sync.mix.prepareId = 0;
        sync.mix.takeId = id;
        sync.mix.progress = deck.progress;
        sync.mix.dirty = false;
        v.loadedFile = sync.mix.loadedFile;
        v.nodeMediaMap = sync.mix.nodeMediaMap;
        v.overlayFile = deck.data.separateOverlayFile().toStdString();
        v.overlayFileDirty = true;
        v.loadFileId = loadId;
        v.loadFile = true;
        v.multiVideoEnabled = false;
        v.multiVideoConfigDirty = false;
        v.timePosition = startPosition;
        v.timeDirty = false;
        v.paused = !startPlaying;
        v.masterHasAudio = track > 0;
        v.masterDuration = deck.mediaDuration;
        v.audioId = track;
        v.audioTrackFile = sync.mix.audioTrackFile;
        v.eqDirty = v.speedDirty = true;
        if (v.subtitleText)
            static_cast<TextLayer *>(v.subtitleText)->setText("");
    });
    MainVideoClock::instance().positionStored();
    m_eofHandled = false;
    m_startTime = deck.data.useListFileStartTime() ? deck.data.listFileStartTime() : -1;
    m_endTime = deck.data.useListFileEndTime() ? deck.data.listFileEndTime() : -1;
    if (deck.data.useListStereoMode())
        deck.data.m_stereoVideo = deck.data.listStereoMode();
    if (deck.data.useListGridMode())
        deck.data.m_gridToMapOn = deck.data.listGridMode();
    applyItem(deck.data, true);
    m_loadCommand = mediaCommand(deck.data, QStringLiteral("replace"));
    m_playlistModel->setPlayingVideo(deck.index);
    m_playSectionsModel->updateCurrentEditItem(*deck.item);
    // Its first frame is decoded already, so no event will bring the tag.
    if (m_stereoTagWait != StereoTagWait::None) {
        if (const auto tag = StereoTag::read(mpv))
            applyStereoTag(*tag);
    }
    if (deck.item->guessGridModeOnLoad() && !deck.data.useListGridMode()
        && PresentationSettings::guessGridModeOnDragAndDrop()) {
        m_gridGuessPlaylistItem = deck.item;
        applyGuessedGridMode();
    }
    m_playSectionsModel->setCurrentEditItemLoaded(true);
    setLoadedAsCurrentEditItem();
    Q_EMIT playSectionsModelChanged();
    setProperty(QStringLiteral("mute"), muted);
    mpv_set_wakeup_callback(mpv, MpvObject::mpvEvents, this);
    Q_EMIT mediaTitleChanged();
    Q_EMIT durationChanged();
    Q_EMIT remainingChanged();
    Q_EMIT planeChanged();
    Q_EMIT positionChanged();
    Q_EMIT audioIdChanged();
    Q_EMIT fileLoaded();
    applySection(deck.section, false);
    setPause(!startPlaying);
    deck.clock.start();
    deck.timer.start(16);
    Q_EMIT standbyChanged();
    if (deck.progress == 1.f)
        resetDeck();
    else
        mpvRedraw(this);
    return true;
}

void MpvObject::loadSection(int playSectionsIndex) {
    applySection(playSectionsIndex, true);
}

void MpvObject::applySection(int playSectionsIndex, bool seek) {
    if (m_playSectionsModel->currentEditItem()) {
        m_currentSectionsIndex = -1; // Disabling current section first

        if (playSectionsIndex < 0 || playSectionsIndex >= m_playSectionsModel->getNumberOfSections()) {
            m_currentSection = PlayListItemData::Section(QStringLiteral(""), 0, 0, 0);
            if (SyncHelper::instance().variables.loopTimeEnabled) {
                SyncHelper::instance().updateMpv([&](auto& v) {
                    v.loopTimeA = 0;
                    v.loopTimeB = 0;
                    v.loopTimeEnabled = false;
                    v.loopTimeDirty = true;
                });
                setProperty(QStringLiteral("ab-loop-a"), QStringLiteral("no"));
                setProperty(QStringLiteral("ab-loop-b"), QStringLiteral("no"));
            }
            m_playSectionsModel->setPlayingSection(m_currentSectionsIndex);
            Q_EMIT sectionLoaded(m_currentSectionsIndex);
            return;
        }

        m_currentSection = m_playSectionsModel->currentEditItem()->getSection(playSectionsIndex);
        if (seek)
            setPosition(m_currentSection.startTime);
        if (m_currentSection.eosMode == 4) {
            SyncHelper::instance().updateMpv([&](auto& v) {
                v.loopTimeA = m_currentSection.startTime;
                v.loopTimeB = m_currentSection.endTime;
                v.loopTimeEnabled = true;
                v.loopTimeDirty = true;
            });
            setProperty(QStringLiteral("ab-loop-a"), m_currentSection.startTime);
            setProperty(QStringLiteral("ab-loop-b"), m_currentSection.endTime);
        } else if (SyncHelper::instance().variables.loopTimeEnabled) {
            SyncHelper::instance().updateMpv([&](auto& v) {
                v.loopTimeA = 0;
                v.loopTimeB = 0;
                v.loopTimeEnabled = false;
                v.loopTimeDirty = true;
            });
            setProperty(QStringLiteral("ab-loop-a"), QStringLiteral("no"));
            setProperty(QStringLiteral("ab-loop-b"), QStringLiteral("no"));
        }
        m_currentSectionsIndex = playSectionsIndex; // Enabling new section
        m_playSectionsModel->setPlayingSection(m_currentSectionsIndex);
        Q_EMIT sectionLoaded(m_currentSectionsIndex);
    }
}

void MpvObject::loadItem(int playListIndex, bool updateLastPlayedFile) {
    if (playListIndex < 0 || playListIndex >= m_playlistModel->getPlayListSize()) {
        return;
    }
    m_layoutRememberFile.clear();

    try {
        QPointer<PlayListItem> item = m_playlistModel->getItem(playListIndex);
        if (!item) {
            qWarning() << QStringLiteral("PlayListItem pointer was null");
            return;
        }
        item->loadDetailsFromDisk();

        // Notify the view of any data changes from loading the description file
        // (e.g. stereoVideo, gridToMapOn, duration, etc.) before setPlayingVideo
        // which only emits PlayingRole.
        m_playlistModel->refreshItem(playListIndex);

        PlayListItemData pld = item->data();

        // List overrides take priority over cplayfile values
        if (pld.m_useListStereoMode)
            pld.m_stereoVideo = pld.m_listStereoMode;

        if (pld.m_useListGridMode)
            pld.m_gridToMapOn = pld.m_listGridMode;

        if (pld.m_useListAudioFile && !pld.m_listAudioFile.isEmpty())
            pld.m_separateAudioFile = pld.m_listAudioFile;

        // Store list file start/end times for position checks
        m_startTime = pld.m_useListFileStartTime ? pld.m_listFileStartTime : -1.0;
        m_endTime = pld.m_useListFileEndTime ? pld.m_listFileEndTime : -1.0;

#ifdef MULTI_VIDEO_LAYER
        // A *.cplaymulti entry, or a *.cplayfile that refers to one: start the composition.
        // loadMultiVideo() loads the master reference and sends the composition to the nodes.
        if (item->useMultivideoConfig() && !item->multivideoConfigFile().isEmpty()) {
            m_guessGridModeOnVideoReconfig = false;
            m_gridGuessPlaylistItem.clear();
            m_currentSectionsIndex = -1;
            loadMultiVideo(item->multivideoConfigFile(), updateLastPlayedFile);

            // Playlist entry overrides for the master preview, after the composition's own modes.
            if (pld.m_useListGridMode && pld.m_gridToMapOn >= 0)
                setGridToMapOn(pld.m_gridToMapOn);
            if (pld.m_useListStereoMode && pld.m_stereoVideo >= 0)
                setStereoscopicMode(pld.m_stereoVideo);
            if (pld.eofMode() >= 0)
                setEofMode(pld.eofMode());
            setFisheyeCropData(pld.fisheyeCrop());

            m_playSectionsModel->updateCurrentEditItem(*item);
            Q_EMIT playSectionsModelChanged();
            m_playSectionsModel->setCurrentEditItemLoaded(true);
            return;
        }
#endif

        loadItem(pld, updateLastPlayedFile);
        // A list grid mode is the user's choice, keep it over the guess.
        if (item->guessGridModeOnLoad() && !pld.m_useListGridMode
            && PresentationSettings::guessGridModeOnDragAndDrop()) {
            m_guessGridModeOnVideoReconfig = true;
            m_gridGuessPlaylistItem = item;
        }
        m_playSectionsModel->updateCurrentEditItem(*item);
        Q_EMIT playSectionsModelChanged();
        m_playSectionsModel->setCurrentEditItemLoaded(true);
    } catch (...) {
    }
}

void MpvObject::loadItem(PlayListItemData itemData, bool updateLastPlayedFile, QString flag) {
    resetDeck();
    setAudioId(-1);
    command(mediaCommand(itemData, flag), true);
    syncMainVideoLoad(itemData.mediaFile(), itemData.separateOverlayFile());
    applyItem(itemData, updateLastPlayedFile);
}

void MpvObject::applyItem(const PlayListItemData& itemData, bool updateLastPlayedFile) {
    m_layoutRememberFile.clear();
    try {
        m_guessGridModeOnVideoReconfig = false;
        m_gridGuessPlaylistItem.clear();
        m_loadedFileStructure = itemData.filePath();
        m_currentSectionsIndex = -1;
        m_separateAudioFile = itemData.useListAudioFile() && !itemData.listAudioFile().isEmpty()
            ? itemData.listAudioFile() : itemData.separateAudioFile();

        if (itemData.gridToMapOn() >= 0)
            setGridToMapOn(itemData.gridToMapOn());

        if (itemData.stereoVideo() >= 0)
            setStereoscopicMode(itemData.stereoVideo());
        else
            m_stereoTagWait = StereoTagWait::Loading;

        if (itemData.saveOrientation() && itemData.gridToMapOn() >= 2) {
            if (itemData.gridToMapOn() > 2) {
                setRotate(QVector3D(itemData.rotateX(), itemData.rotateY(), itemData.rotateZ()));
            } else {
                setRotate(QVector3D(GridSettings::surfaceRotateX(), itemData.rotateY(), GridSettings::surfaceRotateZ()));
            }
        }
        else {
            setRotate(QVector3D(GridSettings::surfaceRotateX(), GridSettings::surfaceRotateY(), GridSettings::surfaceRotateZ()));
        }

        // A file with a saved plane placement puts the main video plane there. The next file
        // without one goes back to the startup values from the grid settings, but plane values
        // changed by hand are kept while no file placed the plane.
        if (itemData.savePlanePlacement()) {
            applyPlanePlacement(itemData.planePlacement());
            m_planePlacedByFile = true;
        } else if (m_planePlacedByFile) {
            resetPlanePlacement();
            m_planePlacedByFile = false;
        }

        // Every file sets the crop: one without a crop turns it off.
        setFisheyeCropData(itemData.fisheyeCrop());

        if (itemData.eofMode() >= 0)
            setEofMode(itemData.eofMode());

        if (updateLastPlayedFile) {
            LocationSettings::setLastPlayedFile(itemData.filePath());
            updateRecentLoadedMediaFiles(itemData.filePath());
            // A plain media file (not a C-Play file with its own modes) remembers the
            // layout it is shown with, for opening it again from the recent list.
            if (isPlainMediaFile(itemData.filePath()) && !Autosave::isAutosave(itemData.filePath())) {
                m_layoutRememberFile = itemData.filePath();
                rememberMediaLayout();
            }
        } else {
            PlaylistSettings::setLastPlaylistIndex(m_playlistModel->getPlayingVideo());
            PlaylistSettings::self()->save();
        }
    } catch (...) {
    }
}

PlayListItem *MpvObject::loadMediaFileDescription(const QString &file) {
    const QString fileToLoad = PathUtils::checkAndCorrectPath(file, {});
    if (fileToLoad.isEmpty())
        return nullptr;

    auto item = new PlayListItem(fileToLoad);
    item->loadDetailsFromDisk();

    // If the .cplayfile specifies a multivideo composition JSON, load it.
    if (item->useMultivideoConfig() && !item->multivideoConfigFile().isEmpty()) {
        loadMultiVideo(item->multivideoConfigFile());
    }

    return item;
}

bool MpvObject::loadJSONPlayList(const QString &fileToLoad, bool updateLastPlayedFile) {
    const QFileInfo jsonFileInfo(fileToLoad);
    QFile file(fileToLoad);
    if (!file.open(QIODevice::ReadOnly))
        return false;
    const auto doc = QJsonDocument::fromJson(TextEncoding::toUtf8(file.readAll()));
    const auto playlist = doc.object().value(QStringLiteral("playlist"));
    if (file.error() != QFileDevice::NoError || !playlist.isArray())
        return false;

    QStringList fileSearchPaths;
    fileSearchPaths.append(jsonFileInfo.absoluteDir().absolutePath());
    fileSearchPaths.append(LocationSettings::cPlayFileLocation());
    fileSearchPaths.append(LocationSettings::cPlayMediaLocation());
    fileSearchPaths.append(LocationSettings::univiewVideoLocation());

    // Validate every entry before changing the current cue, edits or undo stack.
    // Skipping an unavailable file would silently renumber subsequent cues.
    const auto array = playlist.toArray();
    QStringList paths;
    for (const auto &entry : array) {
        if (!DocumentValidation::validPlaylistEntry(entry))
            return false;
        const auto path = entry.toObject().value(QStringLiteral("file")).toString();
        const auto resolved = checkAndCorrectPath(path, fileSearchPaths);
        if (resolved.isEmpty() || !QFileInfo(resolved).isFile()) {
            qWarning() << QStringLiteral("Could not find playlist entry") << path;
            return false;
        }
        paths.append(resolved);
    }

    Playlist entries;
    for (int i = 0; i < array.size(); ++i) {
        const auto o = array.at(i).toObject();
        auto *filePtr = new PlayListItem(paths.at(i), i, m_playlistModel);
        // Read descriptions without starting any multi-video compositions.
        filePtr->loadDetailsFromDisk();
        if (o.contains(QStringLiteral("on_file_end"))) {
            QString eofMode = o.value(QStringLiteral("on_file_end")).toString();
            if (eofMode == QStringLiteral("pause")) {
                filePtr->setEofMode(0);
            } else if (eofMode == QStringLiteral("continue")) {
                filePtr->setEofMode(1);
            } else if (eofMode == QStringLiteral("loop")) {
                filePtr->setEofMode(2);
            }
        }

        if (o.contains(QStringLiteral("list_title"))) {
            QString title = o.value(QStringLiteral("list_title")).toString();
            filePtr->setListTitle(title);
            filePtr->setUseListTitle(!title.isEmpty());
        }

        if (o.contains(QStringLiteral("list_file_start"))) {
            filePtr->setListFileStartTime(o.value(QStringLiteral("list_file_start")).toDouble());
            filePtr->setUseListFileStartTime(true);
        }

        if (o.contains(QStringLiteral("list_file_end"))) {
            filePtr->setListFileEndTime(o.value(QStringLiteral("list_file_end")).toDouble());
            filePtr->setUseListFileEndTime(true);
        }

        if (o.contains(QStringLiteral("list_stereo_mode"))) {
            filePtr->setListStereoMode(o.value(QStringLiteral("list_stereo_mode")).toInt());
            filePtr->setUseListStereoMode(true);
        }

        if (o.contains(QStringLiteral("list_grid_mode"))) {
            filePtr->setListGridMode(o.value(QStringLiteral("list_grid_mode")).toInt());
            filePtr->setUseListGridMode(true);
        }

        if (o.contains(QStringLiteral("list_audio_file"))) {
            const auto audio = o.value(QStringLiteral("list_audio_file")).toString();
            const auto found = checkAndCorrectPath(audio, fileSearchPaths);
            filePtr->setListAudioFile(found.isEmpty() ? audio : found);
            filePtr->setUseListAudioFile(true);
        }

        entries.append(filePtr);
    }

    resetFileSelection();
    m_playlistModel->setPlayListName(jsonFileInfo.baseName());
    m_playlistModel->setPlayListPath(fileToLoad);

    m_playlistModel->setPlayList(entries);
    Q_EMIT playlistModelChanged();

    if (updateLastPlayedFile) {
        LocationSettings::setLastPlayedFile(fileToLoad);
        updateRecentLoadedPlaylists(fileToLoad);
    }
    return true;
}

void MpvObject::loadUniviewPlaylist(const QString &file, bool updateLastPlayedFile) {
    const QString fileToLoad = PathUtils::checkAndCorrectPath(file, {});
    if (fileToLoad.isEmpty())
        return;
    const QFileInfo fileInfo(fileToLoad);

    QFile f(fileToLoad);
    if (!f.open(QIODevice::ReadOnly)) {
        return;
    }
    QString fileContent = TextEncoding::decode(f.readAll());
    f.close();

    QStringList playListEntries = fileContent.split(QRegularExpression(QStringLiteral("[\r\n]")), Qt::SkipEmptyParts);

    if (playListEntries.size() < 2) {
        qDebug() << QStringLiteral("Uniview playlist too short: ") << fileToLoad;
        return;
    }

    int videoItems = playListEntries.at(1).mid(14).toInt(); //"NumberOfItems=C-Play"

    m_playlistModel->clear();
    Playlist m_playList;

    for (int i = 0; i < videoItems; ++i) {
        int itemStart = (i * 7) + 2;

        if (itemStart + 6 >= playListEntries.size()) {
            qDebug() << QStringLiteral("Uniview playlist entry out of bounds at item ") << i;
            break;
        }

        QString title = playListEntries.at(itemStart + 1).mid(5);                //"Name="
        QString path = playListEntries.at(itemStart + 2).mid(5);                 //"Path="
        double startTime = playListEntries.at(itemStart + 3).mid(10).toDouble(); //"Starttime="
        double endTime = playListEntries.at(itemStart + 4).mid(8).toDouble();    //"Endtime="
        int eofMode = playListEntries.at(itemStart + 5).mid(9).toInt();          //"Loopmode="
        int transitionMode = playListEntries.at(itemStart + 6).mid(15).toInt();  //"Transitionmode"_

        QFileInfo videoFileInfo(path);
        QString videoFileExt = videoFileInfo.suffix();
        PlayListItem *video;

        if (videoFileExt == QStringLiteral("fdv")) {
            video = loadMediaFileDescription(QDir::cleanPath(fileInfo.absoluteDir().absolutePath() + QDir::separator() + path));
        } else {
            video = new PlayListItem(path);
            video->setDuration(endTime - startTime);
        }

        if (!video) {
            qDebug() << QStringLiteral("Parsing file failed: ") << path;
            continue;
        }

        video->setMediaTitle(title);

        if (title.contains(QStringLiteral("3D"))) // Assume 3D side-by-side stereo
            video->setStereoVideo(1);
        else if (title.contains(QStringLiteral("2D")))
            video->setStereoVideo(0);

        if (eofMode == 0) // Next in Uniview
            video->setEofMode(1);
        else if (eofMode == 2) // Loop in Uniview
            video->setEofMode(2);
        else // Set pause otherwise
            video->setEofMode(0);

        video->setTransitionMode(transitionMode);

        m_playList.append(QPointer<PlayListItem>(video));
    }

    m_playlistModel->setPlayListName(fileInfo.baseName());
    m_playlistModel->setPlayListPath(fileToLoad);

    // save playlist to disk
    m_playlistModel->setPlayList(m_playList);
    Q_EMIT playlistModelChanged();

    if (updateLastPlayedFile) {
        LocationSettings::setLastPlayedFile(fileToLoad);
        updateRecentLoadedPlaylists(fileToLoad);
    }
}

bool MpvObject::loggingEnabled() const {
    return m_loggingEnabled;
}

void MpvObject::setLoggingEnabled(bool enabled) {
    SyncHelper::instance().variables.generalLoggingEnabled = enabled;
    if (m_loggingEnabled == enabled)
        return;
    m_loggingEnabled = enabled;
    applyGeneralLogging();
    Q_EMIT loggingEnabledChanged();
}

// Applies the general logging state: which MPV log messages are forwarded to the application
// logger and at what level the application logger reports. While enabled, all logged messages
// (debug level) are also appended to data/log/cplay_general.log; disabling stops writing there.
// Both main players log at the same level, so the one on air after a Take keeps logging.
void MpvObject::requestLogMessages(const std::string &level) {
    m_mpvLogLevel = level;
    if (mpv)
        mpv_request_log_messages(mpv, level.c_str());
    if (m_deck->handle)
        mpv_request_log_messages(m_deck->handle, level.c_str());
}

void MpvObject::applyGeneralLogging() {
    if (!mpv)
        return;
    if (m_loggingEnabled) {
        requestLogMessages("debug");
        sgct::Log::instance().setNotifyLevel(sgct::Log::Level::Debug);
        if (m_generalLogFileId < 0)
            m_generalLogFileId = LogFileWriter::open(QStringLiteral("./data/log/cplay_general.log").toStdString());
    } else {
        requestLogMessages("error");
        sgct::Log::instance().setNotifyLevel(sgct::Log::Level::Error);
        if (m_generalLogFileId >= 0) {
            LogFileWriter::close(m_generalLogFileId);
            m_generalLogFileId = -1;
        }
    }
}

bool MpvObject::performanceMetricsEnabled() const {
    return m_performanceMetricsEnabled;
}

void MpvObject::setPerformanceMetricsEnabled(bool enabled) {
    if (m_performanceMetricsEnabled == enabled)
        return;
    m_performanceMetricsEnabled = enabled;
    if (enabled) {
        // Baseline the cumulative drop counters so the UI shows deltas since enabling.
        int64_t drops = 0;
        mpv_get_property(mpv, "frame-drop-count", MPV_FORMAT_INT64, &drops);
        m_frameDropBaseline = drops;
        mpv_get_property(mpv, "decoder-frame-drop-count", MPV_FORMAT_INT64, &drops);
        m_decoderFrameDropBaseline = drops;

        if (!m_perfTimer) {
            m_perfTimer = new QTimer(this);
            connect(m_perfTimer, &QTimer::timeout, this, &MpvObject::updatePerformanceStats);
        }
        m_perfTimer->start(1000);
    } else {
        if (m_perfTimer)
            m_perfTimer->stop();
        m_performanceStats.clear();
    }
    Q_EMIT performanceMetricsEnabledChanged();
}

QVariantMap MpvObject::performanceStats() const {
    return m_performanceStats;
}

// Polls MPV performance data once per second while metrics are enabled.
// perf-info returns values measured since the previous query (MPV resets its internal state on each query).
void MpvObject::updatePerformanceStats() {
    if (!mpv || !m_performanceMetricsEnabled)
        return;

    QVariantMap stats;

    mpv_node node = {};
    if (mpv_get_property(mpv, "perf-info", MPV_FORMAT_NODE, &node) >= 0 &&
        node.format == MPV_FORMAT_NODE_ARRAY && node.u.list) {
        for (int i = 0; i < node.u.list->num; ++i) {
            const mpv_node *entry = &node.u.list->values[i];
            if (!entry || entry->format != MPV_FORMAT_NODE_MAP || !entry->u.list)
                continue;
            QString name, text;
            for (int j = 0; j < entry->u.list->num; ++j) {
                const char *key = entry->u.list->keys[j];
                if (!key)
                    continue;
                const mpv_node &value = entry->u.list->values[j];
                if (strcmp(key, "name") == 0 && value.format == MPV_FORMAT_STRING) {
                    name = QString::fromUtf8(value.u.string);
                } else if (strcmp(key, "text") == 0 && value.format == MPV_FORMAT_STRING) {
                    text = QString::fromUtf8(value.u.string);
                }
            }
            if (!name.isEmpty())
                stats.insert(name, text.isEmpty() ? QStringLiteral("-") : text);
        }
    }
    mpv_free_node_contents(&node);

    // Cumulative drop counters. MPV resets them on seek/file load/video reconfig, so the baseline is
    // re-captured whenever a counter goes backwards and the UI shows deltas since enabling.
    auto readDropCounter = [this](const char *prop, int64_t &baseline) -> qint64 {
        int64_t current = 0;
        if (mpv_get_property(mpv, prop, MPV_FORMAT_INT64, &current) < 0)
            return 0; // property unavailable (e.g. no video loaded yet)
        if (current < baseline)
            baseline = current;
        return static_cast<qint64>(current - baseline);
    };
    stats.insert(QStringLiteral("vo-frame-drop-count"), QString::number(readDropCounter("frame-drop-count", m_frameDropBaseline)));
    stats.insert(QStringLiteral("decoder-frame-drop-count"), QString::number(readDropCounter("decoder-frame-drop-count", m_decoderFrameDropBaseline)));

    if (m_performanceStats != stats) {
        m_performanceStats = std::move(stats);
        Q_EMIT performanceStatsChanged();
    }

    // Log a compact summary at debug level for headless diagnostics (visible when general logging is enabled).
    if (m_loggingEnabled) {
        QStringList parts;
        for (auto it = m_performanceStats.constBegin(); it != m_performanceStats.constEnd(); ++it)
            parts << QStringLiteral("%1=%2").arg(it.key()).arg(it.value().toString());
        sgct::Log::Debug(std::format("MPV perf: {}", parts.join(QStringLiteral(", ")).toStdString()));
    }
}

void MpvObject::mpvEvents(void *ctx) {
    if (!ctx)
        return;
    QMetaObject::invokeMethod(static_cast<MpvObject *>(ctx), "eventHandler", Qt::QueuedConnection);
}

void MpvObject::applyGuessedGridMode() {
    // The decoded size, not dwidth/dheight which follow the display aspect.
    int64_t w = 0, h = 0;
    if (mpv_get_property(mpv, "width", MPV_FORMAT_INT64, &w) < 0
        || mpv_get_property(mpv, "height", MPV_FORMAT_INT64, &h) < 0
        || w <= 0 || h <= 0) {
        return;
    }
    m_guessGridModeOnVideoReconfig = false;

    const auto tag = StereoTag::read(mpv);
    const int guessedGridMode = BaseLayer::guessGridModeFromSize((int)w, (int)h, gridToMapOn(),
                                                                 tag ? tag->stereoMode : -1);
    setGridToMapOn(guessedGridMode);

    // Remember the guess on the playlist item, so it is not guessed again on the next play.
    if (m_gridGuessPlaylistItem) {
        m_gridGuessPlaylistItem->setGuessGridModeOnLoad(false);
        if (guessedGridMode != m_gridGuessPlaylistItem->gridToMapOn()) {
            m_gridGuessPlaylistItem->setGridToMapOn(guessedGridMode);
            const int row = m_playlistModel->getPlayList().indexOf(m_gridGuessPlaylistItem);
            if (row >= 0)
                m_playlistModel->refreshItem(row);
        }
        m_gridGuessPlaylistItem.clear();
    }
    if (m_playSectionsModel->currentEditItem())
        m_playSectionsModel->currentEditItem()->setGridToMapOn(guessedGridMode);
}

void MpvObject::eventHandler() {
    while (mpv) {
        mpv_event *event = mpv_wait_event(mpv, 0);
        if (event->event_id == MPV_EVENT_NONE) {
            break;
        }
        switch (event->event_id) {
        case MPV_EVENT_LOG_MESSAGE: {
            logMpvMessage(event);
            break;
        }
        case MPV_EVENT_START_FILE: {
            m_fboReady = false;
            if (m_stereoTagWait == StereoTagWait::Loading)
                m_stereoTagWait = StereoTagWait::Started;
            Q_EMIT fileStarted();
            break;
        }
        case MPV_EVENT_FILE_LOADED: {
            // Its values are reported after this event, but are used right away.
            readPlayerValues();
            const double length = duration();
            m_eofHandled = false;
            SyncHelper::instance().update([&](auto& v) {
                v.masterDuration = length;
                if (v.subtitleText) {
                    static_cast<TextLayer*>(v.subtitleText)->setText("");
                }
            });
            setLoadedAsCurrentEditItem();
            const auto pausedBefore = std::exchange(m_pausedBeforeResume, std::nullopt);
            if (m_startTime >= 0.0 && !pausedBefore) {
                setPosition(m_startTime);
            }
            Q_EMIT fileLoaded(); // pauses
            if (pausedBefore)
                setPause(*pausedBefore);
            break;
        }
        case MPV_EVENT_END_FILE: {
            auto prop = (mpv_event_end_file *)event->data;
            if (prop->reason == MPV_END_FILE_REASON_EOF) {
                handleEndOfFile();
            } else if (prop->reason == MPV_END_FILE_REASON_ERROR) {
                Q_EMIT endFile(QStringLiteral("error"));
            }
            break;
        }
        case MPV_EVENT_PLAYBACK_RESTART: {
            // A video of the same format as the one before can come without a reconfig event.
            updateStereoTag();
            break;
        }
        case MPV_EVENT_VIDEO_RECONFIG: {
            const auto tag = updateStereoTag();
            // Retrieve the new video size. The display size of a packed frame says nothing.
            const bool packed = tag && tag->packed;
            int64_t w, h;
            if (mpv_get_property(mpv, packed ? "width" : "dwidth", MPV_FORMAT_INT64, &w) >= 0 &&
                mpv_get_property(mpv, packed ? "height" : "dheight", MPV_FORMAT_INT64, &h) >= 0 &&
                w > 0 && h > 0) {
                {
                    std::lock_guard<std::recursive_mutex> lock(m_renderMutex);
                    m_pendingVideoWidth = (int)w;
                    m_pendingVideoHeight = (int)h;
                    m_fboReady = false;
                }
                Q_EMIT planeChanged();
            }
            if (m_guessGridModeOnVideoReconfig) {
                applyGuessedGridMode();
            }
            break;
        }
        case MPV_EVENT_PROPERTY_CHANGE: {
            mpv_event_property *prop = (mpv_event_property *)event->data;

            // The position is reported with every video frame, and is taken from the event. The
            // others only change now and then: an event can be older than what was set last, so
            // ask for the value of now.
            if (const QString name = QString::fromLatin1(prop->name); name == QStringLiteral("time-pos")) {
                QVariant value;
                if (prop->format == MPV_FORMAT_DOUBLE) {
                    const double reported = *static_cast<double *>(prop->data);
                    value = reported;
                    // A queued position can predate the seek. If mpv already reports
                    // the target, querying it again can block this very thread while
                    // mpv waits for the first picture to be drawn.
                    if (std::exchange(m_checkNextPosition, false) && reported != m_lastSetPosition) {
                        if (const QVariant current = getProperty(name); !mpv::qt::is_error(current))
                            value = current;
                    }
                }
                setPlayerValue(name, value);
            } else if (name == QStringLiteral("pause") && prop->format == MPV_FORMAT_FLAG) {
                // setPause already refreshed the cache. Only a conflicting event
                // can be an older command or a change initiated by mpv itself.
                if (pause() != (*static_cast<int *>(prop->data) != 0))
                    readPlayerValue(name);
            } else if (keptPlayerValues().contains(name)) {
                readPlayerValue(name);
            }

            if (strcmp(prop->name, "audio-device-list") == 0) {
                if (prop->format == MPV_FORMAT_NODE) {
                    updateAudioDeviceList();
                }
            } else if (strcmp(prop->name, "time-pos") == 0) {
                if (prop->format == MPV_FORMAT_DOUBLE) {
                    const double latestPosition = position();
                    const bool paused = pause();
                    SyncHelper::instance().update([&](auto& v) {
                        v.timePosition = latestPosition;
                        v.paused = paused;
                        v.timeThreshold = double(PlaybackSettings::thresholdToSyncTimePosition()) / 1000.0;
                        if (v.paused)
                            v.timeDirty = true;
                    });
                    MainVideoClock::instance().positionStored();
                    sectionPositionCheck(latestPosition);
                    Q_EMIT positionChanged();
                }
            } else if (strcmp(prop->name, "media-title") == 0) {
                if (prop->format == MPV_FORMAT_STRING) {
                    Q_EMIT mediaTitleChanged();
                }
            } else if (strcmp(prop->name, "time-remaining") == 0) {
                if (prop->format == MPV_FORMAT_DOUBLE) {
                    Q_EMIT remainingChanged();
                }
            } else if (strcmp(prop->name, "duration") == 0) {
                if (prop->format == MPV_FORMAT_DOUBLE) {
                    SyncHelper::instance().update([length = duration()](auto& v) { v.masterDuration = length; });
                    Q_EMIT durationChanged();
                }
            } else if (strcmp(prop->name, "volume") == 0) {
                if (m_deck->stage != SecondDeck::Fading && prop->format == MPV_FORMAT_INT64 && prop->data) {
                    int64_t volumeLevel64 = *reinterpret_cast<int64_t*>(prop->data);
                    int volumeLevel = static_cast<int>(std::max<int64_t>(0, std::min<int64_t>(volumeLevel64, 100)));
                    Q_EMIT volumeChanged();
                    Q_EMIT volumeUpdate(volumeLevel);
                }
            } else if (strcmp(prop->name, "pause") == 0) {
                if (prop->format == MPV_FORMAT_FLAG) {
                    // keep-open pauses at EOF. Resuming must let the first frame
                    // render without waiting on a synchronous mpv query.
                    if (pause() && mpv::qt::get_property(mpv, QStringLiteral("eof-reached")).toBool()) {
                        handleEndOfFile();
                    }
                    const bool paused = pause();
                    SyncHelper::instance().update([&](auto& v) {
                        v.paused = paused;
                        if (v.paused)
                            v.timeDirty = true;
                    });
                    Q_EMIT pauseChanged();
                }
            } else if (strcmp(prop->name, "chapter") == 0) {
                if (prop->format == MPV_FORMAT_INT64) {
                    Q_EMIT chapterChanged();
                }
            } else if (strcmp(prop->name, "aid") == 0) {
                const bool active = audioId() > 0;
                SyncHelper::instance().update([active](auto& v) { v.masterHasAudio = active; });
                // Also when the track is turned off (format NONE): the nodes then use their default track.
                syncAudioTrackFile();
                if (prop->format == MPV_FORMAT_INT64) {
                    Q_EMIT audioIdChanged();
                }
            } else if (strcmp(prop->name, "sid") == 0) {
                if (prop->format == MPV_FORMAT_INT64) {
                    Q_EMIT subtitleIdChanged();
                }
            } else if (strcmp(prop->name, "contrast") == 0) {
                if (prop->format == MPV_FORMAT_INT64) {
                    Q_EMIT contrastChanged();
                }
            } else if (strcmp(prop->name, "brightness") == 0) {
                if (prop->format == MPV_FORMAT_INT64) {
                    Q_EMIT brightnessChanged();
                }
            } else if (strcmp(prop->name, "gamma") == 0) {
                if (prop->format == MPV_FORMAT_INT64) {
                    Q_EMIT gammaChanged();
                }
            } else if (strcmp(prop->name, "saturation") == 0) {
                if (prop->format == MPV_FORMAT_INT64) {
                    Q_EMIT saturationChanged();
                }
            } else if (strcmp(prop->name, "track-list") == 0) {
                if (prop->format == MPV_FORMAT_NODE) {
                    loadTracks();
                    // The selected track's source is known once the external files are added.
                    syncAudioTrackFile();
                }
            } else if (strcmp(prop->name, "video-params") == 0) {
                if (prop->format == MPV_FORMAT_NODE) {
                    const QVariant videoParams = mpv::qt::get_property(mpv, QStringLiteral("video-params"));
                    auto vm = videoParams.toMap();
                    int newW = vm[QStringLiteral("w")].toInt();
                    int newH = vm[QStringLiteral("h")].toInt();
                    {
                        std::lock_guard<std::recursive_mutex> lock(m_renderMutex);
                        m_pendingVideoWidth = newW;
                        m_pendingVideoHeight = newH;
                        if (newW != m_videoWidth || newH != m_videoHeight) {
                            m_fboReady = false;
                        }
                    }
                    Q_EMIT planeChanged();
                }
            } else if (strcmp(prop->name, "sub-text") == 0) {
                SyncHelper::instance().update([&](auto& v) {
                    if (prop->format == MPV_FORMAT_STRING && v.subtitleText) {
                        char* subtitleText = *reinterpret_cast<char**>(prop->data);
                        if (subtitleText) {
                            std::string newSub = std::string(subtitleText);
                            static_cast<TextLayer*>(v.subtitleText)->setText(newSub);
                        }
                        else {
                            static_cast<TextLayer*>(v.subtitleText)->setText("");
                        }
                    }
                });
            }

            break;
        }
        default:;
            // Ignore uninteresting or unknown events.
        }
    }
}

void MpvObject::performSurfaceTransition() {
    Q_EMIT surfaceTransitionPerformed();
}

void MpvObject::setSubtitleFont(const QString& subFont) {
    SyncHelper::instance().update([&](auto& v) {
        if (v.subtitleText) {
            TextLayer* subLayer = static_cast<TextLayer*>(v.subtitleText);
            subLayer->setFont(subFont.toStdString());
        }
    });
}

void MpvObject::setSubtitleFontSize(int subSize) {
    SyncHelper::instance().update([&](auto& v) {
        if (v.subtitleText) {
            TextLayer* subLayer = static_cast<TextLayer*>(v.subtitleText);
            subLayer->setFontSize(subSize);
        }
    });
}

void MpvObject::setSubtitleTextureSize(int width, int height) {
    SyncHelper::instance().update([&](auto& v) {
        if (v.subtitleText) {
            TextLayer* subLayer = static_cast<TextLayer*>(v.subtitleText);
            subLayer->setTextureSize(width, height);
        }
    });
}

void MpvObject::setSubtitleAlignment(int alignment) {
    SyncHelper::instance().update([&](auto& v) {
        if (v.subtitleText) {
            TextLayer* subLayer = static_cast<TextLayer*>(v.subtitleText);
            subLayer->setAlignment(alignment);
        }
    });
}

QString MpvObject::setSubtitleColor(const QColor& subColor) {
    SyncHelper::instance().update([&](auto& v) {
        if (v.subtitleText) {
            TextLayer* subLayer = static_cast<TextLayer*>(v.subtitleText);
            subLayer->setColor(subColor.name().toStdString(), subColor.redF(), subColor.greenF(), subColor.blueF());
        }
    });
    return subColor.name();
}

void MpvObject::setSubtitleRelativePlaneElevation(double value) {
    SyncHelper::instance().update([&](auto& v) {
        if (v.subtitleText) {
            v.subtitleText->setPlaneElevation(value + v.planeElevation);
        }
    });
}

void MpvObject::setSubtitleRelativePlaneDistance(double value) {
    SyncHelper::instance().update([&](auto& v) {
        if (v.subtitleText) {
            v.subtitleText->setPlaneDistance(value + v.planeDistance);
        }
    });
}

bool MpvObject::renderApiOpenglNextSupported() const {
#ifdef MPV_RENDER_API_TYPE_OPENGL_NEXT
    return true;
#else
    return false;
#endif
}

void MpvObject::setRenderApiFromCommandLine(const QString &apiType) {
    // Parse the API type from command line: "opengl" or "opengl-next"
    if (apiType == QStringLiteral("opengl-next")) {
        m_apiOverrideFromCommandLine = true;
        m_commandLineApiType = 1;
        qInfo() << QStringLiteral("MpvObject: Render API overridden to OpenGL-Next via --mpvapi");
    } else if (apiType == QStringLiteral("opengl")) {
        m_apiOverrideFromCommandLine = true;
        m_commandLineApiType = 0;
        qInfo() << QStringLiteral("MpvObject: Render API overridden to OpenGL via --mpvapi");
    } else {
        qWarning() << QStringLiteral("MpvObject::setRenderApiFromCommandLine: Invalid API type:") << apiType;
        qWarning() << QStringLiteral("Valid values: 'opengl', 'opengl-next'");
    }
}

bool MpvObject::commandLineApiOverride() const {
    return m_apiOverrideFromCommandLine;
}

int MpvObject::commandLineApiType() const {
    return m_commandLineApiType;
}

void MpvObject::updatePlaybackThresholdSettings() {
    SyncHelper::instance().updateMpv([&](auto& v) {
        v.timeThreshold = double(PlaybackSettings::thresholdToSyncTimePosition()) / 1000.0;
        v.timeThresholdDirty = true;
        v.timeThresholdSetSkips = PlaybackSettings::thresholdToSyncTimeSkipSets() - 1;
        v.timeThresholdEnabled = PlaybackSettings::useThresholdToSyncTimePosition();
        v.timeThresholdOnLoopOnly = PlaybackSettings::applyThresholdSyncOnLoopOnly();
        v.timeThresholdOnLoopCheckTime = PlaybackSettings::timeToCheckThresholdSyncAfterLoop() / 1000.0;
    });
}

void MpvObject::updateFrameSyncSettings() {
    SyncHelper::instance().updateMpv([&](auto& v) {
        v.frameSyncEnabled = PlaybackSettings::useFrameSyncCorrection();
        v.frameSyncDirty = true;
        v.frameSyncSeekThreshold = PlaybackSettings::frameSyncSeekThreshold();
        v.frameSyncSpeedAdjustThreshold = PlaybackSettings::frameSyncSpeedAdjustThreshold();
        v.frameSyncMaxSpeedAdjust = PlaybackSettings::frameSyncMaxSpeedAdjust();
        v.frameSyncInitialOffset = PlaybackSettings::frameSyncInitialOffset();
    });

    m_frameSyncController.configure(
        SyncHelper::instance().variables.frameSyncSeekThreshold,
        SyncHelper::instance().variables.frameSyncSpeedAdjustThreshold,
        SyncHelper::instance().variables.frameSyncMaxSpeedAdjust,
        SyncHelper::instance().variables.frameSyncInitialOffset);
}

void MpvObject::applyFrameSyncCorrection(double masterPos, double slavePos, double baseSpeed) {
    FrameSyncController::Decision dec = m_frameSyncController.decide(masterPos, slavePos, baseSpeed);
    switch (dec.action) {
    case FrameSyncController::Action::None:
        if (baseSpeed != speed()) {
            setSpeed(baseSpeed);
        }
        break;
    case FrameSyncController::Action::SpeedAdjust:
        setSpeed(dec.speed);
        break;
    case FrameSyncController::Action::HardSeek:
        setPosition(dec.seekTarget);
        break;
    }
}

unsigned int MpvObject::fboTextureId() const {
    std::lock_guard<std::recursive_mutex> lock(m_renderMutex);
    if (mpv_fbo)
        return static_cast<unsigned int>(mpv_fbo->texture());
    else if (!mpv_views.empty() && mpv_views[0] && mpv_views[0]->fboObject())
        return static_cast<unsigned int>(mpv_views[0]->fboObject()->texture());
    return 0;
}

int MpvObject::fboWidth() const {
    std::lock_guard<std::recursive_mutex> lock(m_renderMutex);
    if (mpv_fbo)
        return mpv_fbo->width();
    else if (!mpv_views.empty() && mpv_views[0] && mpv_views[0]->fboObject())
        return static_cast<unsigned int>(mpv_views[0]->fboObject()->width());
    return 0;
}

int MpvObject::fboHeight() const {
    std::lock_guard<std::recursive_mutex> lock(m_renderMutex);
    if (mpv_fbo)
        return mpv_fbo->height();
    else if (!mpv_views.empty() && mpv_views[0] && mpv_views[0]->fboObject())
        return static_cast<unsigned int>(mpv_views[0]->fboObject()->height());
    return 0;
}

void MpvObject::loadTracks(bool fileJustLoaded) {
    m_audioTracks.clear();
    m_subtitleTracks.clear();

    auto none = Track();
    none.setId(0);
    none.setTitle("None");
    m_subtitleTracks.push_back(none);

    const QList<QVariant> tracks = getProperty(QStringLiteral("track-list")).toList();
    int audioIndex = 0;
    int subIndex = 1;
    std::optional<double> videoFps;
    for (const auto &track : tracks) {
        const auto t = track.toMap();
        if (fileJustLoaded && t[QStringLiteral("type")] == QStringLiteral("video")
            && !t[QStringLiteral("albumart")].toBool() && (!videoFps || t[QStringLiteral("selected")].toBool()))
            videoFps = t[QStringLiteral("demux-fps")].toDouble();
        if (track.toMap()[QStringLiteral("type")] == QStringLiteral("audio")) {
            auto newTrack = Track();
            newTrack.setCodec(t[QStringLiteral("codec")].toString().toStdString());
            newTrack.setType(t[QStringLiteral("type")].toString().toStdString());
            newTrack.setDefaut(t[QStringLiteral("default")].toBool());
            newTrack.setDependent(t[QStringLiteral("dependent")].toBool());
            newTrack.setForced(t[QStringLiteral("forced")].toBool());
            newTrack.setId(t[QStringLiteral("id")].toLongLong());
            newTrack.setSrcId(t[QStringLiteral("src-id")].toLongLong());
            newTrack.setFfIndex(t[QStringLiteral("ff-index")].toLongLong());
            newTrack.setLang(t[QStringLiteral("lang")].toString().toStdString());
            newTrack.setTitle(t[QStringLiteral("title")].toString().toStdString());
            newTrack.setIndex(audioIndex);

            m_audioTracks.push_back(newTrack);
            audioIndex++;
        }
        if (track.toMap()[QStringLiteral("type")] == QStringLiteral("sub")) {
            auto newTrack = Track();
            newTrack.setCodec(t[QStringLiteral("codec")].toString().toStdString());
            newTrack.setType(t[QStringLiteral("type")].toString().toStdString());
            newTrack.setDefaut(t[QStringLiteral("default")].toBool());
            newTrack.setDependent(t[QStringLiteral("dependent")].toBool());
            newTrack.setForced(t[QStringLiteral("forced")].toBool());
            newTrack.setId(t[QStringLiteral("id")].toLongLong());
            newTrack.setSrcId(t[QStringLiteral("src-id")].toLongLong());
            newTrack.setFfIndex(t[QStringLiteral("ff-index")].toLongLong());
            newTrack.setLang(t[QStringLiteral("lang")].toString().toStdString());
            newTrack.setTitle(t[QStringLiteral("title")].toString().toStdString());
            newTrack.setIndex(subIndex);

            m_subtitleTracks.push_back(newTrack);
            subIndex++;
        }
    }
    if (videoFps)
        NodeLoaderVerifier::instance().setMasterVideoTiming({ duration(), *videoFps });
    m_audioTracksModel->setTracks(&m_audioTracks);
    m_subtitleTracksModel->setTracks(&m_subtitleTracks);
    setSubtitleFont(SubtitleSettings::subtitleFontFamily());
    setSubtitleFontSize(SubtitleSettings::subtitleFontSize());
    setSubtitleTextureSize(SubtitleSettings::subtitleTextureWidth(), SubtitleSettings::subtitleTextureHeight());
    setSubtitleAlignment(SubtitleSettings::subtitleAlignment());
    setSubtitleColor(QColor(SubtitleSettings::subtitleColor()));

    Q_EMIT audioTracksModelChanged();
    Q_EMIT subtitleTracksModelChanged();
}

void MpvObject::onFrameSwapped() {
    std::lock_guard<std::recursive_mutex> lock(m_renderMutex);
    if (!mpv || !mpv_gl)
        return;
    mpv_render_context_report_swap(mpv_gl);
    if (m_deck->gl && m_deck->progress < 1.f)
        mpv_render_context_report_swap(m_deck->gl);

    // Also report for all attached MpvView instances. mpv_views is mutated on
    // the GUI thread (addView/removeView), so iterate under the same lock.
    for (MpvView* view : mpv_views) {
        if (view && view->obj && view->obj->mpv_gl) {
            mpv_render_context_report_swap(view->obj->mpv_gl);
        }
    }
}

void MpvObject::releaseGraphics(QQuickWindow *window) {
    std::lock_guard<std::recursive_mutex> lock(m_renderMutex);
    m_planeGrid.reset();
    m_planeGridDirty = true;
    if (!mpv_gl || (m_contextView && m_contextView->window() != window))
        return;
    // Closed first: without its video, a file without sound would count as played to its end.
    m_resumeAt = playerValue(QStringLiteral("duration")).toDouble() > 0.
        ? std::max(0., playerValue(QStringLiteral("time-pos")).toDouble()) : -1.;
    mpv::qt::command_async(mpv, QStringList{QStringLiteral("stop")});
    const auto release = [](mpv_render_context *&context, MpvGlSync::FenceTracker &fences) {
        if (!context)
            return;
        mpv_render_context_set_update_callback(context, nullptr, nullptr);
        MpvGlSync::FreeScope fenceScope(fences);
        mpv_render_context_free(context);
        context = nullptr;
    };
    release(mpv_gl, m_mpvFences);
    release(m_deck->gl, m_deck->fences);
    m_playerSlots.clear();
    delete std::exchange(mpv_fbo, nullptr);
    delete std::exchange(m_deck->fbo, nullptr);
    m_deck->rendered = false;
    m_fboReady = false;
    m_contextView = nullptr;
}

void MpvObject::resumeAfterGraphicsLoss() {
    std::unique_lock<std::recursive_mutex> lock(m_renderMutex);
    const double at = std::exchange(m_resumeAt, std::nullopt).value_or(-1.);
    lock.unlock();
    resetDeck(true); // its picture is gone as well
    if (at < 0. || m_loadCommand.size() < 2)
        return;
    // loadfile <file> <flag> <index, in newer versions of mpv> <options>
    QStringList load{m_loadCommand[0], m_loadCommand[1], QStringLiteral("replace")};
#if MPV_CLIENT_API_VERSION >= MPV_MAKE_VERSION(2, 3)
    load << QStringLiteral("0");
#endif
    QString options = m_loadCommand.value(load.size());
    if (!options.isEmpty())
        options += QLatin1Char(',');
    command(load << options + QStringLiteral("start=%1").arg(at, 0, 'f', 6), true);
    m_pausedBeforeResume = pause();
}

void MpvObject::updatePlane() {
    SyncHelper::instance().updateMpv([&](auto& v) {
        v.planeWidth = m_planeWidth;
        v.planeHeight = m_planeHeight;
        v.planeConsiderAspectRatio = m_planeConsiderAspectRatio;
    });

    int texW = fboWidth();
    int texH = fboHeight();
    if (texW <= 0 || texH <= 0)
        return;

    if (m_planeWidth <= 0 || m_planeHeight <= 0)
        return;

    float vidWidth = static_cast<float>(texW);
    float vidHeight = static_cast<float>(texH);

    float calcWidth = static_cast<float>(m_planeWidth);
    float calcHeight = static_cast<float>(m_planeHeight);

    int sm = stereoscopicMode();

    float ratioMultiplier = 1.0f;
    if (sm == 1) { // Side-by-side
        //Check if we would should do FullSBS or HalfSBS based on aspect ratio
        if (vidWidth / vidHeight >= 2.f) {
            ratioMultiplier = 0.5f;
        }
    }
    else if (sm == 2) { // Top-bottom
        //Check if we would should do FullTP or HalfTP based on aspect ratio
        if (vidHeight / vidWidth >= 1.f) {
            ratioMultiplier = 2.0f;
        }
    }
    else if (sm == 3) { // Top-bottom-flip
        ratioMultiplier = 2.0f;
    }

    if (m_planeConsiderAspectRatio == 1) { // Calculate width from video
        float ratio = vidWidth / vidHeight;

        if (sm == 3) { // Top-bottom-flip
            ratio = vidHeight / vidWidth;
        }
        ratio *= ratioMultiplier;

        calcWidth = ratio * calcHeight;
    }
    else if (m_planeConsiderAspectRatio == 2) { // Calculate height from video
        float ratio = vidHeight / vidWidth;

        if (sm == 3) { // Top-bottom-flip
            ratio = vidWidth / vidHeight;
        }
        ratio *= ratioMultiplier;

        calcHeight = ratio * calcWidth;
    }

    if (calcWidth != m_planeGridPendingWidth || calcHeight != m_planeGridPendingHeight) {
        m_planeGridPendingWidth = calcWidth;
        m_planeGridPendingHeight = calcHeight;
        m_planeGridDirty = true;
    }
}

void MpvObject::drawPlane() const {
    // Create/recreate the PlaneGrid on the render thread (where GL context is current)
    if (m_planeGridDirty) {
        m_planeGridWidth = m_planeGridPendingWidth;
        m_planeGridHeight = m_planeGridPendingHeight;
        m_planeGrid = std::make_unique<PlaneGrid>(m_planeGridWidth / 100.f, m_planeGridHeight / 100.f);
        m_planeGridDirty = false;
    }
    if (m_planeGrid) {
        m_planeGrid->draw();
    }
}

bool MpvObject::hasPlane() const {
    return m_planeGrid != nullptr;
}

void MpvObject::updateRecentLoadedMediaFiles(QString path) {
    // Autosaves are listed on their own.
    if (Autosave::isAutosave(path))
        return;
    QStringList recentMediaFiles = LocationSettings::recentLoadedMediaFiles();
    recentMediaFiles.push_front(path);
    recentMediaFiles.removeDuplicates();
    if (recentMediaFiles.size() > 8)
        recentMediaFiles.pop_back();
    LocationSettings::setRecentLoadedMediaFiles(recentMediaFiles);
    pruneRecentMediaLayouts(LocationSettings::recentLoadedMediaLayouts());
    Q_EMIT recentMediaFilesChanged();
    LocationSettings::self()->save();
}

namespace {
// Remembered layouts are stored as "stereo,grid,path", the path last as it may hold commas.
QString layoutEntryPath(const QString &entry) {
    return entry.section(QLatin1Char(','), 2);
}

bool sameMediaPath(const QString &a, const QString &b) {
    const QString pathA = QDir::cleanPath(PathUtils::toLocalPath(a));
    const QString pathB = QDir::cleanPath(PathUtils::toLocalPath(b));
#ifdef Q_OS_WIN
    return pathA.compare(pathB, Qt::CaseInsensitive) == 0;
#else
    return pathA == pathB;
#endif
}
} // namespace

bool MpvObject::isPlainMediaFile(const QString &file) {
    static const QStringList descriptionSuffixes = {QStringLiteral("cplayfile"), QStringLiteral("cplay_file"),
        QStringLiteral("fdv"), QStringLiteral("playlist"), QStringLiteral("cplaylist"),
        QStringLiteral("cplay_playlist"), QStringLiteral("cplay_list"), QStringLiteral("cplaymulti"),
        QStringLiteral("cplaypres")};
    const QString suffix = QFileInfo(PathUtils::toLocalPath(file)).suffix();
    return !descriptionSuffixes.contains(suffix, Qt::CaseInsensitive);
}

void MpvObject::pruneRecentMediaLayouts(QStringList layouts) const {
    const QStringList recentMediaFiles = LocationSettings::recentLoadedMediaFiles();
    layouts.removeIf([&recentMediaFiles](const QString &entry) {
        const QString path = layoutEntryPath(entry);
        return std::none_of(recentMediaFiles.cbegin(), recentMediaFiles.cend(),
            [&path](const QString &recent) { return sameMediaPath(recent, path); });
    });
    LocationSettings::setRecentLoadedMediaLayouts(layouts);
}

void MpvObject::rememberMediaLayout() {
    if (m_layoutRememberFile.isEmpty())
        return;
    QStringList layouts = LocationSettings::recentLoadedMediaLayouts();
    layouts.removeIf([this](const QString &entry) { return sameMediaPath(layoutEntryPath(entry), m_layoutRememberFile); });
    layouts.push_front(QStringLiteral("%1,%2,%3").arg(stereoscopicMode()).arg(gridToMapOn()).arg(m_layoutRememberFile));
    pruneRecentMediaLayouts(layouts);
    LocationSettings::self()->save();
}

QVariantMap MpvObject::recentMediaLayout(const QString &file) const {
    if (file.isEmpty())
        return {};
    const QStringList layouts = LocationSettings::recentLoadedMediaLayouts();
    for (const QString &entry : layouts) {
        if (!sameMediaPath(layoutEntryPath(entry), file))
            continue;
        bool stereoOk = false;
        bool gridOk = false;
        const int stereo = entry.section(QLatin1Char(','), 0, 0).toInt(&stereoOk);
        const int grid = entry.section(QLatin1Char(','), 1, 1).toInt(&gridOk);
        if (!stereoOk || !gridOk)
            return {};
        return {{QStringLiteral("stereo"), stereo}, {QStringLiteral("grid"), grid}};
    }
    return {};
}

bool MpvObject::loadRecentMediaFile(const QString &file) {
    if (!isPlainMediaFile(file)) {
        loadFile(file);
        return true;
    }
    const QVariantMap layout = recentMediaLayout(file);
    if (layout.isEmpty())
        return false;
    loadFile(file);
    // Only when the file was found and loaded, else the modes would land on the file shown before.
    if (!m_layoutRememberFile.isEmpty() && sameMediaPath(m_layoutRememberFile, file)) {
        setStereoscopicMode(layout.value(QStringLiteral("stereo")).toInt());
        setGridToMapOn(layout.value(QStringLiteral("grid")).toInt());
    }
    return true;
}

void MpvObject::updateRecentLoadedPlaylists(QString path) {
    // Autosaves are listed on their own.
    if (Autosave::isAutosave(path))
        return;
    QStringList recentPlaylists = LocationSettings::recentLoadedPlaylists();
    recentPlaylists.push_front(path);
    recentPlaylists.removeDuplicates();
    if (recentPlaylists.size() > 8)
        recentPlaylists.pop_back();
    LocationSettings::setRecentLoadedPlaylists(recentPlaylists);
    Q_EMIT recentPlaylistsChanged();
    LocationSettings::self()->save();
}

void MpvObject::handleEndOfFile() {
    // keep-open, END_FILE and a playlist out point can all report the same ending.
    if (m_eofHandled)
        return;
    m_eofHandled = true;
    Q_EMIT endFile(QStringLiteral("eof"));
}

void MpvObject::sectionPositionCheck(double position) {
    if (pause())
        return;

    if (m_currentSectionsIndex >= 0) {
        if (m_currentSection.eosMode == 0) { // Pause
            if (m_currentSection.endTime <= position) {
                setPause(true);
                m_currentSectionsIndex = -1;
            }
        } else if (m_currentSection.eosMode == 1) { // Fade out (then pause)
            if ((m_currentSection.endTime - (((double)PlaybackSettings::fadeDuration()) / 1000.0)) <= position) {
                Q_EMIT fadeImageDown();
                m_currentSection.eosMode = 0;
            }
        } else if (m_currentSection.eosMode == 3) { // Next
            if (m_currentSection.endTime <= position) {
                if (m_currentSectionsIndex + 1 < m_playSectionsModel->currentEditItem()->numberOfSections()) {
                    loadSection(m_currentSectionsIndex + 1);
                } else {
                    loadSection(0);
                }
            }
        }
    } else if (m_endTime >= 0.0 && m_endTime <= position) {
        int eofMode = this->eofMode();
        if (eofMode == 0) { // Pause
            setPause(true);
        } else if (eofMode == 1) { // Continue to next
            setPause(true);
            handleEndOfFile();
        } else if (eofMode == 2) { // Loop
            if (m_startTime >= 0.0) {
                setPosition(m_startTime);
            } else {
                setPosition(0);
            }
        }
    }
}

TracksModel *MpvObject::audioTracksModel() const {
    return m_audioTracksModel;
}

TracksModel *MpvObject::subtitleTracksModel() const {
    return m_subtitleTracksModel;
}

QUrl MpvObject::getOverlayFileUrl() const {
    return QUrl::fromLocalFile(QString::fromStdString(SyncHelper::instance().variables.overlayFile));
}

QString MpvObject::getReadableExternalConfiguration(const QString &folder) {
    QString returnStr;

    QStringList confFiles;
    if (folder.isEmpty()) {
        confFiles.append(QString::fromStdString(SyncHelper::instance().configuration.confAll));
        confFiles.append(QString::fromStdString(SyncHelper::instance().configuration.confMasterOnly));
        confFiles.append(QString::fromStdString(SyncHelper::instance().configuration.confNodesOnly));
    } else {
        const QString folderPath = QStringLiteral("./data/mpv-conf/") + folder;
        confFiles.append(folderPath + QStringLiteral("/all.json"));
        confFiles.append(folderPath + QStringLiteral("/master-only.json"));
        confFiles.append(folderPath + QStringLiteral("/nodes-only.json"));
    }

    for (const QString conf : confFiles) {
        returnStr.append(conf + QStringLiteral("\n"));
        QFileInfo confFileInfo(conf);
        if (confFileInfo.exists()) {
            QFile f(conf);
            if (!f.open(QIODevice::ReadOnly)) {
                returnStr.append(QStringLiteral("Configuration file could not be opened\n"));
            }
            returnStr.append(TextEncoding::decode(f.readAll()) + QStringLiteral("\n"));
            f.close();
        } else {
            returnStr.append(QStringLiteral("Configuration file was not found\n"));
        }
    }
    return returnStr;
}

int MpvObject::setProperty(const QString &name, const QVariant &value, bool debug) {
    auto result = mpv::qt::set_property(mpv, name, value, debug);
    if (keptPlayerValues().contains(name)) {
        readPlayerValue(name);
        if (name == QStringLiteral("time-pos")) {
            m_lastSetPosition = value.toDouble();
            m_checkNextPosition = true;
        }
    }
    if (debug) {
        DEBUG << mpv::qt::get_error(result);
    }
    return result;
}

QVariant MpvObject::playerValue(const QString &name) const {
    const std::lock_guard<std::mutex> lock(m_playerValuesMutex);
    return m_playerValues.value(name);
}

void MpvObject::setPlayerValue(const QString &name, const QVariant &value) {
    const std::lock_guard<std::mutex> lock(m_playerValuesMutex);
    m_playerValues.insert(name, value);
}

void MpvObject::readPlayerValue(const QString &name) {
    setPlayerValue(name, getProperty(name));
}

void MpvObject::readPlayerValues() {
    for (const QString &name : keptPlayerValues())
        readPlayerValue(name);
}

QVariant MpvObject::getProperty(const QString &name, bool debug) {
    auto result = mpv::qt::get_property(mpv, name);
    if (debug) {
        DEBUG << mpv::qt::get_error(result);
    }
    return result;
}

QVariant MpvObject::command(const QVariant &params, bool debug) {
    if (const QStringList list = params.toStringList(); list.value(0) == QStringLiteral("loadfile")) {
        m_loadCommand = list;
        m_pausedBeforeResume.reset();
    }
    auto result = mpv::qt::command(mpv, params);
    if (debug) {
        DEBUG << mpv::qt::get_error(result);
    }
    return result;
}

QString MpvObject::md5(const QString &str) {
    auto md5 = QCryptographicHash::hash((str.toUtf8()), QCryptographicHash::Md5);

    return QString::fromUtf8(md5.toHex());
}

void MpvObject::addView(MpvView* view) {
    if (!view)
        return;
    // mpv_views is read by the render thread (fboTextureId/fboWidth/fboHeight
    // and MpvRenderer::render) under m_renderMutex, so every mutation has to
    // take the same lock. Without this the render thread can observe a
    // half-resized vector and dereference a dangling mpv_views[0].
    std::lock_guard<std::recursive_mutex> lock(m_renderMutex);
    if (view->m_link->preview) {
        m_deck->previews.push_back(view);
        connect(this, &MpvObject::standbyChanged, view, &MpvView::update);
        return;
    }
    mpv_views.push_back(view);
    std::sort(mpv_views.begin(), mpv_views.end());
    mpv_views.erase(std::unique(mpv_views.begin(), mpv_views.end()), mpv_views.end());
}

void MpvObject::removeView(MpvView* view) {
    std::lock_guard<std::recursive_mutex> lock(m_renderMutex);
    if (view->m_link->preview) {
        disconnect(this, &MpvObject::standbyChanged, view, &MpvView::update);
        std::erase(m_deck->previews, view);
        return;
    }
    auto it = std::find(mpv_views.begin(), mpv_views.end(), view);
    if (it != mpv_views.end()) {
        mpv_views.erase(it);
    }
    if (m_contextView == view) {
        m_contextView = nullptr;
    }
}

// The view that renders mpv and blits into the other views. Its window has to be shown, as a
// hidden window never renders. The item itself may be hidden: the 3D view hides the main video
// but still shows mpv's texture. mpv_views is ordered by pointer, so its order means nothing here.
MpvView* MpvObject::primaryView() const {
    std::lock_guard<std::recursive_mutex> lock(m_renderMutex);
    const auto windowShown = [](const MpvView* view) {
        return view->window() && view->window()->isExposed();
    };
    if (m_contextView && windowShown(m_contextView))
        return m_contextView;
    for (MpvView* view : mpv_views) {
        if (windowShown(view))
            return view;
    }
    if (m_contextView)
        return m_contextView;
    return mpv_views.empty() ? nullptr : mpv_views.front();
}

// Called by mpv from its own thread; targets the MpvObject, since any single view may be destroyed first.
void MpvObject::mpvRedraw(void* ctx) {
    auto* obj = static_cast<MpvObject*>(ctx);
    if (!obj)
        return;
    QMetaObject::invokeMethod(obj, [obj]() {
        if (MpvView* primary = obj->primaryView())
            primary->update();
    }, Qt::QueuedConnection);
}

MpvView::MpvView(QQuickItem* parent)
    : MpvView(parent, false) {}

MpvView::MpvView(QQuickItem* parent, bool preview)
    : QQuickFramebufferObject(parent), fbo(nullptr), obj(nullptr), m_renderingPriority(1000),
    m_link(std::make_shared<MpvViewLink>()) {
    m_link->view = this;
    m_link->preview = preview;
}

MpvView::~MpvView() {
    {
        // Waits for a render in progress; the renderer outlives this item.
        std::lock_guard<std::mutex> linkLock(m_link->mutex);
        m_link->view = nullptr;
    }
    if (obj)
        obj->removeView(this);
}

QQuickFramebufferObject::Renderer* MpvView::createRenderer() const {
    if (window())
        window()->setPersistentSceneGraph(true);
    return new MpvRenderer(m_link);
}

MpvObject* MpvView::mpvObject() const {
    return obj;
}

void MpvView::setMpvObject(MpvObject* mpv) {
    if (obj == mpv)
        return;
    if (obj)
        obj->removeView(this);
    {
        std::lock_guard<std::mutex> linkLock(m_link->mutex);
        obj = mpv;
    }
    if (obj)
        obj->addView(this);
    Q_EMIT mpvObjectChanged();
}

QOpenGLFramebufferObject* MpvView::fboObject() const {
    return fbo;
}

int MpvView::renderingPriority() const {
    return m_renderingPriority;
}

void MpvView::setRenderingPriority(int rp) {
    m_renderingPriority = rp;
    Q_EMIT renderingPriorityChanged();
}

MpvRenderer::MpvRenderer(std::shared_ptr<MpvViewLink> link)
    : m_link{ std::move(link) } {
}

MpvRenderer::~MpvRenderer() {
    // Destroyed on the render thread with the OpenGL context current, so this
    // is the right place to release the NDI output GPU resources.
    std::lock_guard<std::mutex> linkLock(m_link->mutex);
    MpvView* view = m_link->view; // null when the item is already gone
    if (m_link->preview) {
        if (view)
            view->fbo = nullptr;
        return;
    }
    bool isPrimaryView = true;
    if (view && view->obj) {
        std::lock_guard<std::recursive_mutex> lock(view->obj->m_renderMutex);
        isPrimaryView = view->obj->mpv_views.empty() || view->obj->primaryView() == view;
        view->fbo = nullptr;
    }
    else if (view) {
        view->fbo = nullptr;
    }
    if (isPrimaryView && NdiSenderModel::instance()) {
        NdiSenderModel::instance()->cleanupGL();
    }
#ifdef MOVIE_PREVIEW_SUPPORT
    if (isPrimaryView && MoviePreviewStreamer::instance()) {
        MoviePreviewStreamer::instance()->cleanupGL();
    }
#endif
}

void MpvRenderer::render() {
    std::lock_guard<std::mutex> linkLock(m_link->mutex);
    MpvView* view = m_link->view;
    if (!view || !view->obj) {
        return;
    }

    std::lock_guard<std::recursive_mutex> lock(view->obj->m_renderMutex);
    if (m_link->preview) {
        // Sample only the already rendered standby texture. The live player's
        // renderer owns decoding, frame swaps, NDI and movie preview output.
        const auto &deck = *view->obj->m_deck;
        auto *gl = QOpenGLContext::currentContext()->extraFunctions();
        gl->glDisable(GL_SCISSOR_TEST);
        gl->glDisable(GL_BLEND);
        gl->glDisable(GL_DEPTH_TEST);
        gl->glClearColor(0, 0, 0, 1);
        gl->glClear(GL_COLOR_BUFFER_BIT);
        if (deck.rendered && deck.fbo && deck.progress == 1.f && (m_blitter.isCreated() || m_blitter.create())) {
            const QSize area = framebufferObject()->size();
            const QSize size = deck.fbo->size().scaled(area, Qt::KeepAspectRatio);
            gl->glViewport((area.width() - size.width()) / 2, (area.height() - size.height()) / 2,
                           size.width(), size.height());
            m_blitter.bind();
            m_blitter.blit(deck.fbo->texture(), QMatrix4x4(), QOpenGLTextureBlitter::OriginBottomLeft);
            m_blitter.release();
        }
        QQuickOpenGLUtils::resetOpenGLState();
        return;
    }
    if (!view->obj->mpv_gl)
        return;

    view->fbo = framebufferObject();

    // Pick up any pending video size change safely under the lock.
    if (view->obj->m_pendingVideoWidth > 0 && view->obj->m_pendingVideoHeight > 0) {
        view->obj->m_videoWidth = view->obj->m_pendingVideoWidth;
        view->obj->m_videoHeight = view->obj->m_pendingVideoHeight;
        view->obj->m_pendingVideoWidth = 0;
        view->obj->m_pendingVideoHeight = 0;
    }

    // Determine the video's native size from the observed video-params.
    // m_videoWidth/m_videoHeight are updated via MPV_EVENT_PROPERTY_CHANGE.
    const int videoW = view->obj->m_videoWidth;
    const int videoH = view->obj->m_videoHeight;

    // Ensure the shared mpv_fbo always matches the native video dimensions.
    // This is the single render target for mpv; views are blitted from it.
    if (videoW > 0 && videoH > 0) {
        if (!view->obj->mpv_fbo
            || view->obj->mpv_fbo->width() != videoW
            || view->obj->mpv_fbo->height() != videoH) {
            delete view->obj->mpv_fbo;
            view->obj->mpv_fbo = new QOpenGLFramebufferObject(QSize(videoW, videoH));
        }
    }

    // If we still have no dedicated FBO (no video loaded yet), fall back to
    // the view's own FBO so mpv can at least render something.
    QOpenGLFramebufferObject* renderTarget = view->obj->mpv_fbo
        ? view->obj->mpv_fbo
        : view->fbo;

    if (!renderTarget)
        return;

    mpv_opengl_fbo mpfbo;
    mpfbo.fbo = static_cast<int>(renderTarget->handle());
    mpfbo.w = renderTarget->width();
    mpfbo.h = renderTarget->height();
    mpfbo.internal_format = 0;

    int block = 0; // see mpv::qt::set_frame_timing()
    mpv_render_param params[] = {
        {MPV_RENDER_PARAM_OPENGL_FBO, &mpfbo},
        {MPV_RENDER_PARAM_BLOCK_FOR_TARGET_TIME, &block},
        {MPV_RENDER_PARAM_INVALID, nullptr}
    };
    {
        MpvGlSync::RenderScope fenceScope(view->obj->m_mpvFences);
        mpv_render_context_render(view->obj->mpv_gl, params);
    }

    view->obj->renderSecondDeck(renderTarget, m_blitter);
    view->obj->m_fboReady = (view->obj->mpv_fbo != nullptr);

    // Blit the shared mpv_fbo into every visible view's own FBO,
    // letterboxed/pillarboxed to preserve the video aspect ratio.
    if (view->obj->mpv_fbo) {
        const int srcW = view->obj->mpv_fbo->width();
        const int srcH = view->obj->mpv_fbo->height();
        const QRect sourceRect(0, 0, srcW, srcH);
        const float srcAspect = static_cast<float>(srcW) / static_cast<float>(srcH);

        for (MpvView* v : view->obj->mpv_views) {
            if (!v->fbo || !v->isVisible())
                continue;

            const int dstW = v->fbo->width();
            const int dstH = v->fbo->height();
            if (dstW <= 0 || dstH <= 0 || srcW <= 0 || srcH <= 0)
                continue;
            const float dstAspect = static_cast<float>(dstW) / static_cast<float>(dstH);

            int targetW = dstW;
            int targetH = dstH;
            int targetX = 0;
            int targetY = 0;

            if (srcAspect > dstAspect) {
                // Letterbox: fit width, add bars top/bottom
                targetH = static_cast<int>(static_cast<float>(dstW) / srcAspect);
                targetY = (dstH - targetH) / 2;
            }
            else if (srcAspect < dstAspect) {
                // Pillarbox: fit height, add bars left/right
                targetW = static_cast<int>(static_cast<float>(dstH) * srcAspect);
                targetX = (dstW - targetW) / 2;
            }

            const QRect targetRect(targetX, targetY, targetW, targetH);

            if (sourceRect == targetRect && v->fbo->size() == view->obj->mpv_fbo->size()) {
                QOpenGLContext* currentContext = QOpenGLContext::currentContext();
                if (currentContext && currentContext->extraFunctions()) {
                    currentContext->extraFunctions()->glCopyImageSubData(
                        view->obj->mpv_fbo->texture(),
                        view->obj->mpv_fbo->format().textureTarget(),
                        0, 0, 0, 0,
                        v->fbo->texture(),
                        v->fbo->format().textureTarget(),
                        0, 0, 0, 0,
                        srcW, srcH, 1);
                }
            }
            else {
                v->fbo->bind();
                glClearColor(0.f, 0.f, 0.f, 1.f);
                glClear(GL_COLOR_BUFFER_BIT);
                QOpenGLFramebufferObject::blitFramebuffer(v->fbo, targetRect,
                    view->obj->mpv_fbo, sourceRect);
                v->fbo->release();
            }
        }
    }

    // Publish the freshly rendered frame over NDI. This runs on the render
    // thread, where the OpenGL context holding mpv_fbo is current.
    // render() is invoked once per view, so only the first view drives the
    // output to avoid sending the same frame several times per tick.
    // renderFrameFromMpv is a no-op while the 3D view is the NDI source.
    const bool isPrimaryView = view->obj->mpv_views.empty()
        || view->obj->primaryView() == view;
#ifdef CPLAY_PLAYBACK_TESTS
    if (PlaybackTest::active && isPrimaryView && renderTarget->size() == QSize(320, 180))
        PlaybackTest::sampleMaster(renderTarget->texture());
#endif
    if (isPrimaryView && NdiSenderModel::instance()) {
        NdiSenderModel::instance()->renderFrameFromMpv();
    }

#ifdef MOVIE_PREVIEW_SUPPORT
    // The live picture of the movie view, only while a browser watches it.
    MoviePreviewStreamer* preview = MoviePreviewStreamer::instance();
    if (isPrimaryView && preview && preview->wantsLiveFrames()) {
        preview->captureLiveFrame(view->obj->mpv_fbo);
    }
#endif
}

bool MpvObject::createRenderContext(mpv_handle *handle, mpv_render_context **context, MpvGlSync::FenceTracker &fences) {
    // On libmpv versions that leak their vsync fences, the GL lookup is wrapped so C-Play
    // can delete them (see utils/mpvglsync.h); otherwise mpv gets get_proc_address_mpv unchanged.
    MpvGlSync::InitContext glInit{get_proc_address_mpv, nullptr};
    mpv_opengl_init_params gl_init_params[1] = { MpvGlSync::initParams(fences, glInit) };
    const char* renderApiType = MPV_RENDER_API_TYPE_OPENGL;
#ifdef MPV_RENDER_API_TYPE_OPENGL_NEXT
    // Command-line override takes priority, then fall back to PlaybackSettings
    if (commandLineApiOverride()) {
        if (commandLineApiType() == 1) {
            renderApiType = MPV_RENDER_API_TYPE_OPENGL_NEXT;
        }
    } else if (PlaybackSettings::renderApiType() == 1) {
        renderApiType = MPV_RENDER_API_TYPE_OPENGL_NEXT;
    }
#endif
    mpv_render_param params[]{
        {MPV_RENDER_PARAM_API_TYPE, const_cast<char*>(renderApiType)},
        {MPV_RENDER_PARAM_OPENGL_INIT_PARAMS, &gl_init_params},
        {MPV_RENDER_PARAM_INVALID, nullptr} };

    GpuPlayerSlot &slot = m_playerSlots.emplace_back();
    if (!slot.acquire(true)) {
        mpv_set_property_string(handle, "gpu-hwdec-interop", "no");
        mpv_set_property_string(handle, "hwdec", "no");
        sgct::Log::Warning("Too many videos are loaded on this computer for the graphics driver. "
                           "The main video is decoded on the CPU.");
    }
    const bool created = mpv_render_context_create(context, handle, params) >= 0;
    slot.created();
    return created;
}

// Called with m_renderMutex held, before the views, NDI and Live preview read the
// shared texture. Render the outgoing movie on every frame, even when Live is paused.
void MpvObject::renderSecondDeck(QOpenGLFramebufferObject *target, QOpenGLTextureBlitter &blitter) {
    auto &deck = *m_deck;
    if (!deck.handle || deck.initFailed)
        return;
    if (!blitter.isCreated() && !blitter.create()) {
        deck.initFailed = true;
        return;
    }
    if (!deck.gl) {
        // The live picture must not wait for the test. This runs again on the next frame.
        if (!GpuPlayerSlot::prepared())
            return;
        if (!createRenderContext(deck.handle, &deck.gl, deck.fences)) {
            deck.initFailed = true;
            return;
        }
        mpv_render_context_set_update_callback(deck.gl, MpvObject::mpvRedraw, this);
    }
    const bool fading = deck.progress < 1.f;
    if (!fading) {
        if (deck.size.isEmpty()) {
            delete deck.fbo;
            deck.fbo = nullptr;
            return;
        }
        if (deck.rendered)
            return;
        if (!deck.fbo || deck.fbo->size() != deck.size) {
            delete deck.fbo;
            deck.fbo = new QOpenGLFramebufferObject(deck.size);
        }
    }
    if (!deck.fbo || !deck.fbo->isValid())
        return;
    mpv_opengl_fbo dest{int(deck.fbo->handle()), deck.fbo->width(), deck.fbo->height(), 0};
    int block = 0;
    mpv_render_param params[]{
        {MPV_RENDER_PARAM_OPENGL_FBO, &dest},
        {MPV_RENDER_PARAM_BLOCK_FOR_TARGET_TIME, &block},
        {MPV_RENDER_PARAM_INVALID, nullptr}};
    {
        MpvGlSync::RenderScope scope(deck.fences);
        deck.rendered = mpv_render_context_render(deck.gl, params) >= 0;
    }
    if (!fading)
        return;

    target->bind();
    auto *gl = QOpenGLContext::currentContext()->extraFunctions();
    gl->glViewport(0, 0, target->width(), target->height());
    gl->glDisable(GL_DEPTH_TEST);
    gl->glDisable(GL_SCISSOR_TEST);
    gl->glEnable(GL_BLEND);
    gl->glBlendColor(0, 0, 0, deck.progress);
    gl->glBlendFunc(GL_ONE_MINUS_CONSTANT_ALPHA, GL_CONSTANT_ALPHA);
    blitter.bind();
    blitter.blit(deck.fbo->texture(), QMatrix4x4(), QOpenGLTextureBlitter::OriginBottomLeft);
    blitter.release();
    target->release();
    QQuickOpenGLUtils::resetOpenGLState();
}

QOpenGLFramebufferObject* MpvRenderer::createFramebufferObject(const QSize& size) {
    std::lock_guard<std::mutex> linkLock(m_link->mutex);
    MpvView* view = m_link->view;
    if (view && view->obj && !m_link->preview) {
        if (!view->obj->mpv_gl) {
            if (view->obj->createRenderContext(view->obj->mpv, &view->obj->mpv_gl, view->obj->m_mpvFences)) {
                {
                    std::lock_guard<std::recursive_mutex> lock(view->obj->m_renderMutex);
                    view->obj->m_contextView = view;
                }
                mpv_render_context_set_update_callback(view->obj->mpv_gl, MpvObject::mpvRedraw, view->obj);
                if (view->obj->m_resumeAt)
                    QMetaObject::invokeMethod(view->obj, &MpvObject::resumeAfterGraphicsLoss, Qt::QueuedConnection);
                else
                    Q_EMIT view->obj->ready();
            } else {
                // The view stays empty; tried again when its size changes.
                view->obj->mpv_gl = nullptr;
                sgct::Log::Error("Failed to initialize the drawing context of the main video");
            }
        }
    }

    QOpenGLFramebufferObject* newFbo = QQuickFramebufferObject::Renderer::createFramebufferObject(size);
    if (view) {
        if (view->obj) {
            std::lock_guard<std::recursive_mutex> lock(view->obj->m_renderMutex);
            view->fbo = newFbo;
        }
        else {
            view->fbo = newFbo;
        }
    }
    return newFbo;
}
