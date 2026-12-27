/*
 * SPDX-FileCopyrightText:
 * 2023-2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef PLAYERCONTROLLER_H
#define PLAYERCONTROLLER_H

#include <QObject>
#include <QStringList>
#include <QVariantMap>
#include "tcp/tcpcontrolclient.h"

class MpvObject;
class HttpServerThread;
class SlidesModel;
class ControlEventFeed;
class PresenterController;
class MovieController;
class LayerViewController;

class PlayerController : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.PlayerController")

    Q_PROPERTY(MpvObject *mpv READ mpv WRITE setMpv NOTIFY mpvChanged)
    Q_PROPERTY(SlidesModel *slides READ slidesModel WRITE setSlidesModel NOTIFY slidesModelChanged)
    Q_PROPERTY(QString tcpControlError READ tcpControlError NOTIFY tcpControlErrorChanged)
#ifdef WEB_VIEWS_SUPPORT
    Q_MOC_INCLUDE("presentercontroller.h")
    // The presenter view of the slides (served at /presenter/ by the HTTP server).
    Q_PROPERTY(PresenterController *presenter READ presenter CONSTANT)
#endif

public:
    MpvObject *mpv() const;
    explicit PlayerController(QObject *parent = nullptr);
    ~PlayerController() = default;

    void setupConnections();
    QString tcpControlError() const { return m_tcpControlError; }
#ifdef WEB_VIEWS_SUPPORT
    PresenterController *presenter() const { return m_presenter; }
#endif
    Q_INVOKABLE void applyTcpControlSettings();

    Q_PROPERTY(bool nodeWindowsOnTop
        READ nodeWindowsOnTop
        WRITE setNodeWindowsOnTop
        NOTIFY nodeWindowOnTopChanged)

    Q_PROPERTY(float nodeWindowsOpacity
        READ nodeWindowsOpacity
        WRITE setNodeWindowsOpacity
        NOTIFY nodeWindowOpacityChanged)

    Q_PROPERTY(bool nodeWindowOpacityContentBased
        READ nodeWindowOpacityContentBased
        WRITE setNodeWindowOpacityContentBased
        NOTIFY nodeWindowOpacityContentBasedChanged)

    Q_PROPERTY(bool nodeWindowsHideInsteadOfFade
        READ nodeWindowsHideInsteadOfFade
        WRITE setNodeWindowsHideInsteadOfFade
        NOTIFY nodeWindowsHideInsteadOfFadeChanged)

    // Sync test pattern drawn by the nodes (0 = off, 1 = pattern only, 2 = over the content).
    // Not saved: every session starts with it off.
    Q_PROPERTY(int nodeSyncTestMode
        READ nodeSyncTestMode
        WRITE setNodeSyncTestMode
        NOTIFY nodeSyncTestModeChanged)

    Q_PROPERTY(bool syncProperties
        READ syncProperties
        WRITE setSyncProperties
        NOTIFY syncPropertiesChanged)

    Q_PROPERTY(int masterNdiOnNodes
        READ masterNdiOnNodes
        WRITE setMasterNdiOnNodes
        NOTIFY masterNdiOnNodesChanged)

    Q_PROPERTY(QString masterNdiName
        READ masterNdiName
        WRITE setMasterNdiName
        NOTIFY masterNdiNameChanged)

    // Per-node health table (FPS, drops, sync offset, GPU load, decoder state, latency),
    // collected from the cluster nodes over SGCT's DataTransfer channel.
    Q_PROPERTY(QVariantList nodeTelemetry
        READ nodeTelemetry
        NOTIFY nodeTelemetryChanged)

    Q_INVOKABLE void setNodeTelemetryEnabled(bool enabled);
    Q_INVOKABLE bool nodeTelemetryEnabled() const;
    Q_INVOKABLE void setNodeTelemetryInterval(int ms);
    Q_INVOKABLE int nodeTelemetryInterval() const;

    // Node measurement over time: per-node averages/peaks (GPU render/decode, FPS, drops)
    // accumulated from the telemetry reports between start and stop. See
    // NodeTelemetryManager::measurementSummary() for the map layout.
    Q_PROPERTY(QVariantMap nodeMeasurement
        READ nodeMeasurement
        NOTIFY nodeMeasurementChanged)
    Q_PROPERTY(bool nodeMeasurementFollowsPlayback
        READ nodeMeasurementFollowsPlayback
        WRITE setNodeMeasurementFollowsPlayback
        NOTIFY nodeMeasurementFollowsPlaybackChanged)

    // Downsampled GPU load series for the timeline graph; see
    // NodeTelemetryManager::measurementTimeline().
    Q_INVOKABLE QVariantMap nodeMeasurementTimeline(int buckets) const;
    Q_INVOKABLE void startNodeMeasurement();
    Q_INVOKABLE void stopNodeMeasurement();
    // Writes the recorded samples to data/log/node_measurement_<date>_<time>.csv.
    // Returns the written file path, or an empty string and sets nodeMeasurementError.
    Q_INVOKABLE QString exportNodeMeasurementCsv();
    Q_INVOKABLE QString nodeMeasurementError() const { return m_nodeMeasurementError; }

    // Display and sync check of the cluster (resolution, refresh rate, swap group, NVIDIA
    // Quadro Sync / AMD GL-Sync), refreshed with the telemetry. See
    // NodeTelemetryManager::displaySync() for the map layout.
    Q_PROPERTY(QVariantMap nodeDisplaySync
        READ nodeDisplaySync
        NOTIFY nodeDisplaySyncChanged)

    // Per-node file load failures reported by the cluster nodes (always-on, independent of the
    // telemetry toggle). One row per failed (node, path) pair.
    Q_PROPERTY(QVariantList nodeLoadFailures
        READ nodeLoadFailures
        NOTIFY nodeLoadFailuresChanged)

    Q_INVOKABLE QString supportedImageNameFilters() const;
    Q_INVOKABLE QStringList supportedImageDecoderNames() const;
    Q_INVOKABLE QString imageRingBufferGpuMemoryText(int percent) const;

public Q_SLOTS:
    void QuitCPlay();
    void Next();
    void Previous();
    void Pause();
    void PlayPause();
    void Stop();
    void Play();
    void Rewind();
    void Seek(int timeInSec);
    void SetAutoPlay(bool value);
    void SetPosition(double pos);
    void LoadFromAudioTracks(int idx);
    void LoadFromPlaylist(int idx);
    void LoadFromSections(int idx);
    void LoadFromSlides(int idx);
    void SelectFromSlides(int idx);
    void SetSpeed(double factor);
    void SetVolume(int level);
    void SetSyncVolumeVisibilityFading(bool value);
    void FadeVolumeDown();
    void FadeVolumeUp();
    void FadeImageDown();
    void FadeImageUp();
    void SpinPitchUp(bool run);
    void SpinPitchDown(bool run);
    void SpinYawLeft(bool run);
    void SpinYawRight(bool run);
    void SpinRollCW(bool run);
    void SpinRollCCW(bool run);
    void OrientationAndSpinReset();
    void RunSurfaceTransition();
    void SlidePrevious();
    void SlideNext();
    void ResetSlidesToStart();
    void DispatchControlOperation(const QString &operation, const QString &parameter);

    QString returnRelativeOrAbsolutePath(const QString &path);
    QString checkAndCorrectPath(const QString &path);
    QString returnFileBaseName(const QString &path);
    QString returnFileName(const QString& path);
    QString returnFileExtension(const QString& path);

    float backgroundVisibility();
    void setBackgroundVisibility(float value);
    QString backgroundImageFile();
    QUrl backgroundImageFileUrl();
    void setBackgroundImageFile(const QString &path);
    int backgroundGridMode();
    void setBackgroundGridMode(int value);
    int backgroundStereoMode();
    void setBackgroundStereoMode(int value);
    // 0 = show the background image, 1 = show the background color instead.
    int backgroundMode();
    void setBackgroundMode(int value);
    // Background color as "#RRGGBB".
    QString backgroundColor();
    void setBackgroundColor(const QString &color);

    float foregroundVisibility();
    void setForegroundVisibility(float value);
    QString foregroundImageFile();
    QUrl foregroundImageFileUrl();
    void setForegroundImageFile(const QString &path);
    int foregroundGridMode();
    void setForegroundGridMode(int value);
    int foregroundStereoMode();
    void setForegroundStereoMode(int value);

    QString noSignalImageForCapture();
    void setNoSignalImageForCapture(const QString &path);
    QString noSignalImageForDirectShow();
    void setNoSignalImageForDirectShow(const QString &path);

    // Master placeholder background of Capture, DirectShow and Spout layers (saved to ImageSettings).
    void setCapturePlaceholderBackground(bool enabled, const QString &color);

    float backgroundVisibilityOnMaster();
    void setViewModeOnMaster(int value);
    int getViewModeOnMaster();
    void setViewModeOnClients(int value);
    int getViewModeOnClients();

    int masterNdiOnNodes();
    void setMasterNdiOnNodes(int value);

    QString masterNdiName();
    void setMasterNdiName(const QString &value);

    bool rewindMediaOnEOF();
    void setRewindMediaOnEOF(bool value);

    bool nodeWindowsOnTop();
    void setNodeWindowsOnTop(bool value);

    float nodeWindowsOpacity();
    void setNodeWindowsOpacity(float value);

    bool nodeWindowOpacityContentBased();
    void setNodeWindowOpacityContentBased(bool value);

    bool nodeWindowsHideInsteadOfFade();
    void setNodeWindowsHideInsteadOfFade(bool value);

    int nodeSyncTestMode();
    void setNodeSyncTestMode(int mode);

    bool syncProperties();
    void setSyncProperties(bool value);

    void takeNodeScreenshot(const QString& screenshotPath);
    void setCaptureBackBuffer(bool backBuffer);

Q_SIGNALS:
    void tcpControlErrorChanged();
    void quitCPlay();
    void next();
    void previous();
    void pause();
    void playpause();
    void stop();
    void play();
    void seek(int offset);
    void loadFromPlaylist(int idx);
    void loadFromSections(int idx);
    void spinPitchUp(bool run);
    void spinPitchDown(bool run);
    void spinYawLeft(bool run);
    void spinYawRight(bool run);
    void spinRollCCW(bool run);
    void spinRollCW(bool run);
    void orientationAndSpinReset();
    void runSurfaceTransition();
    void resetSlidesToStart();
    void mpvChanged();
    void slidesModelChanged();
    void backgroundImageChanged();
    void backgroundVisibilityChanged();
    void backgroundModeChanged();
    void backgroundColorChanged();
    void foregroundImageChanged();
    void foregroundVisibilityChanged();
    void viewModeOnClientsChanged();
    void masterNdiOnNodesChanged();
    void masterNdiNameChanged();
    void rewindMediaOnEOFChanged();
    void nodeWindowOnTopChanged();
    void nodeWindowOpacityChanged();
    void nodeWindowOpacityContentBasedChanged();
    void nodeWindowsHideInsteadOfFadeChanged();
    void nodeSyncTestModeChanged();
    void syncPropertiesChanged();
    void nodeTelemetryChanged();
    void nodeDisplaySyncChanged();
    void nodeMeasurementChanged();
    void nodeMeasurementFollowsPlaybackChanged();
    void nodeLoadFailuresChanged();

private:
    void setupControlEvents();
    ControlEventFeed *m_controlEvents = nullptr;
    bool resolveTcpControlSelection(const QString &operation, const QString &parameter, int &index) const;
    QString m_tcpControlError;
    void setMpv(MpvObject *mpv);

    SlidesModel *slidesModel() const;
    void setSlidesModel(SlidesModel* sm);

    QVariantList nodeTelemetry() const;
    QVariantMap nodeDisplaySync() const;

    QVariantMap nodeMeasurement() const;
    bool nodeMeasurementFollowsPlayback() const;
    void setNodeMeasurementFollowsPlayback(bool follow);
    void onPlaybackPauseChanged(); // starts/stops the node measurement when following playback
    QString m_nodeMeasurementError;

    QVariantList nodeLoadFailures() const;

    void setupHttpServer();
    bool storableNoSignalImagePath(const QString &path, QString &stored);
    void applyNoSignalImages();

    MpvObject *m_mpv;
    SlidesModel* m_slidesModel;
    HttpServerThread *httpServer;
#ifdef WEB_VIEWS_SUPPORT
    PresenterController *m_presenter;
    MovieController *m_movie;
    LayerViewController *m_layerView;
#endif
    QString m_backgroundFile;
    QString m_foregroundFile;
    int m_viewModeOnMaster;
    bool m_rewindMediaOnEOF = false;
};

#endif // PLAYERCONTROLLER_H
