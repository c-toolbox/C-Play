/*
 * SPDX-FileCopyrightText:
 * 2024-2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef LAYERQTITEM_H
#define LAYERQTITEM_H

#include <QOpenGLBuffer>
#include <QOpenGLFunctions>
#include <QOpenGLShaderProgram>
#include <QOpenGLVertexArrayObject>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickWindow>
#include <QColor>
#include <QElapsedTimer>
#include <QPointF>
#include <QPointer>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>
#include <layers/baselayer.h>
#include <memory>
#include <mutex>
#include "tracksmodel.h"

class LayerQtOpenGLObject : public QObject, protected QOpenGLFunctions {
    Q_OBJECT
public:
    LayerQtOpenGLObject(QObject* parent = nullptr);
    ~LayerQtOpenGLObject();

    void setWindowSize(const QSize &size);
    void setViewportSize(const QSize &size);
    void setPosition(const QPoint &position);
    void setWindow(QQuickWindow *window);
    void setUpdateLayer(bool value);
    void setItemVisible(bool visible);
    void setOwnsLayer(bool owns);

    BaseLayer *layer();
    // Called in sync() while the GUI thread is blocked; the copy keeps the layer alive while it is painted.
    void setLayer(const std::shared_ptr<BaseLayer> &l);

    QPoint viewOffset();
    QSize viewSize();
    void calculateViewParameters();

    void reportSwap();

    Q_INVOKABLE void init();
    Q_INVOKABLE void paint();

    QString layerCaptureTargetNode() const;
    void setLayerCaptureTargetNode(QString role);

    // Shows the layer with its post effects, over a checkerboard where they make it transparent.
    void setShowPostEffects(bool show);
    // Samples the layer texture (before post effects) around uv (0..1, bottom left origin)
    // on the next paint and reports the average with colorPicked().
    void requestColorPick(const QPointF &uv);

Q_SIGNALS:
    void viewChanged();
    void colorPicked(const QColor &color);

private:
    void readPendingColorPick();
    // Drops this object's reference to the layer (render thread).
    void releaseLayer();

    bool m_updateLayer = false;
    bool m_itemVisible = false;
    bool m_ownsLayer = false;
    bool m_showPostEffects = true;
    std::mutex m_pickMutex;
    bool m_pickPending = false;
    QPointF m_pickUv;
    QSize m_windowSize;
    QSize m_viewportSize;
    QPoint m_position;
    QPoint m_viewOffset;
    QSize m_viewSize;
    QOpenGLShaderProgram *m_program = nullptr;
    QOpenGLShaderProgram *m_postProgram = nullptr;
    QQuickWindow *m_window = nullptr;
    std::shared_ptr<BaseLayer> m_layerRef;
    BaseLayer *m_layer = nullptr; // m_layerRef.get()

    QOpenGLVertexArrayObject m_vao;
    QOpenGLBuffer m_vbo;
};

class LayerQtItem : public QQuickItem {
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(int layerIdx READ layerIdx WRITE setLayerIdx NOTIFY layerChanged)
    Q_PROPERTY(int layerStereoMode READ layerStereoMode WRITE setLayerStereoMode NOTIFY layerValueChanged)
    Q_PROPERTY(int layerEyeMode READ layerEyeMode WRITE setLayerEyeMode NOTIFY layerValueChanged)
    Q_PROPERTY(int layerGridMode READ layerGridMode WRITE setLayerGridMode NOTIFY layerValueChanged)
    Q_PROPERTY(int layerVisibility READ layerVisibility WRITE setLayerVisibility NOTIFY layerValueChanged)
    Q_PROPERTY(int layerVisibilityMaximum READ layerVisibilityMaximum NOTIFY layerValueChanged)
    Q_PROPERTY(bool layerVisibilityLocked READ layerVisibilityLocked WRITE setLayerVisibilityLocked NOTIFY layerValueChanged)
    // True when the visibility above is the selected sub-layer's rather than the layer's
    // (not for duplicates, which are faded from the layer list).
    Q_PROPERTY(bool layerVisibilityOfSubLayer READ layerVisibilityOfSubLayer NOTIFY layerValueChanged)
    Q_PROPERTY(bool layerHasAudio READ layerHasAudio NOTIFY layerHasAudioChanged)
    // True when the layer reports live audio levels from its decoded audio path (NDI, OMT, DirectShow and WebRTC).
    Q_PROPERTY(bool layerHasAudioLevels READ layerHasAudioLevels NOTIFY layerChanged)
    // Current audio level in [0..1] for visualization purposes; refreshed by the window timer.
    Q_PROPERTY(float layerAudioLevel READ layerAudioLevel NOTIFY layerAudioLevelChanged)
    // Whether the audio level meter for this layer is enabled in the LayerView; while disabled
    // the layer skips its per-sample peak computation (see BaseLayer::setAudioLevelsEnabled()).
    Q_PROPERTY(bool layerAudioLevelsEnabled READ layerAudioLevelsEnabled WRITE setLayerAudioLevelsEnabled NOTIFY layerValueChanged)
    Q_PROPERTY(int layerAudioId READ layerAudioId WRITE setLayerAudioId NOTIFY layerValueChanged)
    Q_PROPERTY(int layerVolume READ layerVolume WRITE setLayerVolume NOTIFY layerValueChanged)
    Q_PROPERTY(int layerCurrentVolume READ layerCurrentVolume NOTIFY layerValueChanged)
    Q_PROPERTY(int layerSlideVolume READ layerSlideVolume NOTIFY layerValueChanged)
    Q_PROPERTY(bool layerPause READ layerPause WRITE setLayerPause NOTIFY layerPositionChanged)
    Q_PROPERTY(double layerPosition READ layerPosition WRITE setLayerPosition NOTIFY layerPositionChanged)
    Q_PROPERTY(double layerDuration READ layerDuration NOTIFY layerPositionChanged)
    Q_PROPERTY(double layerRemaining READ layerRemaining NOTIFY layerPositionChanged)
    Q_PROPERTY(int layerEofMode READ layerEofMode WRITE setLayerEofMode NOTIFY layerValueChanged)
    Q_PROPERTY(QString layerMpvOptions READ layerMpvOptions WRITE setLayerMpvOptions NOTIFY layerValueChanged)
    Q_PROPERTY(QString layerMpvOptionsSuffix READ layerMpvOptionsSuffix NOTIFY layerValueChanged)
    Q_PROPERTY(bool layerLoopTimeEnabled READ layerLoopTimeEnabled WRITE setLayerLoopTimeEnabled NOTIFY layerValueChanged)
    Q_PROPERTY(double layerLoopTimeA READ layerLoopTimeA WRITE setLayerLoopTimeA NOTIFY layerValueChanged)
    Q_PROPERTY(double layerLoopTimeB READ layerLoopTimeB WRITE setLayerLoopTimeB NOTIFY layerValueChanged)
    Q_PROPERTY(int layerPage READ layerPage WRITE setLayerPage NOTIFY layerValueChanged)
    Q_PROPERTY(int layerNumPages READ layerNumPages NOTIFY layerValueChanged)
    Q_PROPERTY(double layerRotatePitch READ layerRotatePitch WRITE setLayerRotatePitch NOTIFY layerValueChanged)
    Q_PROPERTY(double layerRotateYaw READ layerRotateYaw WRITE setLayerRotateYaw NOTIFY layerValueChanged)
    Q_PROPERTY(double layerRotateRoll READ layerRotateRoll WRITE setLayerRotateRoll NOTIFY layerValueChanged)
    // Fisheye crop (Dome grid): enabled, fov, yaw, pitch, roll, left, right, bottom, top.
    Q_PROPERTY(QVariantMap layerFisheyeCrop READ layerFisheyeCrop WRITE setLayerFisheyeCrop NOTIFY layerValueChanged)
    Q_PROPERTY(double layerPlaneWidth READ layerPlaneWidth WRITE setLayerPlaneWidth NOTIFY layerValueChanged)
    Q_PROPERTY(double layerPlaneHeight READ layerPlaneHeight WRITE setLayerPlaneHeight NOTIFY layerValueChanged)
    Q_PROPERTY(int layerPlaneAspectRatio READ layerPlaneAspectRatio WRITE setLayerPlaneAspectRatio NOTIFY layerValueChanged)
    Q_PROPERTY(double layerPlaneAzimuth READ layerPlaneAzimuth WRITE setLayerPlaneAzimuth NOTIFY layerValueChanged)
    Q_PROPERTY(double layerPlaneElevation READ layerPlaneElevation WRITE setLayerPlaneElevation NOTIFY layerValueChanged)
    Q_PROPERTY(double layerPlaneRoll READ layerPlaneRoll WRITE setLayerPlaneRoll NOTIFY layerValueChanged)
    Q_PROPERTY(double layerPlaneDistance READ layerPlaneDistance WRITE setLayerPlaneDistance NOTIFY layerValueChanged)
    Q_PROPERTY(bool layerPlaneCircular READ layerPlaneCircular WRITE setLayerPlaneCircular NOTIFY layerValueChanged)
    Q_PROPERTY(double layerPlaneCentreDegrees READ layerPlaneCentreDegrees WRITE setLayerPlaneCentreDegrees NOTIFY layerValueChanged)
    Q_PROPERTY(double layerPlaneWidthDegrees READ layerPlaneWidthDegrees WRITE setLayerPlaneWidthDegrees NOTIFY layerValueChanged)
    Q_PROPERTY(double layerPlaneHorizontal READ layerPlaneHorizontal WRITE setLayerPlaneHorizontal NOTIFY layerValueChanged)
    Q_PROPERTY(double layerPlaneVertical READ layerPlaneVertical WRITE setLayerPlaneVertical NOTIFY layerValueChanged)
    Q_PROPERTY(bool layerRoiEnabled READ layerRoiEnabled WRITE setLayerRoiEnabled NOTIFY layerValueChanged)
    Q_PROPERTY(QString layerTypeName READ layerTypeName NOTIFY layerValueChanged)
    Q_PROPERTY(QString layerTitle READ layerTitle WRITE setLayerTitle NOTIFY layerValueChanged)
    Q_PROPERTY(QSize textureSize READ textureSize NOTIFY viewChanged)
    Q_PROPERTY(QPoint viewOffset READ viewOffset WRITE setViewOffset NOTIFY viewChanged)
    Q_PROPERTY(QSize viewSize READ viewSize WRITE setViewSize NOTIFY viewChanged)
    Q_PROPERTY(QPoint roiOffset READ roiOffset WRITE setRoiOffset NOTIFY roiChanged)
    Q_PROPERTY(QSize roiSize READ roiSize WRITE setRoiSize NOTIFY roiChanged)
    Q_PROPERTY(QPoint roiTexOffset READ roiTexOffset WRITE setRoiTexOffset NOTIFY roiChanged)
    Q_PROPERTY(QSize roiTexSize READ roiTexSize WRITE setRoiTexSize NOTIFY roiChanged)
    Q_PROPERTY(TracksModel* audioTracksModel READ audioTracksModel NOTIFY audioTracksModelChanged)
    Q_PROPERTY(QString layerText READ layerText WRITE setLayerText NOTIFY layerValueChanged)
    // Web layer: page size in pixels (the texture size), frame rate cap and page load state
    // (0 = loading, 1 = loaded, -1 = failed or not rendering).
    Q_PROPERTY(int layerWebWidth READ layerWebWidth WRITE setLayerWebWidth NOTIFY layerValueChanged)
    Q_PROPERTY(int layerWebHeight READ layerWebHeight WRITE setLayerWebHeight NOTIFY layerValueChanged)
    Q_PROPERTY(int layerWebMaxFps READ layerWebMaxFps WRITE setLayerWebMaxFps NOTIFY layerValueChanged)
    // Slide keys (WebLayer::SlideStepKeys): 0 off, 1 Left/Right, 2 PgUp/PgDown, 3 Up/Down.
    Q_PROPERTY(int layerWebSlideStepKeys READ layerWebSlideStepKeys WRITE setLayerWebSlideStepKeys NOTIFY layerValueChanged)
    // Sort-of sync of the page's timing on nodes that render it themselves (WebLayer::syncPageTiming()).
    Q_PROPERTY(bool layerWebSyncTiming READ layerWebSyncTiming WRITE setLayerWebSyncTiming NOTIFY layerValueChanged)
    Q_PROPERTY(int layerWebLoadState READ layerWebLoadState NOTIFY layerValueChanged)
    Q_PROPERTY(int layerWebLoadProgress READ layerWebLoadProgress NOTIFY layerValueChanged)
    Q_PROPERTY(QString layerTextFontName READ layerTextFontName WRITE setLayerTextFontName NOTIFY layerValueChanged)
    Q_PROPERTY(int layerTextFontSize READ layerTextFontSize WRITE setLayerTextFontSize NOTIFY layerValueChanged)
    Q_PROPERTY(QColor layerTextFontColor READ layerTextFontColor WRITE setLayerTextFontColor NOTIFY layerValueChanged)
    Q_PROPERTY(int layerTextAlignment READ layerTextAlignment WRITE setLayerTextAlignment NOTIFY layerValueChanged)
    Q_PROPERTY(QSize layerTextRenderSize READ layerTextRenderSize WRITE setLayerTextRenderSize NOTIFY layerValueChanged)
    // Shader layer: its parameters (see ShaderLayer::inputDefinitions()) and their values by name.
    Q_PROPERTY(QVariantList layerShaderInputs READ layerShaderInputs NOTIFY layerShaderChanged)
    Q_PROPERTY(QString layerShaderDescription READ layerShaderDescription NOTIFY layerShaderChanged)
    Q_PROPERTY(QVariantMap layerShaderValues READ layerShaderValues NOTIFY layerShaderValuesChanged)
    Q_PROPERTY(QSize layerShaderSize READ layerShaderSize WRITE setLayerShaderSize NOTIFY layerValueChanged)
    Q_PROPERTY(double layerShaderSpeed READ layerShaderSpeed WRITE setLayerShaderSpeed NOTIFY layerValueChanged)
    Q_PROPERTY(bool layerShaderPaused READ layerShaderPaused WRITE setLayerShaderPaused NOTIFY layerValueChanged)
    Q_PROPERTY(bool layerShaderRestart READ layerShaderRestart WRITE setLayerShaderRestart NOTIFY layerValueChanged)
    // As an effect on other layers (see ShaderLayer::isEffect() and LayersModel::effectTargets()).
    Q_PROPERTY(bool layerShaderEffect READ layerShaderEffect WRITE setLayerShaderEffect NOTIFY layerShaderChanged)
    Q_PROPERTY(bool layerShaderNeedsPicture READ layerShaderNeedsPicture NOTIFY layerShaderChanged)
    Q_PROPERTY(int layerShaderReduction READ layerShaderReduction WRITE setLayerShaderReduction NOTIFY layerValueChanged)
    Q_PROPERTY(bool layerShaderEffectShown READ layerShaderEffectShown NOTIFY layerShaderEffectShownChanged)
    // Following the sound: band and amount by name of the parameter, the bands now, and why there
    // is no sound (see ShaderLayer::setSoundLink() and audio::SoundFrame).
    Q_PROPERTY(QVariantMap layerShaderSoundLinks READ layerShaderSoundLinks NOTIFY layerShaderValuesChanged)
    Q_PROPERTY(QVariantList layerShaderSound READ layerShaderSound NOTIFY layerShaderSoundChanged)
    Q_PROPERTY(QString layerShaderSoundProblem READ layerShaderSoundProblem NOTIFY layerShaderSoundChanged)
    Q_PROPERTY(bool layerSupportsTextureDivision READ layerSupportsTextureDivision NOTIFY layerValueChanged)
    Q_PROPERTY(bool layerQRCodeDetectionEnabled READ layerQRCodeDetectionEnabled WRITE setLayerQRCodeDetectionEnabled NOTIFY layerValueChanged)
    Q_PROPERTY(int layerTextureDivisionMode READ layerTextureDivisionMode WRITE setLayerTextureDivisionMode NOTIFY layerValueChanged)
    Q_PROPERTY(int layerDivisionGrid READ layerDivisionGrid WRITE setLayerDivisionGrid NOTIFY layerValueChanged)
    Q_PROPERTY(int layerDuplicateCount READ layerDuplicateCount WRITE setLayerDuplicateCount NOTIFY layerValueChanged)
    Q_PROPERTY(QString layerDuplicateName READ layerDuplicateName WRITE setLayerDuplicateName NOTIFY layerValueChanged)
    Q_PROPERTY(QStringList layerDivisionMergeOptions READ layerDivisionMergeOptions NOTIFY layerValueChanged)
    Q_PROPERTY(QString layerDivisionMerge READ layerDivisionMerge WRITE setLayerDivisionMerge NOTIFY layerValueChanged)
    Q_PROPERTY(QStringList layerSubLayerNames READ layerSubLayerNames NOTIFY layerValueChanged)
    Q_PROPERTY(int layerSelectedSubLayer READ layerSelectedSubLayer WRITE setLayerSelectedSubLayer NOTIFY layerValueChanged)
    Q_PROPERTY(int layerSubLayerCount READ layerSubLayerCount NOTIFY layerValueChanged)
    Q_PROPERTY(QRectF layerSelectedSubLayerRoi READ layerSelectedSubLayerRoi NOTIFY layerValueChanged)
    Q_PROPERTY(bool layerFlipY READ layerFlipY WRITE setLayerFlipY NOTIFY layerValueChanged)
    Q_PROPERTY(bool layerUseNoSignalImage READ layerUseNoSignalImage WRITE setLayerUseNoSignalImage NOTIFY layerValueChanged)
    // The layer uses the audio mapping (up/down mix to the output layout of the audio settings);
    // off = the source channels unmixed.
    Q_PROPERTY(bool layerAudioMapping READ layerAudioMapping WRITE setLayerAudioMapping NOTIFY layerValueChanged)
    // The layer follows the spatial audio mapping (Audio mapping dialog); off = standard up/down mix.
    Q_PROPERTY(bool layerSpatialAudio READ layerSpatialAudio WRITE setLayerSpatialAudio NOTIFY layerValueChanged)
    // mpv layers (ao=jack): route the audio through a JACK input into the audio mapping above.
    Q_PROPERTY(bool layerSupportsJackAudio READ layerSupportsJackAudio NOTIFY layerChanged)
    Q_PROPERTY(bool layerJackAudio READ layerJackAudio WRITE setLayerJackAudio NOTIFY layerValueChanged)
    Q_PROPERTY(QString layerOperation READ layerOperation WRITE setLayerOperation NOTIFY layerValueChanged)
    Q_PROPERTY(QString layerParameter READ layerParameter WRITE setLayerParameter NOTIFY layerValueChanged)
    Q_PROPERTY(QString layerRestUrl READ layerRestUrl WRITE setLayerRestUrl NOTIFY layerValueChanged)
    Q_PROPERTY(QString layerTcpCommandId READ layerTcpCommandId WRITE setLayerTcpCommandId NOTIFY layerValueChanged)
    Q_PROPERTY(QString layerWhepUrl READ layerWhepUrl WRITE setLayerWhepUrl NOTIFY layerValueChanged)
    // HTTP Basic auth for a WebRTC (WHEP) layer, sent as an Authorization header on the WHEP request.
    Q_PROPERTY(QString layerWhepAuthUsername READ layerWhepAuthUsername WRITE setLayerWhepAuthUsername NOTIFY layerValueChanged)
    Q_PROPERTY(QString layerWhepAuthPassword READ layerWhepAuthPassword WRITE setLayerWhepAuthPassword NOTIFY layerValueChanged)
    // Master relay for a WebRTC layer (default on): the master pulls once and relays to all
    // nodes through its hub; when off every node with the layer pulls its own copy directly.
    Q_PROPERTY(bool layerMasterRelay READ layerMasterRelay WRITE setLayerMasterRelay NOTIFY layerValueChanged)
    Q_PROPERTY(int layerSyncDelay READ layerSyncDelay WRITE setLayerSyncDelay NOTIFY layerValueChanged)
    Q_PROPERTY(int layerRestMethod READ layerRestMethod WRITE setLayerRestMethod NOTIFY layerValueChanged)
    Q_PROPERTY(QString layerRestParameters READ layerRestParameters WRITE setLayerRestParameters NOTIFY layerValueChanged)
    Q_PROPERTY(bool layerRestIgnoreStatus READ layerRestIgnoreStatus WRITE setLayerRestIgnoreStatus NOTIFY layerValueChanged)
    Q_PROPERTY(QString layerStreamKey READ layerStreamKey WRITE setLayerStreamKey NOTIFY layerValueChanged)
    Q_PROPERTY(bool layerHasError READ layerHasError NOTIFY layerErrorChanged)
    Q_PROPERTY(QString layerError READ layerError NOTIFY layerErrorChanged)
    Q_PROPERTY(QString layerSourceDescription READ layerSourceDescription NOTIFY layerSourceDescriptionChanged)
    Q_PROPERTY(QString layerSourceIdentifier READ layerSourceIdentifier NOTIFY layerSourceDescriptionChanged)
    Q_PROPERTY(QString layerSourceAudioIdentifier READ layerSourceAudioIdentifier NOTIFY layerSourceDescriptionChanged)
    // File the layer loads from disk (image, video, audio, PDF, multi-video composition), else "".
    Q_PROPERTY(QString layerFilePath READ layerFilePath NOTIFY layerFileStatusChanged)
    // True when layerFilePath does not exist on this computer (checked in the background).
    Q_PROPERTY(bool layerFileMissing READ layerFileMissing NOTIFY layerFileStatusChanged)
#ifdef DIRECTSHOW_SUPPORT
    Q_PROPERTY(QString layerDirectShowPresetKey READ layerDirectShowPresetKey WRITE setLayerDirectShowPresetKey NOTIFY layerValueChanged)
#endif
#ifdef CAPTURE_SUPPORT
    Q_PROPERTY(QString layerCapturePresetKey READ layerCapturePresetKey WRITE setLayerCapturePresetKey NOTIFY layerValueChanged)
    // Role of the only node that captures ("" = every machine resolves its own source).
    // Live state of a Capture layer, e.g. "1920x1080, AMD DirectGMA" or "No signal" (timer-polled).
    Q_PROPERTY(QString layerCaptureStatus READ layerCaptureStatus NOTIFY layerCaptureStatusChanged)
#endif
    Q_PROPERTY(QString layerCaptureTargetNode READ layerCaptureTargetNode WRITE setLayerCaptureTargetNode NOTIFY layerValueChanged)
    Q_PROPERTY(bool layerNdiAvailable READ layerNdiAvailable CONSTANT)
    Q_PROPERTY(bool layerNdiOutputEnabled READ layerNdiOutputEnabled WRITE setLayerNdiOutputEnabled NOTIFY layerValueChanged)
    Q_PROPERTY(bool layerExistOnMasterOnly READ layerExistOnMasterOnly WRITE setLayerExistOnMasterOnly NOTIFY layerValueChanged)
    // Live source layers (NDI, OMT, Stream, YouTube, WebRTC): only the nodes receive the
    // source, the master shows a placeholder (see BaseLayer::receiveOnNodesOnly()).
    Q_PROPERTY(bool layerSupportsReceiveOnNodesOnly READ layerSupportsReceiveOnNodesOnly NOTIFY layerChanged)
    Q_PROPERTY(bool layerReceiveOnNodesOnly READ layerReceiveOnNodesOnly WRITE setLayerReceiveOnNodesOnly NOTIFY layerValueChanged)
    // Capture layers routed to one node (DirectShow, Capture): that node sends the audio it
    // captures to the master, which plays it in sync with the node's video (see BaseLayer::audioToMaster()).
    Q_PROPERTY(bool layerSupportsAudioToMaster READ layerSupportsAudioToMaster NOTIFY layerChanged)
    Q_PROPERTY(bool layerAudioToMaster READ layerAudioToMaster WRITE setLayerAudioToMaster NOTIFY layerValueChanged)
    Q_PROPERTY(QString layerNdiSenderName READ layerNdiSenderName NOTIFY layerValueChanged)
    Q_PROPERTY(bool layerNdiSending READ layerNdiSending NOTIFY layerPositionChanged)
    Q_PROPERTY(bool layerNodeStreamAvailable READ layerNodeStreamAvailable CONSTANT)
    Q_PROPERTY(bool layerNodeStreamOutputEnabled READ layerNodeStreamOutputEnabled WRITE setLayerNodeStreamOutputEnabled NOTIFY layerValueChanged)
    Q_PROPERTY(int layerNodeStreamFormat READ layerNodeStreamFormat WRITE setLayerNodeStreamFormat NOTIFY layerValueChanged)
    Q_PROPERTY(int layerNodeStreamSyncMode READ layerNodeStreamSyncMode WRITE setLayerNodeStreamSyncMode NOTIFY layerValueChanged)
    Q_PROPERTY(QString layerNodeStreamGroup READ layerNodeStreamGroup WRITE setLayerNodeStreamGroup NOTIFY layerValueChanged)
    Q_PROPERTY(int layerNodeStreamPort READ layerNodeStreamPort WRITE setLayerNodeStreamPort NOTIFY layerValueChanged)
    Q_PROPERTY(int layerNodeStreamMaxFps READ layerNodeStreamMaxFps WRITE setLayerNodeStreamMaxFps NOTIFY layerValueChanged)
    Q_PROPERTY(QString layerNodeStreamAddress READ layerNodeStreamAddress NOTIFY layerValueChanged)
    Q_PROPERTY(bool layerNodeStreamSending READ layerNodeStreamSending NOTIFY layerPositionChanged)
    // NDI mode for node streaming: follows the global preference unless overridden.
    Q_PROPERTY(bool layerNodeStreamUseNdi READ layerNodeStreamUseNdi WRITE setLayerNodeStreamUseNdi NOTIFY layerValueChanged)
    // True when the layer has an explicit NDI/UDP override set on it.
    Q_PROPERTY(bool layerNodeStreamNdiOverridden READ layerNodeStreamNdiOverridden NOTIFY layerValueChanged)
    // The NDI source name the nodes receive this layer as in NDI mode.
    Q_PROPERTY(QString layerNodeStreamNdiName READ layerNodeStreamNdiName NOTIFY layerValueChanged)
    // While true, clicks in the view pick a color from the layer (see pickColor()).
    Q_PROPERTY(bool colorPickActive READ colorPickActive WRITE setColorPickActive NOTIFY colorPickActiveChanged)
    // Shows the layer with its post effects (chroma key, color correction, ...).
    Q_PROPERTY(bool showPostEffects READ showPostEffects WRITE setShowPostEffects NOTIFY showPostEffectsChanged)

public:
    LayerQtItem();
    ~LayerQtItem() override;

    bool colorPickActive() const;
    void setColorPickActive(bool active);
    bool showPostEffects() const;
    void setShowPostEffects(bool show);
    // Samples the layer texture (before post effects) at item position x, y and reports
    // the color with colorPicked(). Ignored outside the shown image.
    Q_INVOKABLE void pickColor(qreal x, qreal y);

    int layerIdx() const;
    void setLayerIdx(int idx);

    int layerStereoMode() const;
    void setLayerStereoMode(int mode);

    int layerEyeMode() const;
    void setLayerEyeMode(int mode);

    int layerGridMode() const;
    void setLayerGridMode(int mode);

    int layerVisibility() const;
    int layerVisibilityMaximum() const;
    bool layerVisibilityLocked() const;
    bool layerVisibilityOfSubLayer() const;
    void setLayerVisibilityLocked(bool locked);
    void setLayerVisibility(int value);

    bool layerHasAudio() const;
    // True when the layer reports live audio levels from its decoded audio path.
    bool layerHasAudioLevels() const;
    // Current audio level in [0..1] for visualization purposes (see BaseLayer::audioLevel()).
    float layerAudioLevel() const;
    // Whether the audio level meter for this layer is enabled. The state is kept here so it can
    // be re-applied to a newly selected layer.
    bool layerAudioLevelsEnabled() const;
    void setLayerAudioLevelsEnabled(bool enabled);

    int layerAudioId() const;
    void setLayerAudioId(int value);

    int layerVolume() const;
    int layerCurrentVolume() const;
    int layerSlideVolume() const;
    void setLayerVolume(int value);

    bool layerPause() const;
    void setLayerPause(bool value);

    double layerPosition() const;
    void setLayerPosition(double value);

    double layerDuration() const;
    double layerRemaining() const;

    int layerEofMode() const;
    void setLayerEofMode(int value);

    QString layerMpvOptions() const;
    void setLayerMpvOptions(QString value);
    QString layerMpvOptionsSuffix() const;

    bool layerLoopTimeEnabled() const;
    void setLayerLoopTimeEnabled(bool value);

    double layerLoopTimeA() const;
    void setLayerLoopTimeA(double value);

    double layerLoopTimeB() const;
    void setLayerLoopTimeB(double value);

    int layerPage() const;
    void setLayerPage(int value);
    int layerNumPages() const;

    double layerRotatePitch() const;
    void setLayerRotatePitch(double x);

    double layerRotateYaw() const;
    void setLayerRotateYaw(double y);

    double layerRotateRoll() const;
    void setLayerRotateRoll(double z);

    QVariantMap layerFisheyeCrop() const;
    // Sets the keys present in c, keeps the others.
    void setLayerFisheyeCrop(const QVariantMap &c);
    Q_INVOKABLE void setLayerFisheyeCropValue(const QString &key, const QVariant &value);
    // The FisheyeProjection windows of an SGCT config file, each as a layerFisheyeCrop map
    // plus "name" (node and window).
    Q_INVOKABLE QVariantList fisheyeWindowsInSgctConfig(const QUrl &file) const;

    double layerPlaneWidth() const;
    void setLayerPlaneWidth(double pW);

    double layerPlaneHeight() const;
    void setLayerPlaneHeight(double pH);

    int layerPlaneAspectRatio() const;
    void setLayerPlaneAspectRatio(int parc);

    double layerPlaneAzimuth() const;
    void setLayerPlaneAzimuth(double pA);

    double layerPlaneElevation() const;
    void setLayerPlaneElevation(double pE);

    double layerPlaneRoll() const;
    void setLayerPlaneRoll(double pR);

    double layerPlaneDistance() const;
    void setLayerPlaneDistance(double pD);

    bool layerPlaneCircular() const;
    void setLayerPlaneCircular(bool value);
    double layerPlaneCentreDegrees() const;
    void setLayerPlaneCentreDegrees(double value);
    double layerPlaneWidthDegrees() const;
    void setLayerPlaneWidthDegrees(double value);
    double layerPlaneHorizontal() const;
    void setLayerPlaneHorizontal(double pH);

    double layerPlaneVertical() const;
    void setLayerPlaneVertical(double pV);

    bool layerRoiEnabled();
    void setLayerRoiEnabled(bool value);

    QString layerTypeName();
    QString layerTitle();
    void setLayerTitle(QString value);

    bool layerNdiAvailable() const;
    bool layerNdiOutputEnabled() const;
    void setLayerNdiOutputEnabled(bool enabled);
    bool layerExistOnMasterOnly() const;
    void setLayerExistOnMasterOnly(bool value);
    bool layerSupportsReceiveOnNodesOnly() const;
    bool layerReceiveOnNodesOnly() const;
    void setLayerReceiveOnNodesOnly(bool enabled);
    bool layerSupportsAudioToMaster() const;
    bool layerAudioToMaster() const;
    void setLayerAudioToMaster(bool enabled);
    // State of the audio to master path on this machine (polled by the UI: changes without a signal).
    Q_INVOKABLE QString layerAudioToMasterStatus() const;
    QString layerNdiSenderName() const;
    bool layerNdiSending() const;

    bool layerNodeStreamAvailable() const;
    bool layerNodeStreamOutputEnabled() const;
    void setLayerNodeStreamOutputEnabled(bool enabled);
    int layerNodeStreamFormat() const;
    void setLayerNodeStreamFormat(int format);
    int layerNodeStreamSyncMode() const;
    void setLayerNodeStreamSyncMode(int mode);
    QString layerNodeStreamGroup() const;
    void setLayerNodeStreamGroup(const QString &group);
    int layerNodeStreamPort() const;
    void setLayerNodeStreamPort(int port);
    int layerNodeStreamMaxFps() const;
    void setLayerNodeStreamMaxFps(int fps);
    QString layerNodeStreamAddress() const;
    bool layerNodeStreamSending() const;
    bool layerNodeStreamUseNdi() const;
    void setLayerNodeStreamUseNdi(bool useNdi);
    bool layerNodeStreamNdiOverridden() const;
    QString layerNodeStreamNdiName() const;

    QSize textureSize();

    QPoint viewOffset();
    void setViewOffset(QPoint p);

    QSize viewSize();
    void setViewSize(QSize s);

    QPoint roiOffset();
    void setRoiOffset(QPoint p);

    QSize roiSize();
    void setRoiSize(QSize s);

    Q_INVOKABLE void setRoi(QPoint offset, QSize size);
    Q_INVOKABLE void dragLeft(double Xdiff);
    Q_INVOKABLE void dragRight(double Xdiff);
    Q_INVOKABLE void dragTop(double Ydiff);
    Q_INVOKABLE void dragBottom(double Ydiff);

    QPoint roiTexOffset();
    void setRoiTexOffset(QPoint p);

    QSize roiTexSize();
    void setRoiTexSize(QSize s);

    Q_INVOKABLE void createLayer(int type, QString filepath);
    Q_INVOKABLE void start();
    Q_INVOKABLE void stop();
    Q_INVOKABLE void sync();
    Q_INVOKABLE void cleanup();
    Q_INVOKABLE void updateView();
    // Re-reads the layer values in QML after something else changed them (e.g. an animation).
    Q_INVOKABLE void refreshValues();
    Q_INVOKABLE void updateRoi();
    Q_INVOKABLE void updateEnabled(bool);

    TracksModel* audioTracksModel() const;
    Q_INVOKABLE void loadTracks();

    QString layerText() const;

    int layerWebWidth() const;
    void setLayerWebWidth(int width);
    int layerWebHeight() const;
    void setLayerWebHeight(int height);
    int layerWebMaxFps() const;
    void setLayerWebMaxFps(int fps);
    int layerWebSlideStepKeys() const;
    void setLayerWebSlideStepKeys(int keys);
    bool layerWebSyncTiming() const;
    void setLayerWebSyncTiming(bool sync);
    int layerWebLoadState() const;
    int layerWebLoadProgress() const;
    Q_INVOKABLE void reloadWebPage();
    // Interaction with a Web layer's page through this preview. x and y are item coordinates;
    // kind: 0 press, 1 release, 2 move. Positions outside the image are clamped to its edge.
    Q_INVOKABLE void webMouseEvent(int kind, qreal x, qreal y, int button, int buttons, int modifiers);
    Q_INVOKABLE void webWheelEvent(qreal x, qreal y, int angleDx, int angleDy, int pixelDx, int pixelDy, int buttons, int modifiers);
    Q_INVOKABLE void webKeyEvent(bool press, int key, int modifiers, const QString &text, bool autoRepeat);
    Q_INVOKABLE void webSetInputFocus(bool focus);
    void setLayerText(QString name);

    QString layerTextFontName() const;
    void setLayerTextFontName(QString name);

    int layerTextFontSize() const;
    void setLayerTextFontSize(int size);

    QColor layerTextFontColor() const;
    void setLayerTextFontColor(QColor color);

    int layerTextAlignment() const;
    void setLayerTextAlignment(int align);

    QSize layerTextRenderSize() const;
    void setLayerTextRenderSize(QSize size);

    QVariantList layerShaderInputs() const;
    QString layerShaderDescription() const;
    QVariantMap layerShaderValues() const;
    // A list of numbers: one, or as many as a colour (4) or a point (2) has.
    Q_INVOKABLE void setLayerShaderInput(const QString &name, const QVariantList &value);
    Q_INVOKABLE void triggerLayerShaderEvent(const QString &name);
    Q_INVOKABLE void resetLayerShaderInputs();
    Q_INVOKABLE void restartLayerShader();
    Q_INVOKABLE void reloadLayerShader();
    // Another shader for the layer, with the parameters of its file.
    Q_INVOKABLE void setLayerShaderFile(const QString &file);
    Q_INVOKABLE void defaultLayerShaderSize();
    QSize layerShaderSize() const;
    void setLayerShaderSize(QSize size);
    double layerShaderSpeed() const;
    void setLayerShaderSpeed(double speed);
    bool layerShaderPaused() const;
    void setLayerShaderPaused(bool paused);
    bool layerShaderRestart() const;
    void setLayerShaderRestart(bool restart);
    bool layerShaderEffect() const;
    void setLayerShaderEffect(bool effect);
    bool layerShaderNeedsPicture() const;
    int layerShaderReduction() const;
    void setLayerShaderReduction(int reduction);
    bool layerShaderEffectShown() const { return m_shaderEffectShown; }
    QVariantMap layerShaderSoundLinks() const;
    // A band of -1 ends it.
    Q_INVOKABLE void setLayerShaderSoundLink(const QString &name, int band, double amount);
    // Empty while nothing in the shader follows the sound.
    QVariantList layerShaderSound() const { return m_shaderSound; }
    QString layerShaderSoundProblem() const { return m_shaderSoundProblem; }

    bool layerSupportsTextureDivision() const;
    bool layerQRCodeDetectionEnabled() const;
    void setLayerQRCodeDetectionEnabled(bool enabled);

    int layerTextureDivisionMode() const;
    void setLayerTextureDivisionMode(int mode);

    int layerDivisionGrid() const;
    void setLayerDivisionGrid(int grid);

    // Duplicate mode: number of copies of the complete texture.
    int layerDuplicateCount() const;
    void setLayerDuplicateCount(int count);
    // Duplicate mode: name of the selected duplicate (empty when none is selected). An empty
    // name gives it its number back.
    QString layerDuplicateName() const;
    void setLayerDuplicateName(const QString& name);

    // Merge layouts as "CxR" (e.g. "4x1"), and "Custom" for independent cells.
    QStringList layerDivisionMergeOptions() const;
    QString layerDivisionMerge() const;
    void setLayerDivisionMerge(const QString& merge);

    QStringList layerSubLayerNames() const;
    int layerSelectedSubLayer() const;
    void setLayerSelectedSubLayer(int index);

    int layerSubLayerCount() const;

    QRectF layerSelectedSubLayerRoi() const;

    // Get the BaseLayer* for the currently selected sublayer (nullptr if Original/index 0)
    BaseLayer* selectedSubLayerPtr() const;
    // The layer the visibility properties read and set (see layerVisibilityOfSubLayer).
    BaseLayer* visibilityTarget() const;

    bool layerFlipY() const;
    void setLayerFlipY(bool flip);

    bool layerUseNoSignalImage() const;
    void setLayerUseNoSignalImage(bool use);
    bool layerAudioMapping() const;
    void setLayerAudioMapping(bool enabled);
    bool layerSpatialAudio() const;
    void setLayerSpatialAudio(bool enabled);
    bool layerSupportsJackAudio() const;
    bool layerJackAudio() const;
    void setLayerJackAudio(bool enabled);

    QString layerOperation() const;
    void setLayerOperation(QString op);

    QString layerParameter() const;
    void setLayerParameter(QString param);

    QString layerRestUrl() const;
    QString layerTcpCommandId() const;
    void setLayerTcpCommandId(const QString &id);
    void setLayerRestUrl(QString url);

    QString layerWhepUrl() const;
    void setLayerWhepUrl(const QString &url);
    QString layerWhepAuthUsername() const;
    void setLayerWhepAuthUsername(const QString &username);
    QString layerWhepAuthPassword() const;
    void setLayerWhepAuthPassword(const QString &password);
    bool layerMasterRelay() const;
    void setLayerMasterRelay(bool enabled);
    int layerSyncDelay() const;
    void setLayerSyncDelay(int delayMs);

    int layerRestMethod() const;
    void setLayerRestMethod(int method);

    QString layerRestParameters() const;
    void setLayerRestParameters(QString params);

    bool layerRestIgnoreStatus() const;
    void setLayerRestIgnoreStatus(bool ignore);

    QString layerStreamKey() const;
    void setLayerStreamKey(QString key);

    // Live loader failure state of an mpv-based layer (stream/video), polled by the window
    // timer and emitted as layerErrorChanged() when it changes. Used by the LayerView error
    // overlay (e.g. a bad YouTube URL or a missing yt-dlp).
    bool layerHasError() const;
    QString layerError() const;
    QString layerSourceDescription() const;
    QString layerSourceIdentifier() const;
    QString layerSourceAudioIdentifier() const;

    QString layerFilePath() const;
    bool layerFileMissing() const;
    // Opens the file explorer with the layer's file selected, or the nearest folder that
    // exists when the file is missing.
    Q_INVOKABLE void showLayerFileInExplorer() const;

#ifdef DIRECTSHOW_SUPPORT
    QString layerDirectShowPresetKey() const;
    void setLayerDirectShowPresetKey(QString key);
#endif
#ifdef CAPTURE_SUPPORT
    QString layerCapturePresetKey() const;
    void setLayerCapturePresetKey(QString key);
    QString layerCaptureStatus() const;
#endif

    QString layerCaptureTargetNode() const;
    void setLayerCaptureTargetNode(QString role);

Q_SIGNALS:
    void layerChanged();
    void layerPositionChanged();
    void layerValueChanged();
    // Also covered by layerValueChanged; lets the 3D view follow the selected sublayer.
    void selectedSubLayerChanged();
    void layerNeedsSave();
    void viewChanged();
    void roiChanged();
    void audioTracksModelChanged();
    // Emitted by the window timer when the reported audio level changes.
    void layerAudioLevelChanged();
    // Emitted when the layer's audio-track availability changes (e.g. a live stream's
    // PMT arrives late and an audio track appears after FILE_LOADED). Drives the
    // LayerView audio controls so they show up as soon as audio exists.
    void layerHasAudioChanged();
    // Emitted by the window timer when the layer's loader failure state changes.
    void layerErrorChanged();
    void layerShaderChanged();
    void layerShaderValuesChanged();
    void layerShaderEffectShownChanged();
    void layerShaderSoundChanged();
    void layerSourceDescriptionChanged();
    // Emitted by the window timer when the layer's file or its existence changes.
    void layerFileStatusChanged();
#ifdef CAPTURE_SUPPORT
    void layerCaptureStatusChanged();
#endif
    void colorPickActiveChanged();
    void showPostEffectsChanged();
    void colorPicked(const QColor &color);
    // What happened to a key sent to a Web layer's page: used by the page, or not used and
    // triggered a C-Play shortcut (or nothing). Shown while interacting.
    void webKeyFeedback(const QString &text);
    // A key the page did not use is the shortcut of this C-Play action (its name, as for
    // app.action()). The QML Action of that name does the work, so the view triggers it.
    void webKeyShortcut(const QString &actionName);

private:
    // A key press the Web layer's page did not use: runs the C-Play action with that shortcut.
    void webKeyUnused(int key, int modifiers, bool autoRepeat);
    // The last key press sent to the page that has not come back unused yet (0 when none).
    int m_webKeyPending = 0;
    QString m_webKeyPendingName;
    quint64 m_webKeyPendingId = 0;

    struct SourceIdentifiers {
        QString input;
        QString audio;
        QString backend;
        bool placeholder = false;
    };
    SourceIdentifiers sourceIdentifiers() const;

    Q_INVOKABLE void handleWindowChanged(QQuickWindow *win);
    void releaseResources() override;
    // Shows layer (nullptr for none), keeping it alive while it is shown.
    void setCurrentLayer(std::shared_ptr<BaseLayer> layer, bool ownsLayer);
    // Before a placement property (what) of the layer, or of its selected sublayer, is changed:
    // makes the edit undoable (see SlidesModel::recordPlacementEdit).
    void recordPlacementEdit(const char *what, bool ofSubLayer = true);
    void editRoi(const glm::vec4 &roi);
    // Stops showing a slide layer that its slide removed.
    void releaseRemovedLayer();
    // Timer-driven: checks off the GUI thread whether layerFilePath() exists, as a file on an
    // offline network drive can block for seconds. Rechecked every few seconds.
    void refreshLayerFileStatus();
    void applyLayerFileCheck(const QString &path, bool exists);

    int m_layerIdx;
    std::shared_ptr<BaseLayer> m_layerRef;
    BaseLayer *m_layer; // m_layerRef.get()
    bool m_ownsLayer;
    // Slide owning the shown layer (not for owned layers), watched for its removal.
    QPointer<QAbstractItemModel> m_layerSlide;
    QMetaObject::Connection m_layerRemovedConnection;
    QMetaObject::Connection m_layerResetConnection;
    QPointer<QQuickWindow> m_connectedWindow;
    float m_lastEmittedAudioLevel = -1.f; // sentinel so the first timer tick always emits
    bool m_lastEmittedHasAudio = false;   // last reported audio-track availability (timer-polled)
    bool m_lastEmittedHasError = false;   // last reported loader failure state (timer-polled)
#ifdef CAPTURE_SUPPORT
    QString m_lastEmittedCaptureStatus;   // last reported Capture layer state (timer-polled)
#endif
    QString m_lastEmittedError;           // last reported loader error text (timer-polled)
    quint64 m_lastEmittedShaderRevision = 0; // Shader layer: last reported shader (timer-polled)
    void pollShaderSound(); // and whether it is shown as an effect
    bool m_shaderEffectShown = false;
    QVariantList m_shaderSound;
    QString m_shaderSoundProblem;
    QString m_lastEmittedSourceDescription;
    QString m_fileStatusPath;          // path the existence state below refers to
    bool m_layerFileMissing = false;
    bool m_fileCheckRunning = false;
    QElapsedTimer m_fileCheckClock;    // since the last check started
    bool m_audioLevelsEnabled = false; // desired meter state, re-applied to each new layer
    bool m_updatingLayer;
    bool m_colorPickActive = false;
    bool m_showPostEffects = true;
    LayerQtOpenGLObject *m_renderer;
    TracksModel* m_audioTracksModel;
    QTimer *m_timer;

    QPoint m_viewOffset;
    QSize m_viewSize;

    QPoint m_roiOffset;
    QSize m_roiSize;
    int m_selectedSubLayer = 0;

    // Selects the first duplicate in duplicate mode (only the duplicates render), otherwise
    // the layer itself.
    void resetSelectedSubLayer();

    // Re-aligns merged division cells after a grid parameter edit.
    void applyDivisionMerge();
};

#endif // LAYERQTITEM_H
