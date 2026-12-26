/*
 * SPDX-FileCopyrightText:
 * 2024-2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "layerqtitem.h"
#ifdef Q_OS_LINUX
#include <KIO/OpenFileManagerWindowJob>
#endif
#include "application.h"
#include "layersmodel.h"
#include "audiosettings.h"
#include "imagesettings.h"
#include "presentationsettings.h"
#include "gridsettings.h"
#include "subtitlesettings.h"
#include "slidesmodel.h"
#include "track.h"
#include <utils/fisheyecrop.h>
#include <utils/texturesubdivision.h>
#include <capture/nodecaptureinventory.h>
#ifdef SPOUT_SUPPORT
#include <layers/spoutlayer.h>
#include <utils/streampathresolver.h>
#endif

#ifdef PDF_SUPPORT
#include <layers/pdflayer.h>
#endif
#include <layers/textlayer.h>
#ifdef SHADER_LAYER
#include <audio/soundanalyser.h>
#include <layers/shaderlayer.h>
#endif
#ifdef WEB_LAYER
#include <layers/weblayer.h>
#endif
#include <layers/mpvlayer.h>
#include <layers/controllayer.h>
#include <layers/restlayer.h>
#include <layers/tcplayer.h>
#ifdef WEBRTC_LAYER
#include <webrtc/webrtclayer.h>
#endif
#include <layers/streamlayer.h>
#ifdef DIRECTSHOW_SUPPORT
#include <layers/directshowlayer.h>
#include <utils/directshowpathresolver.h>
#endif
#ifdef CAPTURE_SUPPORT
#include <capture/capturelayer.h>
#include <capture/capturepresets.h>
#endif
#include <layers/imagelayer.h>

#include <QOpenGLContext>
#include <QOpenGLFunctions_4_5_Core>
#include <QOpenGLVersionFunctionsFactory>
#include <QQuickGraphicsDevice>
#include <QTimer>
#include <QAction>
#include <QCoreApplication>
#include <QKeySequence>
#include <QPointer>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QProcess>
#include <QUrl>
#include <QtCore/QRunnable>
#include <QtQuick/qquickwindow.h>
#include <algorithm>
#include <array>
#include <thread>
#include <vector>

static void* get_proc_address_qopengl_v1(void* ctx, const char* name) {
    Q_UNUSED(ctx)

    QOpenGLContext* oglCtx = QOpenGLContext::currentContext();
    if (!oglCtx)
        return nullptr;

    return reinterpret_cast<void*>(oglCtx->getProcAddress(QByteArray(name)));
}

static void* get_proc_address_qopengl_v2(const char* name, void* ctx) {
    Q_UNUSED(ctx)

   QOpenGLContext* oglCtx = QOpenGLContext::currentContext();
    if (!oglCtx)
        return nullptr;

    return reinterpret_cast<void*>(oglCtx->getProcAddress(QByteArray(name)));
}

LayerQtItem::LayerQtItem()
    : m_layerIdx(-1), m_layer(nullptr), m_ownsLayer(false), m_updatingLayer(true), m_renderer(nullptr), m_audioTracksModel(new TracksModel(this)), m_timer(nullptr),
    m_viewOffset(0, 0), m_viewSize(0, 0), m_roiOffset(0, 0), m_roiSize(0, 0) {
    connect(this, &QQuickItem::windowChanged, this, &LayerQtItem::handleWindowChanged);
    connect(this, &LayerQtItem::layerChanged, this, &LayerQtItem::layerShaderChanged);
    connect(this, &LayerQtItem::layerValueChanged, this, &LayerQtItem::layerShaderValuesChanged);
}

LayerQtItem::~LayerQtItem() {
    delete m_timer;
    m_timer = nullptr;
    setCurrentLayer(nullptr, false);
}

void LayerQtItem::setCurrentLayer(std::shared_ptr<BaseLayer> layer, bool ownsLayer) {
    disconnect(m_layerRemovedConnection);
    disconnect(m_layerResetConnection);
    m_layerSlide = nullptr;
    m_layerRef = std::move(layer);
    m_layer = m_layerRef.get();
    m_ownsLayer = ownsLayer;
    m_audioTracksModel->setOwnedTracks({});
}

void LayerQtItem::releaseRemovedLayer() {
    auto *slide = qobject_cast<LayersModel *>(m_layerSlide.data());
    if (!m_layer || m_ownsLayer || (slide && slide->containsLayer(m_layer)))
        return;
    m_layer->setShouldUpdateFrame(false);
    setCurrentLayer(nullptr, false);
    m_layerIdx = -1;
    m_lastEmittedAudioLevel = -1.f;
    m_lastEmittedHasAudio = false;
    Q_EMIT layerChanged();
    Q_EMIT layerValueChanged();
}

int LayerQtItem::layerIdx() const{
    return m_layerIdx;
}

void LayerQtItem::setLayerIdx(int idx) {
    m_layerIdx = idx;

    std::shared_ptr<BaseLayer> nl;
    LayersModel *slide = nullptr;
    if (Application::isCreated() && m_layerIdx >= 0) {
        slide = Application::instance().slidesModel()->selectedSlide();
        if (slide)
            nl = slide->rowLayerShared(m_layerIdx);
    }

    if (nl == nullptr) {
        if(m_layer) {
            m_layer->setShouldUpdateFrame(false);
        }
        m_layerIdx = -1;
        setCurrentLayer(nullptr, false);
        m_lastEmittedAudioLevel = -1.f; // force a fresh audio level emit for the (empty) view
        m_lastEmittedHasAudio = false;  // force a fresh has-audio emit for the (empty) view
        Q_EMIT layerChanged();
        Q_EMIT layerValueChanged();
        return;
    }
    if (nl.get() != m_layer) {
        if (m_layer) {
            m_layer->setShouldUpdateFrame(false);
        }
        setCurrentLayer(nl, false);
        // A sub-layer selection belongs to the previous layer.
        resetSelectedSubLayer();
        // Removing the layer from its slide must not leave it alive (or playing) here.
        m_layerSlide = slide;
        m_layerRemovedConnection = connect(slide, &QAbstractItemModel::rowsRemoved, this,
                                           &LayerQtItem::releaseRemovedLayer, Qt::QueuedConnection);
        m_layerResetConnection = connect(slide, &QAbstractItemModel::modelReset, this,
                                         &LayerQtItem::releaseRemovedLayer, Qt::QueuedConnection);
        m_layer->setShouldPreLoad(true);
        m_layer->setAudioLevelsEnabled(m_audioLevelsEnabled); // re-apply the meter state to the new layer
        m_lastEmittedAudioLevel = -1.f; // force a fresh audio level emit for the new layer
        m_lastEmittedHasAudio = false;  // force a fresh has-audio emit (and track refresh) for the new layer
        // The renderer only reports a view change when the view geometry differs, so refresh
        // the texture size and ROI rectangle for the new layer here.
        Q_EMIT viewChanged();
        updateRoi();
        Q_EMIT layerChanged();
        Q_EMIT layerValueChanged();
        if (window()) {
            window()->update();
        }
    }
}

int LayerQtItem::layerStereoMode() const{
    if (m_layer)
        return m_layer->stereoMode();
    else
        return PresentationSettings::defaultStereoModeForLayers();
}

void LayerQtItem::setLayerStereoMode(int mode) {
    if (m_layer && m_layer->isEnabled()) {
        if (m_layer->stereoMode() != static_cast<uint8_t>(mode)) {
            Q_EMIT layerNeedsSave();
        }
        m_layer->setStereoMode(static_cast<uint8_t>(mode));
        Q_EMIT layerValueChanged();
    }
}

int LayerQtItem::layerEyeMode() const {
    if (m_layer)
        return m_layer->eyeMode();
    else
        return static_cast<int>(BaseLayer::EyeMode::Both);
}

void LayerQtItem::setLayerEyeMode(int mode) {
    if (m_layer && m_layer->isEnabled()) {
        if (m_layer->eyeMode() != static_cast<uint8_t>(mode)) {
            m_layer->setEyeMode(static_cast<uint8_t>(mode));
            Q_EMIT layerNeedsSave();
        }
        Q_EMIT layerValueChanged();
    }
}

int LayerQtItem::layerGridMode() const{
    BaseLayer* sub = selectedSubLayerPtr();
    if (sub)
        return sub->gridMode();
    if (m_layer)
        return m_layer->gridMode();
    else
        return PresentationSettings::defaultGridModeForLayers();
}

void LayerQtItem::setLayerGridMode(int mode) {
    BaseLayer* target = selectedSubLayerPtr();
    if (!target) target = m_layer;
    if (target && target->isEnabled()) {
        if (target->gridMode() != static_cast<uint8_t>(mode)) {
            recordPlacementEdit("gridMode");
            Q_EMIT layerNeedsSave();
        }
#ifdef SHADER_LAYER
        const int previousMode = target->gridMode();
#endif
        target->setGridMode(static_cast<uint8_t>(mode));
#ifdef SHADER_LAYER
        if (target->type() == BaseLayer::SHADER)
            static_cast<ShaderLayer *>(target)->gridModeChanged(previousMode);
#endif
        applyDivisionMerge();
        Q_EMIT layerValueChanged();
    }
}

BaseLayer* LayerQtItem::visibilityTarget() const {
    // Duplicates are faded from the layer list, so the visibility here is the layer's.
    if (layerVisibilityOfSubLayer())
        return selectedSubLayerPtr();
    return m_layer;
}

bool LayerQtItem::layerVisibilityOfSubLayer() const {
    return selectedSubLayerPtr() && m_layer->textureDivisionMode() != TextureSubdivision::Duplicate;
}

int LayerQtItem::layerVisibility() const{
    if (BaseLayer* target = visibilityTarget())
        return static_cast<int>(target->alpha() * 100.f);
    else
        return PresentationSettings::defaultLayerVisibility();
}

void LayerQtItem::setLayerVisibility(int value) {
    BaseLayer* target = visibilityTarget();
    if (target && target->isEnabled()) {
        target->setAlpha(static_cast<float>(value) * 0.01f);
        applyDivisionMerge();
        Q_EMIT layerValueChanged();
    }
}

int LayerQtItem::layerVisibilityMaximum() const {
    BaseLayer *target = visibilityTarget();
    return target ? target->visibilityMaximum() : 100;
}

bool LayerQtItem::layerVisibilityLocked() const {
    BaseLayer *target = visibilityTarget();
    return target && target->visibilityLocked();
}

void LayerQtItem::setLayerVisibilityLocked(bool locked) {
    BaseLayer *target = visibilityTarget();
    if (!target || !target->isEnabled() || target->visibilityLocked() == locked)
        return;
    target->setVisibilityMaximum(locked ? qRound(target->alpha() * 100.f) : -1);
    applyDivisionMerge();
    Q_EMIT layerNeedsSave();
    Q_EMIT layerValueChanged();
}

bool LayerQtItem::layerHasAudio() const {
    if (m_layer)
        return m_layer->hasAudio();
    else
        return false;
}

bool LayerQtItem::layerHasAudioLevels() const {
    if (m_layer)
        return m_layer->hasAudioLevels();
    else
        return false;
}

float LayerQtItem::layerAudioLevel() const {
    if (m_layer)
        return static_cast<float>(m_layer->audioLevel());
    else
        return 0.f;
}

bool LayerQtItem::layerAudioLevelsEnabled() const {
    return m_audioLevelsEnabled;
}

void LayerQtItem::setLayerAudioLevelsEnabled(bool enabled) {
    if (m_audioLevelsEnabled == enabled) {
        return;
    }
    m_audioLevelsEnabled = enabled;
    if (m_layer) {
        m_layer->setAudioLevelsEnabled(enabled);
    }
}

int LayerQtItem::layerAudioId() const {
    if (m_layer)
        return m_layer->audioId();
    else
        return -1;
}

void LayerQtItem::setLayerAudioId(int value) {
    if (m_layer && m_layer->isEnabled()) {
        if (m_layer->audioId() != value) {
            m_layer->setAudioId(value);
            Q_EMIT layerValueChanged();
        }
    }
}

int LayerQtItem::layerVolume() const {
    if (m_layer)
        return m_layer->volume();
    else
        return 0;
}

int LayerQtItem::layerCurrentVolume() const {
    // Shows the visibility's effect on this layer only, so the master and slide volume are left out.
    if (m_layer)
        return static_cast<int>(static_cast<float>(m_layer->volume()) * m_layer->alpha());
    else
        return 0;
}

int LayerQtItem::layerSlideVolume() const {
    // From the layer, as a referenced layer follows the slide that owns it.
    if (m_layer)
        return qRound(m_layer->slideVolumeScaling() * 100.f);
    else
        return 100;
}

void LayerQtItem::setLayerVolume(int value) {
    if (m_layer && m_layer->isEnabled()) {
        if (m_layer->volume() != value) {
            Q_EMIT layerNeedsSave();
        }
        m_layer->setVolume(value);
        // The stored level is the maximum; what plays still follows the visibility.
        m_layer->setVolume(m_layer->volumeAtAlpha(m_layer->alpha()), false);
        Q_EMIT layerValueChanged();
    }
}

bool LayerQtItem::layerPause() const {
    if (m_layer)
        return m_layer->pause();
    else
        return 0.0;
}

void LayerQtItem::setLayerPause(bool value) {
    if (m_layer && m_layer->isEnabled()) {
        m_layer->setPause(value);
        Q_EMIT layerPositionChanged();
    }
}

double LayerQtItem::layerPosition() const {
    if (m_layer)
        return m_layer->position();
    else
        return 0.0;
}

void LayerQtItem::setLayerPosition(double value) {
    if (m_layer && m_layer->isEnabled()) {
        m_layer->setPosition(value);
        Q_EMIT layerPositionChanged();
    }
}

double LayerQtItem::layerDuration() const {
    if (m_layer)
        return m_layer->duration();
    else
        return 0.0;
}

double LayerQtItem::layerRemaining() const {
    if (m_layer)
        return m_layer->remaining();
    else
        return 0.0;
}

int LayerQtItem::layerEofMode() const {
    if (m_layer && (m_layer->type() == BaseLayer::LayerType::VIDEO || m_layer->type() == BaseLayer::LayerType::AUDIO || m_layer->type() == BaseLayer::LayerType::YOUTUBE)) {
        return m_layer->eofMode();
    }
    return -1;
}

void LayerQtItem::setLayerEofMode(int value) {
    if (m_layer && m_layer->isEnabled() && (m_layer->type() == BaseLayer::LayerType::VIDEO || m_layer->type() == BaseLayer::LayerType::AUDIO || m_layer->type() == BaseLayer::LayerType::YOUTUBE)) {
        if (m_layer->eofMode() != value) {
            m_layer->setEOFMode(value);
            Q_EMIT layerNeedsSave();
        }
        Q_EMIT layerValueChanged();
    }
}

QString LayerQtItem::layerMpvOptions() const {
    if (m_layer && (m_layer->type() == BaseLayer::LayerType::VIDEO || m_layer->type() == BaseLayer::LayerType::AUDIO || m_layer->type() == BaseLayer::LayerType::STREAM || m_layer->type() == BaseLayer::LayerType::YOUTUBE)) {
        const MpvLayer* mpvLayer = static_cast<const MpvLayer*>(m_layer);
        return QString::fromStdString(mpvLayer->mpvOptionsName());
    }
    return QStringLiteral("");
}

void LayerQtItem::setLayerMpvOptions(QString value) {
    if (m_layer && m_layer->isEnabled() && (m_layer->type() == BaseLayer::LayerType::VIDEO || m_layer->type() == BaseLayer::LayerType::AUDIO || m_layer->type() == BaseLayer::LayerType::STREAM || m_layer->type() == BaseLayer::LayerType::YOUTUBE)) {
        MpvLayer* mpvLayer = static_cast<MpvLayer*>(m_layer);
        if (QString::fromStdString(mpvLayer->mpvOptionsName()) != value) {
            mpvLayer->setMpvOptionsName(value.toStdString());
            Q_EMIT layerNeedsSave();
        }
        Q_EMIT layerValueChanged();
    }
}

QString LayerQtItem::layerMpvOptionsSuffix() const {
    if (m_layer) {
        switch (m_layer->type()) {
        case BaseLayer::LayerType::VIDEO:
            return QStringLiteral("_video");
        case BaseLayer::LayerType::AUDIO:
            return QStringLiteral("_audio");
        case BaseLayer::LayerType::STREAM:
            return QStringLiteral("_stream");
        case BaseLayer::LayerType::YOUTUBE:
            return QStringLiteral("_youtube");
        default:
            break;
        }
    }
    return QStringLiteral("");
}

bool LayerQtItem::layerLoopTimeEnabled() const {
    if (m_layer && (m_layer->type() == BaseLayer::LayerType::VIDEO || m_layer->type() == BaseLayer::LayerType::AUDIO || m_layer->type() == BaseLayer::LayerType::YOUTUBE)) {
        return m_layer->loopTimeEnabled();
    }
    return false;
}

void LayerQtItem::setLayerLoopTimeEnabled(bool value) {
    if (m_layer && m_layer->isEnabled() && (m_layer->type() == BaseLayer::LayerType::VIDEO || m_layer->type() == BaseLayer::LayerType::AUDIO || m_layer->type() == BaseLayer::LayerType::YOUTUBE)) {
        if (m_layer->loopTimeEnabled() != value) {
            m_layer->setLoopTime(m_layer->loopTimeA(), m_layer->loopTimeB(), value);
            Q_EMIT layerNeedsSave();
        }
        Q_EMIT layerValueChanged();
    }
}

double LayerQtItem::layerLoopTimeA() const {
    if (m_layer && (m_layer->type() == BaseLayer::LayerType::VIDEO || m_layer->type() == BaseLayer::LayerType::AUDIO || m_layer->type() == BaseLayer::LayerType::YOUTUBE)) {
        return m_layer->loopTimeA();
    }
    return 0.0;
}

void LayerQtItem::setLayerLoopTimeA(double value) {
    if (m_layer && m_layer->isEnabled() && (m_layer->type() == BaseLayer::LayerType::VIDEO || m_layer->type() == BaseLayer::LayerType::AUDIO || m_layer->type() == BaseLayer::LayerType::YOUTUBE)) {
        if (m_layer->loopTimeA() != value) {
            m_layer->setLoopTime(value, m_layer->loopTimeB(), m_layer->loopTimeEnabled());
            Q_EMIT layerNeedsSave();
        }
        Q_EMIT layerValueChanged();
    }
}

double LayerQtItem::layerLoopTimeB() const {
    if (m_layer && (m_layer->type() == BaseLayer::LayerType::VIDEO || m_layer->type() == BaseLayer::LayerType::AUDIO || m_layer->type() == BaseLayer::LayerType::YOUTUBE)) {
        return m_layer->loopTimeB();
    }
    return 0.0;
}

void LayerQtItem::setLayerLoopTimeB(double value) {
    if (m_layer && m_layer->isEnabled() && (m_layer->type() == BaseLayer::LayerType::VIDEO || m_layer->type() == BaseLayer::LayerType::AUDIO || m_layer->type() == BaseLayer::LayerType::YOUTUBE)) {
        if (m_layer->loopTimeB() != value) {
            m_layer->setLoopTime(m_layer->loopTimeA(), value, m_layer->loopTimeEnabled());
            Q_EMIT layerNeedsSave();
        }
        Q_EMIT layerValueChanged();
    }
}

int LayerQtItem::layerPage() const {
#ifdef PDF_SUPPORT
    if (m_layer && m_layer->type() == BaseLayer::PDF) {
        PdfLayer* pdfLayer = static_cast<PdfLayer*>(m_layer);
        return pdfLayer->page();
    }
    else
        return -1;
#else
    return -1;
#endif
}

void LayerQtItem::setLayerPage(int value) {
#ifdef PDF_SUPPORT
    if (m_layer && m_layer->isEnabled() && m_layer->type() == BaseLayer::PDF) {
        PdfLayer* pdfLayer = static_cast<PdfLayer*>(m_layer);
        if (pdfLayer->page() != value) {
            Q_EMIT layerNeedsSave();
        }
        pdfLayer->setPage(value);
        Q_EMIT layerValueChanged();
    }
#endif
}

int LayerQtItem::layerNumPages() const {
#ifdef PDF_SUPPORT
    if (m_layer && m_layer->type() == BaseLayer::PDF) {
        PdfLayer* pdfLayer = static_cast<PdfLayer*>(m_layer);
        return pdfLayer->numPages();
    }
    else
        return -1;
#else
    return -1;
#endif
}

double LayerQtItem::layerRotatePitch() const {
    BaseLayer* sub = selectedSubLayerPtr();
    if (sub)
        return sub->rotate().x;
    if (m_layer)
        return m_layer->rotate().x;
    else
        return 0.0;
}

void LayerQtItem::setLayerRotatePitch(double x) {
    BaseLayer* target = selectedSubLayerPtr();
    if (!target) target = m_layer;
    if (target && target->isEnabled()) {
        glm::vec3 rot = target->rotate();
        if (!qFuzzyCompare((double)rot.x, x)) {
            recordPlacementEdit("pitch");
            Q_EMIT layerNeedsSave();
        }
        rot.x = x;
        target->setRotate(rot);
        applyDivisionMerge();
        Q_EMIT layerValueChanged();
    }
}

double LayerQtItem::layerRotateYaw() const {
    BaseLayer* sub = selectedSubLayerPtr();
    if (sub)
        return sub->rotate().y;
    if (m_layer)
        return m_layer->rotate().y;
    else
        return 0.0;
}

void LayerQtItem::setLayerRotateYaw(double y)
{
    BaseLayer* target = selectedSubLayerPtr();
    if (!target) target = m_layer;
    if (target && target->isEnabled()) {
        glm::vec3 rot = target->rotate();
        if (!qFuzzyCompare((double)rot.y, y)) {
            recordPlacementEdit("yaw");
            Q_EMIT layerNeedsSave();
        }
        rot.y = y;
        target->setRotate(rot);
        applyDivisionMerge();
        Q_EMIT layerValueChanged();
    }
}

double LayerQtItem::layerRotateRoll() const {
    BaseLayer* sub = selectedSubLayerPtr();
    if (sub)
        return sub->rotate().z;
    if (m_layer)
        return m_layer->rotate().z;
    else
        return 0.0;
}

void LayerQtItem::setLayerRotateRoll(double z) {
    BaseLayer* target = selectedSubLayerPtr();
    if (!target) target = m_layer;
    if (target && target->isEnabled()) {
        glm::vec3 rot = target->rotate();
        if (!qFuzzyCompare((double)rot.z, z)) {
            recordPlacementEdit("rotateRoll");
            Q_EMIT layerNeedsSave();
        }
        rot.z = z;
        target->setRotate(rot);
        applyDivisionMerge();
        Q_EMIT layerValueChanged();
    }
}

QVariantMap LayerQtItem::layerFisheyeCrop() const {
    const BaseLayer *src = selectedSubLayerPtr();
    if (!src) src = m_layer;
    return FisheyeCropUtils::toMap(src ? src->fisheyeCrop() : BaseLayer::FisheyeCrop());
}

void LayerQtItem::setLayerFisheyeCrop(const QVariantMap &m) {
    BaseLayer* target = selectedSubLayerPtr();
    if (!target) target = m_layer;
    if (!target || !target->isEnabled())
        return;
    BaseLayer::FisheyeCrop c = target->fisheyeCrop();
    if (!FisheyeCropUtils::applyMap(m, c))
        return;
    if (FisheyeCropUtils::equal(c, target->fisheyeCrop()))
        return;
    recordPlacementEdit("fisheyeCrop");
    target->setFisheyeCrop(c);
    Q_EMIT layerNeedsSave();
    applyDivisionMerge();
    Q_EMIT layerValueChanged();
}

void LayerQtItem::setLayerFisheyeCropValue(const QString &key, const QVariant &value) {
    setLayerFisheyeCrop({ { key, value } });
}

QVariantList LayerQtItem::fisheyeWindowsInSgctConfig(const QUrl &file) const {
    return FisheyeCropUtils::windowsInSgctConfig(file.isLocalFile() ? file.toLocalFile() : file.toString());
}

double LayerQtItem::layerPlaneWidth() const {
    BaseLayer* sub = selectedSubLayerPtr();
    if (sub)
        return sub->planeWidth();
    if (m_layer)
        return m_layer->planeWidth();
    else
        return 0.0;
}

void LayerQtItem::setLayerPlaneWidth(double pW) {
    BaseLayer* target = selectedSubLayerPtr();
    if (!target) target = m_layer;
    if (target && target->isEnabled()) {
        if (target->planeWidth() != pW) {
            recordPlacementEdit("width");
            Q_EMIT layerNeedsSave();
        }
        target->setPlaneWidth(pW);
        applyDivisionMerge();
        Q_EMIT layerValueChanged();
    }
}

double LayerQtItem::layerPlaneHeight() const {
    BaseLayer* sub = selectedSubLayerPtr();
    if (sub)
        return sub->planeHeight();
    if (m_layer)
        return m_layer->planeHeight();
    else
        return 0.0;
}

void LayerQtItem::setLayerPlaneHeight(double pH) {
    BaseLayer* target = selectedSubLayerPtr();
    if (!target) target = m_layer;
    if (target && target->isEnabled()) {
        if (target->planeHeight() != pH) {
            recordPlacementEdit("height");
            Q_EMIT layerNeedsSave();
        }
        target->setPlaneHeight(pH);
        applyDivisionMerge();
        Q_EMIT layerValueChanged();
    }
}

int LayerQtItem::layerPlaneAspectRatio() const {
    BaseLayer* sub = selectedSubLayerPtr();
    if (sub)
        return sub->planeAspectRatio();
    if (m_layer)
        return m_layer->planeAspectRatio();
    else
        return 0.0;
}

void LayerQtItem::setLayerPlaneAspectRatio(int parc) {
    BaseLayer* target = selectedSubLayerPtr();
    if (!target) target = m_layer;
    if (target && target->isEnabled()) {
        if (target->planeAspectRatio() != static_cast<uint8_t>(parc)) {
            recordPlacementEdit("aspectRatio");
            Q_EMIT layerNeedsSave();
        }
        target->setPlaneAspectRatio(static_cast<uint8_t>(parc));
        applyDivisionMerge();
        Q_EMIT layerValueChanged();
    }
}

double LayerQtItem::layerPlaneAzimuth() const {
    BaseLayer* sub = selectedSubLayerPtr();
    if (sub)
        return sub->planeAzimuth();
    if (m_layer)
        return m_layer->planeAzimuth();
    else
        return 0.0;
}

void LayerQtItem::setLayerPlaneAzimuth(double pA) {
    BaseLayer* target = selectedSubLayerPtr();
    if (!target) target = m_layer;
    if (target && target->isEnabled()) {
        if (target->planeAzimuth() != pA) {
            recordPlacementEdit("azimuth");
            Q_EMIT layerNeedsSave();
        }
        target->setPlaneAzimuth(pA);
        applyDivisionMerge();
        Q_EMIT layerValueChanged();
    }
}

double LayerQtItem::layerPlaneElevation() const {
    BaseLayer* sub = selectedSubLayerPtr();
    if (sub)
        return sub->planeElevation();
    if (m_layer)
        return m_layer->planeElevation();
    else
        return GridSettings::plane_Elevation_Degrees();
}

void LayerQtItem::setLayerPlaneElevation(double pE) {
    BaseLayer* target = selectedSubLayerPtr();
    if (!target) target = m_layer;
    if (target && target->isEnabled()) {
        if (target->planeElevation() != pE) {
            recordPlacementEdit("elevation");
            Q_EMIT layerNeedsSave();
        }
        target->setPlaneElevation(pE);
        applyDivisionMerge();
        Q_EMIT layerValueChanged();
    }
}

double LayerQtItem::layerPlaneRoll() const {
    BaseLayer* sub = selectedSubLayerPtr();
    if (sub)
        return sub->planeRoll();
    if (m_layer)
        return m_layer->planeRoll();
    else
        return 0.0;
}

void LayerQtItem::setLayerPlaneRoll(double pR) {
    BaseLayer* target = selectedSubLayerPtr();
    if (!target) target = m_layer;
    if (target && target->isEnabled()) {
        if (target->planeRoll() != pR) {
            recordPlacementEdit("roll");
            Q_EMIT layerNeedsSave();
        }
        target->setPlaneRoll(pR);
        applyDivisionMerge();
        Q_EMIT layerValueChanged();
    }
}

double LayerQtItem::layerPlaneDistance() const {
    BaseLayer* sub = selectedSubLayerPtr();
    if (sub)
        return sub->planeDistance();
    if (m_layer)
        return m_layer->planeDistance();
    else
        return GridSettings::plane_Distance_CM();
}

void LayerQtItem::setLayerPlaneDistance(double pD) {
    BaseLayer* target = selectedSubLayerPtr();
    if (!target) target = m_layer;
    if (target && target->isEnabled()) {
        if (target->planeDistance() != pD) {
            recordPlacementEdit("distance");
            Q_EMIT layerNeedsSave();
        }
        target->setPlaneDistance(pD);
        applyDivisionMerge();
        Q_EMIT layerValueChanged();
    }
}

bool LayerQtItem::layerPlaneCircular() const {
    BaseLayer* target = selectedSubLayerPtr();
    if (!target) target = m_layer;
    return target ? target->planeCircular() : false;
}
void LayerQtItem::setLayerPlaneCircular(bool value) {
    BaseLayer* target = selectedSubLayerPtr();
    if (!target) target = m_layer;
    if (target && target->isEnabled() && target->planeCircular() != value) {
        recordPlacementEdit("circular");
        target->setPlaneCircular(value);
        Q_EMIT layerNeedsSave();
        applyDivisionMerge();
        Q_EMIT layerValueChanged();
    }
}

double LayerQtItem::layerPlaneCentreDegrees() const {
    BaseLayer* target = selectedSubLayerPtr();
    if (!target) target = m_layer;
    return target ? target->planeCentreDegrees() : 180.0;
}
void LayerQtItem::setLayerPlaneCentreDegrees(double value) {
    BaseLayer* target = selectedSubLayerPtr();
    if (!target) target = m_layer;
    if (target && target->isEnabled() && target->planeCentreDegrees() != value) {
        recordPlacementEdit("centreDegrees");
        target->setPlaneCentreDegrees(value);
        Q_EMIT layerNeedsSave();
        applyDivisionMerge();
        Q_EMIT layerValueChanged();
    }
}

double LayerQtItem::layerPlaneWidthDegrees() const {
    BaseLayer* target = selectedSubLayerPtr();
    if (!target) target = m_layer;
    return target ? target->planeWidthDegrees() : 20.0;
}
void LayerQtItem::setLayerPlaneWidthDegrees(double value) {
    BaseLayer* target = selectedSubLayerPtr();
    if (!target) target = m_layer;
    if (target && target->isEnabled() && target->planeWidthDegrees() != value) {
        recordPlacementEdit("widthDegrees");
        target->setPlaneWidthDegrees(value);
        Q_EMIT layerNeedsSave();
        applyDivisionMerge();
        Q_EMIT layerValueChanged();
    }
}

double LayerQtItem::layerPlaneHorizontal() const {
    BaseLayer* sub = selectedSubLayerPtr();
    if (sub)
        return sub->planeHorizontal();
    if (m_layer)
        return m_layer->planeHorizontal();
    else
        return 0.0;
}

void LayerQtItem::setLayerPlaneHorizontal(double pH) {
    BaseLayer* target = selectedSubLayerPtr();
    if (!target) target = m_layer;
    if (target && target->isEnabled()) {
        if (target->planeHorizontal() != pH) {
            recordPlacementEdit("horizontal");
            Q_EMIT layerNeedsSave();
        }
        target->setPlaneHorizontal(pH);
        applyDivisionMerge();
        Q_EMIT layerValueChanged();
    }
}

double LayerQtItem::layerPlaneVertical() const {
    BaseLayer* sub = selectedSubLayerPtr();
    if (sub)
        return sub->planeVertical();
    if (m_layer)
        return m_layer->planeVertical();
    else
        return 0.0;
}

void LayerQtItem::setLayerPlaneVertical(double pV) {
    BaseLayer* target = selectedSubLayerPtr();
    if (!target) target = m_layer;
    if (target && target->isEnabled()) {
        if (target->planeVertical() != pV) {
            recordPlacementEdit("vertical");
            Q_EMIT layerNeedsSave();
        }
        target->setPlaneVertical(pV);
        applyDivisionMerge();
        Q_EMIT layerValueChanged();
    }
}

bool LayerQtItem::layerRoiEnabled() {
    if (m_layer)
        return m_layer->roiEnabled();
    else
        return false;
}

void LayerQtItem::setLayerRoiEnabled(bool value) {
    if (m_layer && m_layer->isEnabled()) {
        if (m_layer->roiEnabled() != value) {
            recordPlacementEdit("roiEnabled", false);
            Q_EMIT layerNeedsSave();
        }
        m_layer->setRoiEnabled(value);
        Q_EMIT layerValueChanged();
        if (value)
            updateRoi();
    }
}

QString LayerQtItem::layerTypeName() {
    if (m_layer)
        return QString::fromStdString(m_layer->typeName());
    else
        return QStringLiteral("");
}

QString LayerQtItem::layerTitle() {
    if (m_layer)
        return QString::fromStdString(m_layer->title());
    else
        return QStringLiteral("");
}

void LayerQtItem::setLayerTitle(QString value) {
    if (m_layer && m_layer->isEnabled()) {
        if (QString::fromStdString(m_layer->title()) != value) {
            m_layer->setTitle(value.toStdString());
            Q_EMIT layerValueChanged();
        }
    }
}

QSize LayerQtItem::textureSize() {
    if (m_layer) {
        return QSize(static_cast<int>(m_layer->width()), static_cast<int>(m_layer->height()));
    }
    else {
        return m_viewSize;
    }
}

QPoint LayerQtItem::viewOffset() {
    return m_viewOffset;
}

void LayerQtItem::setViewOffset(QPoint p) {
    m_viewOffset = p;
    Q_EMIT viewChanged();
}

QSize LayerQtItem::viewSize() {
    return m_viewSize;
}

void LayerQtItem::setViewSize(QSize s) {
    m_viewSize = s;
    Q_EMIT viewChanged();
}

QPoint LayerQtItem::roiOffset() {
    return m_roiOffset;
}

void LayerQtItem::recordPlacementEdit(const char *what, bool ofSubLayer) {
    if (m_layerRef && !m_ownsLayer)
        Application::instance().slidesModel()->recordPlacementEdit(m_layerRef, ofSubLayer && selectedSubLayerPtr() ? m_selectedSubLayer : 0, what);
}

void LayerQtItem::editRoi(const glm::vec4 &roi) {
    if (m_layer->roi() != roi) {
        recordPlacementEdit("roi", false);
        m_layer->setRoi(roi);
        Q_EMIT layerNeedsSave();
    }
    updateRoi();
}

void LayerQtItem::setRoiOffset(QPoint p) {
    if (m_layer && m_layer->isEnabled()) {
        glm::vec4 currentRoi = m_layer->roi();
        currentRoi.x = glm::max(static_cast<float>(p.x() - m_viewOffset.x()) / static_cast<float>(m_viewSize.width()), 0.f);
        
        //UI uses Top-Left coordinate system, while we want to store in Bottom-Left
        float yFromTop = glm::max(static_cast<float>(p.y() - m_viewOffset.y()) / static_cast<float>(m_viewSize.height()), 0.f);
        currentRoi.y = 1.f - currentRoi.w - yFromTop;
        //currentRoi.y = glm::max(static_cast<float>(p.y() - m_viewOffset.y()) / static_cast<float>(m_viewSize.height()), 0.f);

        editRoi(currentRoi);
    }
}

QSize LayerQtItem::roiSize() {
    return m_roiSize;
}

void LayerQtItem::setRoiSize(QSize s) {
    if (m_layer && m_layer->isEnabled()) {
        glm::vec4 currentRoi = m_layer->roi();
        //UI uses Top-Left coordinate system, while we store in Bottom-Left
        float yFromTop = 1.f - currentRoi.w - currentRoi.y;
        currentRoi.z = glm::min(static_cast<float>(s.width()) / static_cast<float>(m_viewSize.width()), 1.f - currentRoi.x);
        currentRoi.w = glm::min(static_cast<float>(s.height()) / static_cast<float>(m_viewSize.height()), 1.f - yFromTop);
        editRoi(currentRoi);
    }
}

void LayerQtItem::setRoi(QPoint offset, QSize size) {
    if (m_layer && m_layer->isEnabled()) {
        glm::vec4 currentRoi = m_layer->roi();
        currentRoi.x = glm::max(static_cast<float>(offset.x() - m_viewOffset.x()) / static_cast<float>(m_viewSize.width()), 0.f);
        //UI uses Top-Left coordinate system, while we want to store in Bottom-Left
        float yFromTop = glm::max(static_cast<float>(offset.y() - m_viewOffset.y()) / static_cast<float>(m_viewSize.height()), 0.f);
        currentRoi.z = glm::min(static_cast<float>(size.width()) / static_cast<float>(m_viewSize.width()), 1.f - currentRoi.x);
        currentRoi.w = glm::min(static_cast<float>(size.height()) / static_cast<float>(m_viewSize.height()), 1.f - yFromTop);
        currentRoi.y = 1.f - currentRoi.w - yFromTop;
        editRoi(currentRoi);
    }
}

void LayerQtItem::dragLeft(double Xdiff) {
    setRoi(m_roiOffset + QPoint(Xdiff, 0), m_roiSize + QSize(-Xdiff, 0));
}

void LayerQtItem::dragRight(double Xdiff) {
    setRoi(m_roiOffset, m_roiSize + QSize(Xdiff, 0));
}

void LayerQtItem::dragTop(double Ydiff) {
    setRoi(m_roiOffset + QPoint(0, Ydiff), m_roiSize + QSize(0, -Ydiff));
}

void LayerQtItem::dragBottom(double Ydiff) {
    setRoi(m_roiOffset, m_roiSize + QSize(0, Ydiff));
}

QPoint LayerQtItem::roiTexOffset() {
    if (m_layer) {
        QPoint realRoiOffset;
        realRoiOffset.setX(static_cast<int>(m_layer->roi().x * m_layer->width()));
        realRoiOffset.setY(static_cast<int>(m_layer->roi().y * m_layer->height()));
        return realRoiOffset;
    }
    else {
        return m_roiOffset;
    }
}

void LayerQtItem::setRoiTexOffset(QPoint p) {
    if (m_layer && m_layer->isEnabled()) {
        glm::vec4 currentRoi = m_layer->roi();
        currentRoi.x = glm::max(static_cast<float>(p.x()) / static_cast<float>(m_layer->width()), 0.f);
        //This value should already be Bottom-Left
        currentRoi.y = glm::max(static_cast<float>(p.y()) / static_cast<float>(m_layer->height()), 0.f);
        editRoi(currentRoi);
    }
}

QSize LayerQtItem::roiTexSize() {
    if (m_layer) {
        QSize realRoiSize;
        realRoiSize.setWidth(static_cast<int>(m_layer->roi().z * m_layer->width()));
        realRoiSize.setHeight(static_cast<int>(m_layer->roi().w * m_layer->height()));
        return realRoiSize;
    }
    else {
        return m_roiSize;
    }
}

void LayerQtItem::setRoiTexSize(QSize s) {
    if (m_layer && m_layer->isEnabled()) {
        glm::vec4 currentRoi = m_layer->roi();
        currentRoi.z = glm::min(static_cast<float>(s.width()) / static_cast<float>(m_layer->width()), 1.f);
        currentRoi.w = glm::min(static_cast<float>(s.height()) / static_cast<float>(m_layer->height()), 1.f);
        editRoi(currentRoi);
    }
}

void LayerQtItem::refreshValues() {
    Q_EMIT layerValueChanged();
}

void LayerQtItem::updateView() {
    if (m_renderer) {
        m_viewOffset = m_renderer->viewOffset() / window()->devicePixelRatio();
        m_viewSize = m_renderer->viewSize() / window()->devicePixelRatio();
        // Emit before updateRoi so the ROI spin box ranges (textureSize) are current when their values update
        Q_EMIT viewChanged();
        updateRoi();
    }
}

void LayerQtItem::updateRoi() {
    if (m_layer) {
        glm::vec4 currentRoi = m_layer->roi();
        m_roiOffset.setX((static_cast<int>(currentRoi.x * static_cast<float>(m_viewSize.width()))) + m_viewOffset.x());

        //UI uses Top-Left coordinate system, while we store in Bottom-Left
        float yFromTop = 1.f - currentRoi.w - currentRoi.y;
        m_roiOffset.setY((static_cast<int>(yFromTop * static_cast<float>(m_viewSize.height()))) + m_viewOffset.y());
        //m_roiOffset.setY((static_cast<int>(currentRoi.y * static_cast<float>(m_viewSize.height()))) + m_viewOffset.y());

        m_roiSize.setWidth(static_cast<int>(currentRoi.z * static_cast<float>(m_viewSize.width())));
        m_roiSize.setHeight(static_cast<int>(currentRoi.w * static_cast<float>(m_viewSize.height())));
        Q_EMIT roiChanged();
    }
}

void LayerQtItem::updateEnabled(bool value) {
    m_updatingLayer = value;
}

TracksModel* LayerQtItem::audioTracksModel() const {
    return m_audioTracksModel;
}

bool LayerQtItem::layerNdiAvailable() const {
    return BaseLayer::ndiOutputSupported();
}

bool LayerQtItem::layerNdiOutputEnabled() const {
    if (m_layer) {
        return m_layer->ndiOutputEnabled();
    }
    return false;
}

void LayerQtItem::setLayerNdiOutputEnabled(bool enabled) {
    if (m_layer && m_layer->ndiOutputEnabled() != enabled) {
        m_layer->setNdiOutputEnabled(enabled);
        Q_EMIT layerValueChanged();
        Q_EMIT layerNeedsSave();
    }
}

bool LayerQtItem::layerExistOnMasterOnly() const {
    return m_layer && m_layer->existOnMasterOnly();
}

void LayerQtItem::setLayerExistOnMasterOnly(bool value) {
    if (m_layer && m_layer->existOnMasterOnly() != value) {
        m_layer->setExistOnMasterOnly(value);
        Q_EMIT layerValueChanged();
        Q_EMIT layerNeedsSave();
    }
}

bool LayerQtItem::layerSupportsReceiveOnNodesOnly() const {
    return m_layer && BaseLayer::supportsReceiveOnNodesOnly(m_layer->type());
}

bool LayerQtItem::layerReceiveOnNodesOnly() const {
    return m_layer && m_layer->receiveOnNodesOnly();
}

void LayerQtItem::setLayerReceiveOnNodesOnly(bool enabled) {
    if (m_layer && m_layer->isEnabled() && m_layer->receiveOnNodesOnly() != enabled) {
        m_layer->setReceiveOnNodesOnly(enabled);
        Q_EMIT layerValueChanged();
        Q_EMIT layerNeedsSave();
    }
}

bool LayerQtItem::layerSupportsAudioToMaster() const {
    return m_layer && BaseLayer::supportsAudioToMaster(m_layer->type());
}

bool LayerQtItem::layerAudioToMaster() const {
    return m_layer && m_layer->audioToMaster();
}

void LayerQtItem::setLayerAudioToMaster(bool enabled) {
    if (m_layer && m_layer->isEnabled() && m_layer->audioToMaster() != enabled) {
        m_layer->setAudioToMaster(enabled);
        Q_EMIT layerValueChanged();
        Q_EMIT layerNeedsSave();
    }
}

QString LayerQtItem::layerAudioToMasterStatus() const {
    return m_layer ? QString::fromStdString(m_layer->audioToMasterStatus()) : QString();
}

QString LayerQtItem::layerNdiSenderName() const {
    if (m_layer) {
        return QString::fromStdString(m_layer->ndiSenderName());
    }
    return QStringLiteral("");
}

bool LayerQtItem::layerNdiSending() const {
    return m_layer && m_layer->ndiOutputIsSending();
}

bool LayerQtItem::layerNodeStreamAvailable() const {
    return BaseLayer::nodeStreamOutputSupported();
}

bool LayerQtItem::layerNodeStreamOutputEnabled() const {
    return m_layer && m_layer->nodeStreamOutputEnabled();
}

void LayerQtItem::setLayerNodeStreamOutputEnabled(bool enabled) {
    if (m_layer && m_layer->nodeStreamOutputEnabled() != enabled) {
        m_layer->setNodeStreamOutputEnabled(enabled);
        Q_EMIT layerValueChanged();
        Q_EMIT layerNeedsSave();
    }
}

int LayerQtItem::layerNodeStreamFormat() const {
    return m_layer ? m_layer->nodeStreamFormat() : 0;
}

void LayerQtItem::setLayerNodeStreamFormat(int format) {
    if (m_layer && m_layer->nodeStreamFormat() != format) {
        m_layer->setNodeStreamFormat(format);
        Q_EMIT layerValueChanged();
        Q_EMIT layerNeedsSave();
    }
}

int LayerQtItem::layerNodeStreamSyncMode() const {
    return m_layer ? m_layer->nodeStreamSyncMode() : 0;
}

void LayerQtItem::setLayerNodeStreamSyncMode(int mode) {
    if (m_layer && m_layer->nodeStreamSyncMode() != mode) {
        m_layer->setNodeStreamSyncMode(mode);
        Q_EMIT layerValueChanged();
        Q_EMIT layerNeedsSave();
    }
}

QString LayerQtItem::layerNodeStreamGroup() const {
    return m_layer ? QString::fromStdString(m_layer->nodeStreamGroup()) : QString();
}

void LayerQtItem::setLayerNodeStreamGroup(const QString &group) {
    const std::string value = group.trimmed().toStdString();
    if (m_layer && m_layer->nodeStreamGroup() != value) {
        m_layer->setNodeStreamGroup(value);
        Q_EMIT layerValueChanged();
        Q_EMIT layerNeedsSave();
    }
}

int LayerQtItem::layerNodeStreamPort() const {
    return m_layer ? m_layer->nodeStreamPort() : 0;
}

void LayerQtItem::setLayerNodeStreamPort(int port) {
    if (m_layer && m_layer->nodeStreamPort() != port) {
        m_layer->setNodeStreamPort(port);
        Q_EMIT layerValueChanged();
        Q_EMIT layerNeedsSave();
    }
}

int LayerQtItem::layerNodeStreamMaxFps() const {
    return m_layer ? m_layer->nodeStreamMaxFps() : 0;
}

void LayerQtItem::setLayerNodeStreamMaxFps(int fps) {
    if (m_layer && m_layer->nodeStreamMaxFps() != fps) {
        m_layer->setNodeStreamMaxFps(fps);
        Q_EMIT layerValueChanged();
        Q_EMIT layerNeedsSave();
    }
}

QString LayerQtItem::layerNodeStreamAddress() const {
    if (!m_layer)
        return QString();
    return QStringLiteral("%1:%2").arg(QString::fromStdString(m_layer->nodeStreamEffectiveGroup())).arg(m_layer->nodeStreamEffectivePort());
}

bool LayerQtItem::layerNodeStreamSending() const {
    return m_layer && m_layer->nodeStreamOutputIsSending();
}

bool LayerQtItem::layerNodeStreamUseNdi() const {
    if (!m_layer)
        return false;
    if (m_layer->nodeStreamOutputEnabled())
        return m_layer->nodeStreamUseNdiEffective();
    // While not streaming, show the mode that would be used when streaming starts.
    const int overrideValue = m_layer->nodeStreamUseNdi();
    return overrideValue >= 0 ? overrideValue == 1 : BaseLayer::nodeStreamPreferNdi();
}

void LayerQtItem::setLayerNodeStreamUseNdi(bool useNdi) {
    if (!m_layer)
        return;
    // Selecting the same mode as the global preference clears the override again,
    // so the layer follows the global setting from then on.
    const bool global = BaseLayer::nodeStreamPreferNdi();
    const int value = useNdi == global ? -1 : (useNdi ? 1 : 0);
    if (m_layer->nodeStreamUseNdi() != value) {
        m_layer->setNodeStreamUseNdi(value);
        Q_EMIT layerValueChanged();
        Q_EMIT layerNeedsSave();
    }
}

bool LayerQtItem::layerNodeStreamNdiOverridden() const {
    return m_layer && m_layer->nodeStreamUseNdi() >= 0;
}

QString LayerQtItem::layerNodeStreamNdiName() const {
    if (!m_layer)
        return QString();
    return QString::fromStdString(m_layer->nodeStreamNdiSenderName());
}

void LayerQtItem::loadTracks() {
    if (m_layer) {
        m_audioTracksModel->setOwnedTracks(m_layer->audioTracks());
    }
    else {
        m_audioTracksModel->setTracks(nullptr);
    }

    Q_EMIT audioTracksModelChanged();
}

namespace {
#ifdef WEB_LAYER
WebLayer *asWebLayer(BaseLayer *layer) {
    if (layer && layer->type() == BaseLayer::WEB)
        return static_cast<WebLayer *>(layer);
    return nullptr;
}
#endif
#ifdef SHADER_LAYER
ShaderLayer *asShaderLayer(BaseLayer *layer) {
    if (layer && layer->type() == BaseLayer::SHADER)
        return static_cast<ShaderLayer *>(layer);
    return nullptr;
}
#endif
} // namespace

int LayerQtItem::layerWebWidth() const {
#ifdef WEB_LAYER
    if (WebLayer *web = asWebLayer(m_layer))
        return web->pageWidth();
#endif
    return 0;
}

void LayerQtItem::setLayerWebWidth(int width) {
#ifdef WEB_LAYER
    WebLayer *web = asWebLayer(m_layer);
    if (web && web->pageWidth() != width) {
        web->setPageSize(width, web->pageHeight());
        Q_EMIT layerValueChanged();
        Q_EMIT layerNeedsSave();
    }
#else
    Q_UNUSED(width)
#endif
}

int LayerQtItem::layerWebHeight() const {
#ifdef WEB_LAYER
    if (WebLayer *web = asWebLayer(m_layer))
        return web->pageHeight();
#endif
    return 0;
}

void LayerQtItem::setLayerWebHeight(int height) {
#ifdef WEB_LAYER
    WebLayer *web = asWebLayer(m_layer);
    if (web && web->pageHeight() != height) {
        web->setPageSize(web->pageWidth(), height);
        Q_EMIT layerValueChanged();
        Q_EMIT layerNeedsSave();
    }
#else
    Q_UNUSED(height)
#endif
}

int LayerQtItem::layerWebMaxFps() const {
#ifdef WEB_LAYER
    if (WebLayer *web = asWebLayer(m_layer))
        return web->maxFps();
#endif
    return 0;
}

int LayerQtItem::layerWebSlideStepKeys() const {
#ifdef WEB_LAYER
    if (WebLayer *web = asWebLayer(m_layer))
        return web->slideStepKeys();
#endif
    return 0;
}

void LayerQtItem::setLayerWebSlideStepKeys(int keys) {
#ifdef WEB_LAYER
    WebLayer *web = asWebLayer(m_layer);
    if (web && web->slideStepKeys() != keys) {
        web->setSlideStepKeys(keys);
        Q_EMIT layerValueChanged();
        Q_EMIT layerNeedsSave();
    }
#else
    Q_UNUSED(keys)
#endif
}

bool LayerQtItem::layerWebSyncTiming() const {
#ifdef WEB_LAYER
    if (WebLayer *web = asWebLayer(m_layer))
        return web->syncPageTiming();
#endif
    return false;
}

void LayerQtItem::setLayerWebSyncTiming(bool sync) {
#ifdef WEB_LAYER
    WebLayer *web = asWebLayer(m_layer);
    if (web && web->syncPageTiming() != sync) {
        web->setSyncPageTiming(sync);
        Q_EMIT layerValueChanged();
        Q_EMIT layerNeedsSave();
    }
#else
    Q_UNUSED(sync)
#endif
}

void LayerQtItem::setLayerWebMaxFps(int fps) {
#ifdef WEB_LAYER
    WebLayer *web = asWebLayer(m_layer);
    if (web && web->maxFps() != fps) {
        web->setMaxFps(fps);
        Q_EMIT layerValueChanged();
        Q_EMIT layerNeedsSave();
    }
#else
    Q_UNUSED(fps)
#endif
}

int LayerQtItem::layerWebLoadState() const {
#ifdef WEB_LAYER
    if (WebLayer *web = asWebLayer(m_layer))
        return web->loadState();
#endif
    return -1;
}

int LayerQtItem::layerWebLoadProgress() const {
#ifdef WEB_LAYER
    if (WebLayer *web = asWebLayer(m_layer))
        return web->loadProgress();
#endif
    return 0;
}

void LayerQtItem::reloadWebPage() {
#ifdef WEB_LAYER
    if (WebLayer *web = asWebLayer(m_layer))
        web->reload();
#endif
}

#ifdef WEB_LAYER
namespace {
// Preview item position to page position, 0..1 from the page's top left. The preview shows the
// page upright, so the top of the view is the top of the page.
QPointF previewToPage(const QPointF &p, const QPointF &viewOffset, const QSizeF &viewSize) {
    return QPointF(std::clamp((p.x() - viewOffset.x()) / viewSize.width(), 0.0, 1.0),
                   std::clamp((p.y() - viewOffset.y()) / viewSize.height(), 0.0, 1.0));
}
} // namespace
#endif

void LayerQtItem::webMouseEvent(int kind, qreal x, qreal y, int button, int buttons, int modifiers) {
#ifdef WEB_LAYER
    WebLayer *web = asWebLayer(m_layer);
    if (!web || m_viewSize.width() <= 0 || m_viewSize.height() <= 0)
        return;
    const QPointF page = previewToPage(QPointF(x, y), m_viewOffset, m_viewSize);
    web->sendMouse(kind, page.x(), page.y(), button, buttons, modifiers);
#else
    Q_UNUSED(kind); Q_UNUSED(x); Q_UNUSED(y); Q_UNUSED(button); Q_UNUSED(buttons); Q_UNUSED(modifiers);
#endif
}

void LayerQtItem::webWheelEvent(qreal x, qreal y, int angleDx, int angleDy, int pixelDx, int pixelDy, int buttons, int modifiers) {
#ifdef WEB_LAYER
    WebLayer *web = asWebLayer(m_layer);
    if (!web || m_viewSize.width() <= 0 || m_viewSize.height() <= 0)
        return;
    const QPointF page = previewToPage(QPointF(x, y), m_viewOffset, m_viewSize);
    web->sendWheel(page.x(), page.y(), angleDx, angleDy, pixelDx, pixelDy, buttons, modifiers);
#else
    Q_UNUSED(x); Q_UNUSED(y); Q_UNUSED(angleDx); Q_UNUSED(angleDy); Q_UNUSED(pixelDx); Q_UNUSED(pixelDy);
    Q_UNUSED(buttons); Q_UNUSED(modifiers);
#endif
}

namespace {
bool isModifierKey(int key) {
    return key == Qt::Key_Shift || key == Qt::Key_Control || key == Qt::Key_Alt || key == Qt::Key_Meta
        || key == Qt::Key_AltGr || key == Qt::Key_CapsLock || key == Qt::Key_NumLock;
}

// The key as a shortcut, e.g. "Shift+Right". Keypad and group switch flags are no part of shortcuts.
QKeySequence keySequence(int key, int modifiers) {
    const Qt::KeyboardModifiers mods = Qt::KeyboardModifiers(modifiers) & ~(Qt::KeypadModifier | Qt::GroupSwitchModifier);
    return QKeySequence(QKeyCombination(mods, Qt::Key(key)));
}

// A press that has not come back unused by then was used by the page (it comes back within
// a few milliseconds when unused).
constexpr int kWebKeyUsedAfterMs = 150;
} // namespace

void LayerQtItem::webKeyEvent(bool press, int key, int modifiers, const QString &text, bool autoRepeat) {
#ifdef WEB_LAYER
    WebLayer *web = asWebLayer(m_layer);
    if (!web)
        return;
    if (press) {
        // The preview the user types in gets the keys its page does not use.
        QPointer<LayerQtItem> self(this);
        web->setUnusedKeyHandler([self](int unusedKey, int unusedModifiers, const QString &, bool unusedRepeat) {
            if (self)
                self->webKeyUnused(unusedKey, unusedModifiers, unusedRepeat);
        });
        if (!autoRepeat && !isModifierKey(key)) {
            const quint64 id = ++m_webKeyPendingId;
            m_webKeyPending = key;
            m_webKeyPendingName = keySequence(key, modifiers).toString(QKeySequence::NativeText);
            QTimer::singleShot(kWebKeyUsedAfterMs, this, [this, id]() {
                if (m_webKeyPendingId != id || m_webKeyPending == 0)
                    return;
                m_webKeyPending = 0;
                Q_EMIT webKeyFeedback(tr("%1: used by the page").arg(m_webKeyPendingName));
            });
        }
    }
    web->sendKey(press, key, modifiers, text, autoRepeat);
#else
    Q_UNUSED(press); Q_UNUSED(key); Q_UNUSED(modifiers); Q_UNUSED(text); Q_UNUSED(autoRepeat);
#endif
}

void LayerQtItem::webKeyUnused(int key, int modifiers, bool autoRepeat) {
    if (isModifierKey(key))
        return;
    if (key == m_webKeyPending)
        m_webKeyPending = 0;
    const QKeySequence sequence = keySequence(key, modifiers);
    const QString name = sequence.toString(QKeySequence::NativeText);
    QAction *action = Application::isCreated() ? Application::instance().actionForShortcut(sequence) : nullptr;
    if (action) {
        Q_EMIT webKeyShortcut(action->objectName());
        Q_EMIT webKeyFeedback(tr("%1: not used by the page, C-Play: %2").arg(name, action->text().remove(QLatin1Char('&'))));
    } else if (!autoRepeat) {
        Q_EMIT webKeyFeedback(tr("%1: not used by the page (no C-Play shortcut)").arg(name));
    }
}

void LayerQtItem::webSetInputFocus(bool focus) {
#ifdef WEB_LAYER
    if (WebLayer *web = asWebLayer(m_layer))
        web->setInputFocus(focus);
#else
    Q_UNUSED(focus);
#endif
}

QString LayerQtItem::layerText() const {
#ifdef TEXT_LAYER
    if (m_layer && m_layer->type() == BaseLayer::TEXT) {
        TextLayer* textLayer = static_cast<TextLayer*>(m_layer);
        return QString::fromStdString(textLayer->text());
    }
#endif
    return QStringLiteral("");
}

#ifdef TEXT_LAYER
void LayerQtItem::setLayerText(QString text) {
    if (m_layer && m_layer->isEnabled() && m_layer->type() == BaseLayer::TEXT) {
        TextLayer* textLayer = static_cast<TextLayer*>(m_layer);
        if (QString::fromStdString(textLayer->text()) != text) {
            textLayer->setText(text.toStdString());
            Q_EMIT layerValueChanged();
        }
    }
#else
void LayerQtItem::setLayerText(QString) {
#endif
}

QString LayerQtItem::layerTextFontName() const {
#ifdef TEXT_LAYER
    if (m_layer && m_layer->type() == BaseLayer::TEXT) {
        TextLayer* textLayer = static_cast<TextLayer*>(m_layer);
        return QString::fromStdString(textLayer->fontName());
    }
#endif
    return SubtitleSettings::subtitleFontFamily();
}

#ifdef TEXT_LAYER
void LayerQtItem::setLayerTextFontName(QString name) {
    if (m_layer && m_layer->isEnabled() && m_layer->type() == BaseLayer::TEXT) {
        TextLayer* textLayer = static_cast<TextLayer*>(m_layer);
        if (QString::fromStdString(textLayer->fontName()) != name) {
            textLayer->setFont(name.toStdString());
            Q_EMIT layerValueChanged();
            Q_EMIT layerNeedsSave();
        }
    }
#else
void LayerQtItem::setLayerTextFontName(QString) {
#endif
}

int LayerQtItem::layerTextFontSize() const {
#ifdef TEXT_LAYER
    if (m_layer && m_layer->type() == BaseLayer::TEXT) {
        TextLayer* textLayer = static_cast<TextLayer*>(m_layer);
        return textLayer->fontSize();
    }
#endif
    return SubtitleSettings::subtitleFontSize();
}

#ifdef TEXT_LAYER
void LayerQtItem::setLayerTextFontSize(int size) {
    if (m_layer && m_layer->isEnabled() && m_layer->type() == BaseLayer::TEXT) {
        TextLayer* textLayer = static_cast<TextLayer*>(m_layer);
        if (textLayer->fontSize() != size) {
            textLayer->setFontSize(size);
            Q_EMIT layerValueChanged();
            Q_EMIT layerNeedsSave();
        }
    }
#else
void LayerQtItem::setLayerTextFontSize(int) {
#endif
}

QColor LayerQtItem::layerTextFontColor() const {
#ifdef TEXT_LAYER
    if (m_layer && m_layer->type() == BaseLayer::TEXT) {
        TextLayer* textLayer = static_cast<TextLayer*>(m_layer);
        return QColor(QString::fromStdString(textLayer->colorHex()));
    }
#endif
    return QColor(SubtitleSettings::subtitleColor());
}

#ifdef TEXT_LAYER
void LayerQtItem::setLayerTextFontColor(QColor color) {
    if (m_layer && m_layer->isEnabled() && m_layer->type() == BaseLayer::TEXT) {
        TextLayer* textLayer = static_cast<TextLayer*>(m_layer);
        if (QColor(QString::fromStdString(textLayer->colorHex())) != color) {
            textLayer->setColor(color.name().toStdString(), color.redF(), color.greenF(), color.blueF());
            Q_EMIT layerValueChanged();
            Q_EMIT layerNeedsSave();
        }
    }
#else
void LayerQtItem::setLayerTextFontColor(QColor) {
#endif
}

int LayerQtItem::layerTextAlignment() const {
#ifdef TEXT_LAYER
    if (m_layer && m_layer->type() == BaseLayer::TEXT) {
        TextLayer* textLayer = static_cast<TextLayer*>(m_layer);
        return textLayer->alignment();
    }
#endif
    return SubtitleSettings::subtitleAlignment();
}

#ifdef TEXT_LAYER
void LayerQtItem::setLayerTextAlignment(int align) {
    if (m_layer && m_layer->isEnabled() && m_layer->type() == BaseLayer::TEXT) {
        TextLayer* textLayer = static_cast<TextLayer*>(m_layer);
        if (textLayer->alignment() != align) {
            textLayer->setAlignment(align);
            Q_EMIT layerValueChanged();
            Q_EMIT layerNeedsSave();
        }
    }
#else
void LayerQtItem::setLayerTextAlignment(int) {
#endif
}

QSize LayerQtItem::layerTextRenderSize() const {
#ifdef TEXT_LAYER
    if (m_layer && m_layer->type() == BaseLayer::TEXT) {
        TextLayer* textLayer = static_cast<TextLayer*>(m_layer);
        return QSize(textLayer->width(), textLayer->height());
    }
#endif
    return QSize(SubtitleSettings::subtitleTextureWidth(), SubtitleSettings::subtitleTextureHeight());
}

#ifdef TEXT_LAYER
void LayerQtItem::setLayerTextRenderSize(QSize size) {
    if (m_layer && m_layer->isEnabled() && m_layer->type() == BaseLayer::TEXT) {
        TextLayer* textLayer = static_cast<TextLayer*>(m_layer);
        QSize currentSize(textLayer->width(), textLayer->height());
        if (currentSize != size) {
            textLayer->setTextureSize(size.width(), size.height());
            Q_EMIT layerValueChanged();
            Q_EMIT layerNeedsSave();
        }
    }
#else
void LayerQtItem::setLayerTextRenderSize(QSize) {
#endif
}

#ifdef SHADER_LAYER
QVariantList LayerQtItem::layerShaderInputs() const {
    const ShaderLayer *shader = asShaderLayer(m_layer);
    return shader ? shader->inputDefinitions() : QVariantList();
}

QString LayerQtItem::layerShaderDescription() const {
    const ShaderLayer *shader = asShaderLayer(m_layer);
    return shader ? shader->description() : QString();
}

QVariantMap LayerQtItem::layerShaderValues() const {
    const ShaderLayer *shader = asShaderLayer(m_layer);
    return shader ? shader->inputValues() : QVariantMap();
}

bool LayerQtItem::layerShaderEffect() const {
    const ShaderLayer *shader = asShaderLayer(m_layer);
    return shader && shader->isEffect();
}

void LayerQtItem::setLayerShaderEffect(bool effect) {
    ShaderLayer *shader = asShaderLayer(m_layer);
    if (shader && shader->usedAsEffect() != effect) {
        shader->setUsedAsEffect(effect);
        Q_EMIT layerShaderChanged();
        Q_EMIT layerValueChanged();
        Q_EMIT layerNeedsSave();
    }
}

bool LayerQtItem::layerShaderNeedsPicture() const {
    const ShaderLayer *shader = asShaderLayer(m_layer);
    return shader && shader->needsPicture();
}

int LayerQtItem::layerShaderReduction() const {
    const ShaderLayer *shader = asShaderLayer(m_layer);
    return shader ? shader->effectReduction() : 1;
}

void LayerQtItem::setLayerShaderReduction(int reduction) {
    ShaderLayer *shader = asShaderLayer(m_layer);
    if (shader && shader->effectReduction() != reduction) {
        shader->setEffectReduction(reduction);
        Q_EMIT layerValueChanged();
        Q_EMIT layerNeedsSave();
    }
}

QVariantMap LayerQtItem::layerShaderSoundLinks() const {
    const ShaderLayer *shader = asShaderLayer(m_layer);
    return shader ? shader->soundLinks() : QVariantMap();
}

void LayerQtItem::setLayerShaderSoundLink(const QString &name, int band, double amount) {
    ShaderLayer *shader = asShaderLayer(m_layer);
    if (shader && shader->setSoundLink(name, band, amount)) {
        Q_EMIT layerShaderValuesChanged();
        Q_EMIT layerNeedsSave();
    }
}

void LayerQtItem::pollShaderSound() {
    const ShaderLayer *shader = asShaderLayer(m_layer);
    const bool effectShown = shader && shader->effectShown();
    if (effectShown != m_shaderEffectShown) {
        m_shaderEffectShown = effectShown;
        Q_EMIT layerShaderEffectShownChanged();
    }
    QVariantList bands;
    QString problem;
    if (shader && shader->followsSound()) {
        // Also while the layer is hidden, so that it can be adjusted before it is shown.
        auto &analyser = cplay::audio::SoundAnalyser::instance();
        for (const float band : analyser.current().bands)
            bands.append(band);
        problem = QString::fromStdString(analyser.problem());
    }
    if (bands != m_shaderSound || problem != m_shaderSoundProblem) {
        m_shaderSound = std::move(bands);
        m_shaderSoundProblem = std::move(problem);
        Q_EMIT layerShaderSoundChanged();
    }
}

void LayerQtItem::setLayerShaderInput(const QString &name, const QVariantList &value) {
    ShaderLayer *shader = asShaderLayer(m_layer);
    if (shader && shader->setInputValue(name, value)) {
        Q_EMIT layerShaderValuesChanged();
        Q_EMIT layerNeedsSave();
    }
}

void LayerQtItem::triggerLayerShaderEvent(const QString &name) {
    if (ShaderLayer *shader = asShaderLayer(m_layer))
        shader->triggerEvent(name);
}

void LayerQtItem::resetLayerShaderInputs() {
    if (ShaderLayer *shader = asShaderLayer(m_layer)) {
        shader->resetInputs();
        Q_EMIT layerShaderValuesChanged();
        Q_EMIT layerNeedsSave();
    }
}

void LayerQtItem::restartLayerShader() {
    if (ShaderLayer *shader = asShaderLayer(m_layer))
        shader->restartTime();
}

void LayerQtItem::reloadLayerShader() {
    if (ShaderLayer *shader = asShaderLayer(m_layer))
        shader->reloadFile();
    // A missing file can be back: do not wait for the next periodic check.
    m_fileCheckClock.invalidate();
    refreshLayerFileStatus();
}

void LayerQtItem::setLayerShaderFile(const QString &file) {
    ShaderLayer *shader = asShaderLayer(m_layer);
    if (!shader || !shader->isEnabled() || file.isEmpty() || QFileInfo(file) == QFileInfo(QString::fromStdString(shader->filepath())))
        return;
    // A title that was made from the name of the file follows it.
    const QString previousName = QFileInfo(QString::fromStdString(shader->filepath())).baseName();
    if (shader->title() == previousName.toStdString())
        shader->setTitle(QFileInfo(file).baseName().toStdString());
    shader->useFile(file.toStdString());
    refreshLayerFileStatus();
    Q_EMIT layerShaderChanged();
    Q_EMIT layerValueChanged();
    Q_EMIT layerNeedsSave();
}

void LayerQtItem::defaultLayerShaderSize() {
    int width = 0;
    int height = 0;
    ShaderLayer::defaultTextureSize(layerGridMode(), width, height);
    setLayerShaderSize(QSize(width, height));
}

QSize LayerQtItem::layerShaderSize() const {
    const ShaderLayer *shader = asShaderLayer(m_layer);
    return shader ? QSize(shader->textureWidth(), shader->textureHeight()) : QSize();
}

void LayerQtItem::setLayerShaderSize(QSize size) {
    ShaderLayer *shader = asShaderLayer(m_layer);
    if (shader && layerShaderSize() != size) {
        shader->setTextureSize(size.width(), size.height());
        Q_EMIT layerValueChanged();
        Q_EMIT layerNeedsSave();
    }
}

double LayerQtItem::layerShaderSpeed() const {
    const ShaderLayer *shader = asShaderLayer(m_layer);
    return shader ? shader->speed() : 1.0;
}

void LayerQtItem::setLayerShaderSpeed(double speed) {
    ShaderLayer *shader = asShaderLayer(m_layer);
    if (shader && shader->speed() != speed) {
        shader->setSpeed(speed);
        Q_EMIT layerValueChanged();
        Q_EMIT layerNeedsSave();
    }
}

bool LayerQtItem::layerShaderPaused() const {
    const ShaderLayer *shader = asShaderLayer(m_layer);
    return shader && shader->timePaused();
}

void LayerQtItem::setLayerShaderPaused(bool paused) {
    ShaderLayer *shader = asShaderLayer(m_layer);
    if (shader && shader->timePaused() != paused) {
        shader->setTimePaused(paused);
        Q_EMIT layerValueChanged();
    }
}

bool LayerQtItem::layerShaderRestart() const {
    const ShaderLayer *shader = asShaderLayer(m_layer);
    return shader && shader->restartWhenShown();
}

void LayerQtItem::setLayerShaderRestart(bool restart) {
    ShaderLayer *shader = asShaderLayer(m_layer);
    if (shader && shader->restartWhenShown() != restart) {
        shader->setRestartWhenShown(restart);
        Q_EMIT layerValueChanged();
        Q_EMIT layerNeedsSave();
    }
}
#else
QVariantList LayerQtItem::layerShaderInputs() const { return {}; }
QString LayerQtItem::layerShaderDescription() const { return {}; }
QVariantMap LayerQtItem::layerShaderValues() const { return {}; }
void LayerQtItem::setLayerShaderInput(const QString &, const QVariantList &) {}
bool LayerQtItem::layerShaderEffect() const { return false; }
void LayerQtItem::setLayerShaderEffect(bool) {}
bool LayerQtItem::layerShaderNeedsPicture() const { return false; }
int LayerQtItem::layerShaderReduction() const { return 1; }
void LayerQtItem::setLayerShaderReduction(int) {}
QVariantMap LayerQtItem::layerShaderSoundLinks() const { return {}; }
void LayerQtItem::setLayerShaderSoundLink(const QString &, int, double) {}
void LayerQtItem::pollShaderSound() {}
void LayerQtItem::triggerLayerShaderEvent(const QString &) {}
void LayerQtItem::resetLayerShaderInputs() {}
void LayerQtItem::setLayerShaderFile(const QString &) {}
void LayerQtItem::restartLayerShader() {}
void LayerQtItem::reloadLayerShader() {}
void LayerQtItem::defaultLayerShaderSize() {}
QSize LayerQtItem::layerShaderSize() const { return {}; }
void LayerQtItem::setLayerShaderSize(QSize) {}
double LayerQtItem::layerShaderSpeed() const { return 1.0; }
void LayerQtItem::setLayerShaderSpeed(double) {}
bool LayerQtItem::layerShaderPaused() const { return false; }
void LayerQtItem::setLayerShaderPaused(bool) {}
bool LayerQtItem::layerShaderRestart() const { return false; }
void LayerQtItem::setLayerShaderRestart(bool) {}
#endif

bool LayerQtItem::layerSupportsTextureDivision() const {
    return m_layer && m_layer->supportsTextureSubdivision();
}

bool LayerQtItem::layerQRCodeDetectionEnabled() const {
    if (m_layer)
        return m_layer->isQRCodeDetectionEnabled();
    return false;
}

void LayerQtItem::setLayerQRCodeDetectionEnabled(bool enabled) {
    if (m_layer && m_layer->isEnabled()) {
        if (m_layer->isQRCodeDetectionEnabled() != enabled) {
            m_layer->setQRCodeDetectionEnabled(enabled);
            Q_EMIT layerValueChanged();
            Q_EMIT layerNeedsSave();
        }
    }
}

int LayerQtItem::layerTextureDivisionMode() const {
    if (m_layer)
        return m_layer->textureDivisionMode();
    return 0;
}

void LayerQtItem::setLayerTextureDivisionMode(int mode) {
    if (m_layer && m_layer->isEnabled()) {
        if (m_layer->textureDivisionMode() != mode) {
            m_layer->setTextureDivisionMode(mode);
            resetSelectedSubLayer();
            Q_EMIT layerValueChanged();
            Q_EMIT layerNeedsSave();
        }
    }
}

int LayerQtItem::layerDivisionGrid() const {
    if (m_layer)
        return m_layer->textureDivisionGrid();
    return 0;
}

void LayerQtItem::setLayerDivisionGrid(int grid) {
    if (m_layer && m_layer->isEnabled()) {
        if (m_layer->textureDivisionGrid() != grid) {
            m_layer->setTextureDivisionGrid(grid);
            resetSelectedSubLayer(); // Reset selection when grid changes
            Q_EMIT layerValueChanged();
            Q_EMIT layerNeedsSave();
        }
    }
}

int LayerQtItem::layerDuplicateCount() const {
    if (m_layer)
        return m_layer->textureDuplicateCount();
    return 0;
}

void LayerQtItem::setLayerDuplicateCount(int count) {
    if (!m_layer || !m_layer->isEnabled() || m_layer->textureDuplicateCount() == count)
        return;
    if (m_layer->setTextureDuplicateCount(count)) {
        // The duplicates are recreated, so a selected one may no longer exist.
        if (m_layer->textureDivisionMode() == TextureSubdivision::Duplicate)
            resetSelectedSubLayer();
        Q_EMIT layerValueChanged();
        Q_EMIT layerNeedsSave();
    }
}

QStringList LayerQtItem::layerDivisionMergeOptions() const {
    QStringList options{QStringLiteral("Custom")};
    if (!m_layer)
        return options;
    int cols = 1, rows = 1;
    TextureSubdivision::gridToColsRows(m_layer->textureDivisionGrid(), cols, rows);
    for (const auto& [mergeCols, mergeRows] : TextureSubdivision::validMerges(cols * rows))
        options.append(QStringLiteral("%1x%2").arg(mergeCols).arg(mergeRows));
    return options;
}

QString LayerQtItem::layerDivisionMerge() const {
    if (!m_layer || m_layer->textureDivisionMergeColumns() <= 0)
        return QStringLiteral("Custom");
    return QStringLiteral("%1x%2").arg(m_layer->textureDivisionMergeColumns()).arg(m_layer->textureDivisionMergeRows());
}

void LayerQtItem::setLayerDivisionMerge(const QString& merge) {
    if (!m_layer || !m_layer->isEnabled() || merge == layerDivisionMerge())
        return;
    int cols = 0, rows = 0;
    const QStringList parts = merge.split(QLatin1Char('x'));
    if (parts.size() == 2) {
        cols = parts[0].toInt();
        rows = parts[1].toInt();
    }
    if (m_layer->setTextureDivisionMerge(cols, rows)) {
        Q_EMIT layerValueChanged();
        Q_EMIT layerNeedsSave();
    }
}

void LayerQtItem::applyDivisionMerge() {
    if (m_layer)
        m_layer->applyTextureDivisionMerge();
}

QStringList LayerQtItem::layerSubLayerNames() const {
    QStringList names;
    names.append(QStringLiteral("Original"));
    if (!m_layer)
        return names;

    int mode = m_layer->textureDivisionMode();
    if (mode == 2) {
        // Division mode: generate names from grid dimensions even before sublayers are created
        int grid = m_layer->textureDivisionGrid();
        if(grid <= 0 || grid > 6)
            return names; // Invalid grid index, return default name
        int cols = 1, rows = 1;
        switch (grid) {
        case 1: cols = 1; rows = 2; break;
        case 2: cols = 2; rows = 1; break;
        case 3: cols = 2; rows = 2; break;
        case 4: cols = 2; rows = 3; break;
        case 5: cols = 3; rows = 2; break;
        case 6: cols = 3; rows = 3; break;
        default: break;
        }
        for (int row = 0; row < rows; ++row) {
            for (int col = 0; col < cols; ++col) {
                names.append(QStringLiteral("Div_%1_%2").arg(col).arg(row));
            }
        }
    } else if (mode == TextureSubdivision::Duplicate) {
        // Duplicate mode: generate names from the count even before sublayers are created
        for (int i = 0; i < m_layer->textureDuplicateCount(); ++i)
            names.append(QString::fromStdString(m_layer->textureDuplicateName(i)));
    } else if (mode == 1 && m_layer->hasSubLayers()) {
        // QR/ImPres mode: use actual sublayer names
        auto& subLayers = m_layer->getSubLayers();
        for (const auto& sub : subLayers) {
            if (sub) {
                names.append(QString::fromStdString(sub->title()));
            }
        }
    }
    return names;
}

QString LayerQtItem::layerDuplicateName() const {
    if (!m_layer || m_layer->textureDivisionMode() != TextureSubdivision::Duplicate || m_selectedSubLayer <= 0)
        return QString();
    return QString::fromStdString(m_layer->textureDuplicateName(m_selectedSubLayer - 1));
}

void LayerQtItem::setLayerDuplicateName(const QString& name) {
    if (!m_layer || m_layer->textureDivisionMode() != TextureSubdivision::Duplicate || m_selectedSubLayer <= 0)
        return;
    const std::string trimmed = name.trimmed().toStdString();
    if (trimmed == m_layer->textureDuplicateName(m_selectedSubLayer - 1))
        return;
    // An empty name gives the duplicate its number back.
    m_layer->setTextureDuplicateName(m_selectedSubLayer - 1, trimmed);
    Q_EMIT layerValueChanged();
    Q_EMIT layerNeedsSave();
}

int LayerQtItem::layerSelectedSubLayer() const {
    return m_selectedSubLayer;
}

void LayerQtItem::setLayerSelectedSubLayer(int index) {
    // The Original is not rendered in duplicate mode, so it cannot be selected.
    if (m_layer && m_layer->textureDivisionMode() == TextureSubdivision::Duplicate)
        index = std::max(index, 1);
    if (m_selectedSubLayer != index) {
        m_selectedSubLayer = index;
        Q_EMIT selectedSubLayerChanged();
        Q_EMIT layerValueChanged();
    }
}

void LayerQtItem::resetSelectedSubLayer() {
    m_selectedSubLayer = m_layer && m_layer->textureDivisionMode() == TextureSubdivision::Duplicate ? 1 : 0;
    // Also when unchanged: the sublayers may have been recreated.
    Q_EMIT selectedSubLayerChanged();
}

int LayerQtItem::layerSubLayerCount() const {
    // Return the expected sublayer count based on the division grid index,
    // even before sublayers are lazily created by the render thread.
    if (!m_layer)
        return 0;
    int mode = m_layer->textureDivisionMode();
    if (mode == 2) {
        // Division mode: count from grid index
        int grid = m_layer->textureDivisionGrid();
        switch (grid) {
        case 0: return 1;  // 1x1
        case 1: return 2;  // 1x2
        case 2: return 2;  // 2x1
        case 3: return 4;  // 2x2
        case 4: return 6;  // 2x3
        case 5: return 6;  // 3x2
        case 6: return 9;  // 3x3
        default: return 1;
        }
    } else if (mode == TextureSubdivision::Duplicate) {
        return m_layer->textureDuplicateCount();
    } else if (mode == 1) {
        // QR/ImPres mode: count from actual sublayers
        if (m_layer->hasSubLayers())
            return static_cast<int>(m_layer->getSubLayers().size());
    }
    return 0;
}

QRectF LayerQtItem::layerSelectedSubLayerRoi() const {
    if (!m_layer || m_selectedSubLayer <= 0)
        return QRectF();

    int mode = m_layer->textureDivisionMode();
    if (mode == 2) {
        // Division mode: compute ROI from grid index even if sublayers don't exist yet
        int grid = m_layer->textureDivisionGrid();
        int cols = 1, rows = 1;
        switch (grid) {
        case 1: cols = 1; rows = 2; break;
        case 2: cols = 2; rows = 1; break;
        case 3: cols = 2; rows = 2; break;
        case 4: cols = 2; rows = 3; break;
        case 5: cols = 3; rows = 2; break;
        case 6: cols = 3; rows = 3; break;
        default: cols = 1; rows = 1; break;
        }
        int subIdx = m_selectedSubLayer - 1; // 0-based sublayer index
        if (subIdx < 0 || subIdx >= cols * rows)
            return QRectF();
        int col = subIdx % cols;
        int row = subIdx / cols;
        double cellW = 1.0 / static_cast<double>(cols);
        double cellH = 1.0 / static_cast<double>(rows);
        return QRectF(col * cellW, row * cellH, cellW, cellH);
    } else if (mode == TextureSubdivision::Duplicate) {
        // Duplicate mode: every duplicate shows what the Original shows
        if (m_selectedSubLayer > m_layer->textureDuplicateCount())
            return QRectF();
        if (m_layer->roiEnabled()) {
            glm::vec4 r = m_layer->roi();
            return QRectF(r.x, r.y, r.z, r.w);
        }
        return QRectF(0.0, 0.0, 1.0, 1.0);
    } else if (mode == 1 && m_layer->hasSubLayers()) {
        // QR mode: read ROI from the actual sublayer
        int subIdx = m_selectedSubLayer - 1;
        auto& subs = m_layer->getSubLayers();
        if (subIdx >= 0 && subIdx < static_cast<int>(subs.size())) {
            auto& sub = subs[subIdx];
            if (sub && sub->roiEnabled()) {
                glm::vec4 r = sub->roi();
                return QRectF(r.x, r.y, r.z, r.w);
            }
        }
    }
    return QRectF();
}

BaseLayer* LayerQtItem::selectedSubLayerPtr() const {
    if (!m_layer || m_selectedSubLayer <= 0 || !m_layer->hasSubLayers())
        return nullptr;
    int subIdx = m_selectedSubLayer - 1;
    auto& subs = m_layer->getSubLayers();
    if (subIdx >= 0 && subIdx < static_cast<int>(subs.size()))
        return subs[subIdx].get();
    return nullptr;
}

bool LayerQtItem::layerFlipY() const {
    if (m_layer)
        return m_layer->flipY();
    return false;
}

void LayerQtItem::setLayerFlipY(bool flip) {
    if (m_layer && m_layer->isEnabled()) {
        if (m_layer->flipY() != flip) {
            m_layer->setFlipY(flip);
            Q_EMIT layerValueChanged();
            Q_EMIT layerNeedsSave();
        }
    }
}

bool LayerQtItem::layerUseNoSignalImage() const {
    return m_layer && m_layer->useNoSignalImage();
}

void LayerQtItem::setLayerUseNoSignalImage(bool use) {
    if (m_layer && m_layer->isEnabled() && m_layer->useNoSignalImage() != use) {
        m_layer->setUseNoSignalImage(use);
        Q_EMIT layerValueChanged();
        Q_EMIT layerNeedsSave();
    }
}

bool LayerQtItem::layerAudioMapping() const {
    return m_layer && m_layer->audioMappingEnabled();
}

void LayerQtItem::setLayerAudioMapping(bool enabled) {
    if (m_layer && m_layer->isEnabled() && m_layer->audioMappingEnabled() != enabled) {
        m_layer->setAudioMappingEnabled(enabled);
        m_layer->updateAudioOutput(); // reopen the output with the new channel count
        Q_EMIT layerValueChanged();
        Q_EMIT layerNeedsSave();
    }
}

bool LayerQtItem::layerSpatialAudio() const {
    return m_layer && m_layer->spatialAudioEnabled();
}

void LayerQtItem::setLayerSpatialAudio(bool enabled) {
    if (m_layer && m_layer->isEnabled() && m_layer->spatialAudioEnabled() != enabled) {
        m_layer->setSpatialAudioEnabled(enabled);
        Q_EMIT layerValueChanged();
        Q_EMIT layerNeedsSave();
    }
}

bool LayerQtItem::layerSupportsJackAudio() const {
    return m_layer && MpvLayer::jackAudioRoutingSupported()
           && (m_layer->type() == BaseLayer::LayerType::VIDEO || m_layer->type() == BaseLayer::LayerType::AUDIO
               || m_layer->type() == BaseLayer::LayerType::STREAM || m_layer->type() == BaseLayer::LayerType::YOUTUBE);
}

bool LayerQtItem::layerJackAudio() const {
    return layerSupportsJackAudio() && static_cast<const MpvLayer*>(m_layer)->jackAudioRouting();
}

void LayerQtItem::setLayerJackAudio(bool enabled) {
    if (layerSupportsJackAudio() && m_layer->isEnabled() && layerJackAudio() != enabled) {
        static_cast<MpvLayer*>(m_layer)->setJackAudioRouting(enabled);
        Q_EMIT layerValueChanged();
        Q_EMIT layerNeedsSave();
    }
}

QString LayerQtItem::layerOperation() const {
    if (m_layer && m_layer->type() == BaseLayer::CONTROL) {
        ControlLayer* controlLayer = static_cast<ControlLayer*>(m_layer);
        return QString::fromStdString(controlLayer->operation());
    }
    return QStringLiteral("");
}

void LayerQtItem::setLayerOperation(QString op) {
    if (m_layer && m_layer->isEnabled() && m_layer->type() == BaseLayer::CONTROL) {
        ControlLayer* controlLayer = static_cast<ControlLayer*>(m_layer);
        if (QString::fromStdString(controlLayer->operation()) != op) {
            controlLayer->setOperation(op.toStdString());
            Q_EMIT layerValueChanged();
            Q_EMIT layerNeedsSave();
        }
    }
}

QString LayerQtItem::layerParameter() const {
    if (m_layer && m_layer->type() == BaseLayer::CONTROL) {
        ControlLayer* controlLayer = static_cast<ControlLayer*>(m_layer);
        return QString::fromStdString(controlLayer->parameter());
    }
    return QStringLiteral("");
}

void LayerQtItem::setLayerParameter(QString param) {
    if (m_layer && m_layer->isEnabled() && m_layer->type() == BaseLayer::CONTROL) {
        ControlLayer* controlLayer = static_cast<ControlLayer*>(m_layer);
        if (QString::fromStdString(controlLayer->parameter()) != param) {
            controlLayer->setParameter(param.toStdString());
            Q_EMIT layerValueChanged();
            Q_EMIT layerNeedsSave();
        }
    }
}

QString LayerQtItem::layerRestUrl() const {
    if (m_layer && m_layer->type() == BaseLayer::REST) {
        RestLayer* restLayer = static_cast<RestLayer*>(m_layer);
        return QString::fromStdString(restLayer->url());
    }
    return QStringLiteral("");
}

QString LayerQtItem::layerTcpCommandId() const {
    return m_layer && m_layer->type() == BaseLayer::TCP
        ? QString::fromStdString(static_cast<TcpLayer *>(m_layer)->commandId()) : QString();
}

void LayerQtItem::setLayerTcpCommandId(const QString &id) {
    if (m_layer && m_layer->isEnabled() && m_layer->type() == BaseLayer::TCP && layerTcpCommandId() != id) {
        static_cast<TcpLayer *>(m_layer)->setCommandId(id.toStdString());
        Q_EMIT layerValueChanged();
        Q_EMIT layerNeedsSave();
    }
}

void LayerQtItem::setLayerRestUrl(QString url) {
    if (m_layer && m_layer->isEnabled() && m_layer->type() == BaseLayer::REST) {
        RestLayer* restLayer = static_cast<RestLayer*>(m_layer);
        if (QString::fromStdString(restLayer->url()) != url) {
            restLayer->setUrl(url.toStdString());
            Q_EMIT layerValueChanged();
            Q_EMIT layerNeedsSave();
        }
    }
}

QString LayerQtItem::layerWhepUrl() const {
#ifdef WEBRTC_LAYER
    if (m_layer && m_layer->type() == BaseLayer::WEBRTC) {
        return QString::fromStdString(m_layer->filepath());
    }
#endif
    return QStringLiteral("");
}

#ifdef WEBRTC_LAYER
void LayerQtItem::setLayerWhepUrl(const QString &url) {
    if (m_layer && m_layer->isEnabled() && m_layer->type() == BaseLayer::WEBRTC) {
        WebRTCLayer* webRtcLayer = static_cast<WebRTCLayer*>(m_layer);
        if (QString::fromStdString(webRtcLayer->whepUrl()) != url) {
            // Restarts the connection when the layer is running.
            webRtcLayer->setWhepUrl(url.toStdString());
            Q_EMIT layerValueChanged();
            Q_EMIT layerNeedsSave();
        }
    }
#else
void LayerQtItem::setLayerWhepUrl(const QString &) {
#endif
}

QString LayerQtItem::layerWhepAuthUsername() const {
#ifdef WEBRTC_LAYER
    if (m_layer && m_layer->type() == BaseLayer::WEBRTC) {
        return QString::fromStdString(static_cast<WebRTCLayer*>(m_layer)->authUsername());
    }
#endif
    return QStringLiteral("");
}

QString LayerQtItem::layerWhepAuthPassword() const {
#ifdef WEBRTC_LAYER
    if (m_layer && m_layer->type() == BaseLayer::WEBRTC) {
        return QString::fromStdString(static_cast<WebRTCLayer*>(m_layer)->authPassword());
    }
#endif
    return QStringLiteral("");
}

#ifdef WEBRTC_LAYER
void LayerQtItem::setLayerWhepAuthUsername(const QString &username) {
    if (m_layer && m_layer->isEnabled() && m_layer->type() == BaseLayer::WEBRTC) {
        WebRTCLayer* webRtcLayer = static_cast<WebRTCLayer*>(m_layer);
        if (QString::fromStdString(webRtcLayer->authUsername()) != username) {
            // Reconnects the session when the layer is running.
            webRtcLayer->setAuthUsername(username.toStdString());
            Q_EMIT layerValueChanged();
            Q_EMIT layerNeedsSave();
        }
    }
}

void LayerQtItem::setLayerWhepAuthPassword(const QString &password) {
    if (m_layer && m_layer->isEnabled() && m_layer->type() == BaseLayer::WEBRTC) {
        WebRTCLayer* webRtcLayer = static_cast<WebRTCLayer*>(m_layer);
        if (QString::fromStdString(webRtcLayer->authPassword()) != password) {
            // Reconnects the session when the layer is running.
            webRtcLayer->setAuthPassword(password.toStdString());
            Q_EMIT layerValueChanged();
            Q_EMIT layerNeedsSave();
        }
    }
}
#else
void LayerQtItem::setLayerWhepAuthUsername(const QString &) {
}

void LayerQtItem::setLayerWhepAuthPassword(const QString &) {
}
#endif

bool LayerQtItem::layerMasterRelay() const {
#ifdef WEBRTC_LAYER
    if (m_layer && m_layer->type() == BaseLayer::WEBRTC) {
        return static_cast<WebRTCLayer*>(m_layer)->masterRelayEnabled();
    }
#endif
    return true; // the default for new WebRTC layers
}

void LayerQtItem::setLayerMasterRelay(bool enabled) {
#ifdef WEBRTC_LAYER
    if (m_layer && m_layer->isEnabled() && m_layer->type() == BaseLayer::WEBRTC) {
        WebRTCLayer* webRtcLayer = static_cast<WebRTCLayer*>(m_layer);
        if (webRtcLayer->masterRelayEnabled() != enabled) {
            // Switches the transport when the layer is running.
            webRtcLayer->setMasterRelayEnabled(enabled);
            Q_EMIT layerValueChanged();
            Q_EMIT layerNeedsSave();
        }
    }
#else
    Q_UNUSED(enabled)
#endif
}

int LayerQtItem::layerSyncDelay() const {
#ifdef WEBRTC_LAYER
    if (m_layer && m_layer->type() == BaseLayer::WEBRTC) {
        return static_cast<WebRTCLayer*>(m_layer)->syncDelayMs();
    }
    return kWebRtcDefaultSyncDelayMs;
#else
    return 0;
#endif
}

void LayerQtItem::setLayerSyncDelay(int delayMs) {
#ifdef WEBRTC_LAYER
    if (m_layer && m_layer->isEnabled() && m_layer->type() == BaseLayer::WEBRTC) {
        WebRTCLayer* webRtcLayer = static_cast<WebRTCLayer*>(m_layer);
        if (webRtcLayer->syncDelayMs() != delayMs) {
            webRtcLayer->setSyncDelayMs(delayMs);
            Q_EMIT layerValueChanged();
            Q_EMIT layerNeedsSave();
        }
    }
#else
    Q_UNUSED(delayMs);
#endif
}

int LayerQtItem::layerRestMethod() const {
    if (m_layer && m_layer->type() == BaseLayer::REST) {
        RestLayer* restLayer = static_cast<RestLayer*>(m_layer);
        return restLayer->method();
    }
    return 0;
}

void LayerQtItem::setLayerRestMethod(int method) {
    if (m_layer && m_layer->isEnabled() && m_layer->type() == BaseLayer::REST) {
        RestLayer* restLayer = static_cast<RestLayer*>(m_layer);
        if (restLayer->method() != method) {
            restLayer->setMethod(method);
            Q_EMIT layerValueChanged();
            Q_EMIT layerNeedsSave();
        }
    }
}

QString LayerQtItem::layerRestParameters() const {
    if (m_layer && m_layer->type() == BaseLayer::REST) {
        RestLayer* restLayer = static_cast<RestLayer*>(m_layer);
        return QString::fromStdString(restLayer->parameters());
    }
    return QStringLiteral("");
}

void LayerQtItem::setLayerRestParameters(QString params) {
    if (m_layer && m_layer->isEnabled() && m_layer->type() == BaseLayer::REST) {
        RestLayer* restLayer = static_cast<RestLayer*>(m_layer);
        if (QString::fromStdString(restLayer->parameters()) != params) {
            restLayer->setParameters(params.toStdString());
            Q_EMIT layerValueChanged();
            Q_EMIT layerNeedsSave();
        }
    }
}

bool LayerQtItem::layerRestIgnoreStatus() const {
    if (m_layer && m_layer->type() == BaseLayer::REST) {
        RestLayer* restLayer = static_cast<RestLayer*>(m_layer);
        return restLayer->ignoreStatus();
    }
    return false;
}

void LayerQtItem::setLayerRestIgnoreStatus(bool ignore) {
    if (m_layer && m_layer->isEnabled() && m_layer->type() == BaseLayer::REST) {
        RestLayer* restLayer = static_cast<RestLayer*>(m_layer);
        if (restLayer->ignoreStatus() != ignore) {
            restLayer->setIgnoreStatus(ignore);
            Q_EMIT layerValueChanged();
            Q_EMIT layerNeedsSave();
        }
    }
}

QString LayerQtItem::layerStreamKey() const {
    if (m_layer && m_layer->type() == BaseLayer::STREAM) {
        StreamLayer* streamLayer = static_cast<StreamLayer*>(m_layer);
        return QString::fromStdString(streamLayer->streamKey());
    }
    return QStringLiteral("");
}

void LayerQtItem::setLayerStreamKey(QString key) {
    if (m_layer && m_layer->isEnabled() && m_layer->type() == BaseLayer::STREAM) {
        StreamLayer* streamLayer = static_cast<StreamLayer*>(m_layer);
        if (QString::fromStdString(streamLayer->streamKey()) != key) {
            streamLayer->setStreamKey(key.toStdString());
            Q_EMIT layerValueChanged();
            Q_EMIT layerNeedsSave();
        }
    }
}

bool LayerQtItem::layerHasError() const {
    return m_layer && m_layer->loadFailed();
}

LayerQtItem::SourceIdentifiers LayerQtItem::sourceIdentifiers() const {
    SourceIdentifiers identifiers;
    if (!m_layer)
        return identifiers;

    const std::string target = m_layer->targetNode();
#ifdef CAPTURE_SUPPORT
    if (m_layer->type() == BaseLayer::CAPTURE) {
        const auto* capture = static_cast<const CaptureLayer*>(m_layer);
        CaptureSource source = CaptureSource::fromString(m_layer->filepath());
        if (target.empty() && !capture->presetKey().empty()) {
            CaptureSource resolved;
            if (CapturePresets::resolve(capture->presetKey(), m_layer->isMaster(), resolved, !m_layer->existOnMasterOnly()))
                source = resolved;
        }
        identifiers.backend = QString::fromStdString(source.backend);
        if (source.valid())
            identifiers.input = QString::fromStdString(source.toString());
    }
#endif
#ifdef DIRECTSHOW_SUPPORT
    if (m_layer->type() == BaseLayer::DIRECTSHOW) {
        const auto* directShow = static_cast<const DirectShowLayer*>(m_layer);
        const std::string path = m_layer->filepath();
        const auto separator = path.find('|');
        std::string video = separator == std::string::npos ? path : path.substr(0, separator);
        std::string audio = separator == std::string::npos ? "" : path.substr(separator + 1);
        if (target.empty() && !directShow->presetKey().empty())
            DirectShowPathResolver::instance().resolve(directShow->presetKey(), m_layer->isMaster(), video, audio, &identifiers.placeholder,
                                                       !m_layer->existOnMasterOnly());
        identifiers.input = QString::fromStdString(video);
        identifiers.audio = QString::fromStdString(audio);
    }
#endif
#ifdef SPOUT_SUPPORT
    if (m_layer->type() == BaseLayer::SPOUT) {
        std::string sender = m_layer->filepath();
        if (target.empty())
            StreamPathResolver::spoutInstance().resolve(m_layer->filepath(), m_layer->isMaster(), sender, &identifiers.placeholder,
                                                        !m_layer->existOnMasterOnly());
        identifiers.input = QString::fromStdString(sender);
    }
#endif
    return identifiers;
}

QString LayerQtItem::layerSourceIdentifier() const {
    return sourceIdentifiers().input;
}

QString LayerQtItem::layerSourceAudioIdentifier() const {
    return sourceIdentifiers().audio;
}

QString LayerQtItem::layerSourceDescription() const {
    if (!m_layer)
        return QString();

    const SourceIdentifiers identifiers = sourceIdentifiers();
    const QString input = identifiers.input.isEmpty() ? tr("None") : identifiers.input;
#ifdef CAPTURE_SUPPORT
    if (m_layer->type() == BaseLayer::CAPTURE) {
        QString description = tr("Backend: %1\nInput: %2\n%3")
            .arg(identifiers.backend, input,
                 QString::fromStdString(static_cast<const CaptureLayer*>(m_layer)->statusText()));
        // Without target node every machine captures its own (preset resolved) source: list what
        // each node reported after the master's own state.
        if (m_layer->isMaster() && m_layer->targetNode().empty() && NodeCaptureInventory::isReady()) {
            const auto statuses = NodeCaptureInventory::instance().layerStatuses(m_layer->identifier());
            if (!statuses.empty())
                description.prepend(tr("master:\n"));
            for (const auto& [role, s] : statuses) {
                description += QStringLiteral("\n") + QString::fromStdString(role) + QStringLiteral(": ");
                if (!s.nodeOnline) {
                    description += tr("Node offline");
                    continue;
                }
                description += QString::fromStdString(s.status);
                if (!s.source.empty())
                    description += tr("\n  Input: %1").arg(QString::fromStdString(s.source));
            }
        }
        return description;
    }
#endif
    QString description;
    bool ok = false;
    QString waiting;
#ifdef DIRECTSHOW_SUPPORT
    if (m_layer->type() == BaseLayer::DIRECTSHOW) {
        description = tr("Input: %1").arg(input);
        if (!identifiers.audio.isEmpty())
            description += tr("\nAudio: %1").arg(identifiers.audio);
        ok = static_cast<const DirectShowLayer*>(m_layer)->captureOk();
        waiting = tr("Waiting for DirectShow frames");
    }
#endif
#ifdef SPOUT_SUPPORT
    if (m_layer->type() == BaseLayer::SPOUT) {
        description = tr("Input: %1").arg(input);
        ok = static_cast<const SpoutLayer*>(m_layer)->captureOk();
        waiting = tr("Waiting for Spout sender");
    }
#endif
    if (description.isEmpty())
        return QString();

    const std::string target = m_layer->targetNode();
    QString status;
    if (m_layer->isMaster() && !target.empty()) {
        status = QString::fromStdString(target) + QStringLiteral(": ");
        if (!NodeCaptureInventory::isReady()) {
            status += tr("No report");
        } else {
            const auto report = NodeCaptureInventory::instance().layerStatus(target, m_layer->identifier());
            if (!report.nodeOnline)
                status += tr("Node offline");
            else if (!report.reported)
                status += tr("Waiting for report");
            else
                status += QString::fromStdString(report.status);
        }
    } else if (identifiers.placeholder) {
        status = tr("Master placeholder");
    } else if (!target.empty() && !m_layer->captureTargetIsLocal()) {
        status = tr("Captured on %1 only").arg(QString::fromStdString(target));
    } else {
        status = ok ? tr("%1x%2, ready").arg(m_layer->width()).arg(m_layer->height()) : waiting;
    }
    return description + QStringLiteral("\n") + status;
}

QString LayerQtItem::layerFilePath() const {
    if (!m_layer)
        return QString();
    switch (m_layer->type()) {
    case BaseLayer::IMAGE:
    case BaseLayer::VIDEO:
    case BaseLayer::AUDIO:
#ifdef PDF_SUPPORT
    case BaseLayer::PDF:
#endif
#ifdef MULTI_VIDEO_LAYER
    case BaseLayer::MULTIVIDEO:
#endif
#ifdef SHADER_LAYER
    case BaseLayer::SHADER:
#endif
        return QDir::toNativeSeparators(QString::fromStdString(m_layer->filepath()));
    default:
        return QString();
    }
}

bool LayerQtItem::layerFileMissing() const {
    return m_layerFileMissing;
}

void LayerQtItem::showLayerFileInExplorer() const {
    const QString path = layerFilePath();
    if (path.isEmpty())
        return;
    const QFileInfo fileInfo(path);
#ifdef Q_OS_WIN
    if (fileInfo.isFile()) {
        QProcess::startDetached(QStringLiteral("explorer.exe"),
            {QStringLiteral("/select,"), QDir::toNativeSeparators(fileInfo.absoluteFilePath())});
        return;
    }
#elif defined(Q_OS_LINUX)
    if (fileInfo.isFile()) {
        // Opens the desktop's file manager with the file selected (FileManager1 D-Bus interface,
        // falling back to opening the folder).
        KIO::highlightInFileManager({QUrl::fromLocalFile(fileInfo.absoluteFilePath())});
        return;
    }
#endif
    // The file itself cannot be selected: open its folder, or the closest parent that exists.
    QString folder = fileInfo.absolutePath();
    while (!folder.isEmpty() && !QFileInfo(folder).isDir()) {
        const QString parent = QFileInfo(folder).absolutePath();
        folder = (parent == folder) ? QString() : parent;
    }
    if (!folder.isEmpty())
        QDesktopServices::openUrl(QUrl::fromLocalFile(folder));
}

void LayerQtItem::refreshLayerFileStatus() {
    const QString path = layerFilePath();
    const bool pathChanged = path != m_fileStatusPath;
    if (pathChanged) {
        m_fileStatusPath = path;
        m_layerFileMissing = false; // unknown until checked, so no warning flashes meanwhile
        m_fileCheckClock.invalidate();
        Q_EMIT layerFileStatusChanged();
    }
    if (path.isEmpty() || m_fileCheckRunning)
        return;
    if (m_fileCheckClock.isValid() && m_fileCheckClock.elapsed() < 3000)
        return;

    m_fileCheckRunning = true;
    m_fileCheckClock.start();
    QPointer<LayerQtItem> guard(this);
    std::thread([guard, path]() mutable {
        const bool exists = QFileInfo::exists(path);
        if (QCoreApplication *app = QCoreApplication::instance()) {
            QMetaObject::invokeMethod(app, [guard = std::move(guard), path, exists]() {
                if (guard)
                    guard->applyLayerFileCheck(path, exists);
            }, Qt::QueuedConnection);
        }
    }).detach();
}

void LayerQtItem::applyLayerFileCheck(const QString &path, bool exists) {
    m_fileCheckRunning = false;
    if (path != m_fileStatusPath) {
        m_fileCheckClock.invalidate(); // stale: check the current path on the next tick
        return;
    }
    if (m_layerFileMissing != !exists) {
        m_layerFileMissing = !exists;
        Q_EMIT layerFileStatusChanged();
    }
}

QString LayerQtItem::layerError() const {
    if (!m_layer)
        return QString();
    const std::string err = m_layer->loadError();
    return err.empty() ? QString() : QString::fromStdString(err);
}

#ifdef DIRECTSHOW_SUPPORT
QString LayerQtItem::layerDirectShowPresetKey() const {
    if (m_layer && m_layer->type() == BaseLayer::DIRECTSHOW) {
        DirectShowLayer* directShowLayer = static_cast<DirectShowLayer*>(m_layer);
        return QString::fromStdString(directShowLayer->presetKey());
    }
    return QStringLiteral("");
}

void LayerQtItem::setLayerDirectShowPresetKey(QString key) {
    if (m_layer && m_layer->isEnabled() && m_layer->type() == BaseLayer::DIRECTSHOW) {
        DirectShowLayer* directShowLayer = static_cast<DirectShowLayer*>(m_layer);
        if (QString::fromStdString(directShowLayer->presetKey()) != key) {
            directShowLayer->setPresetKey(key.toStdString());
            Q_EMIT layerValueChanged();
            Q_EMIT layerNeedsSave();
        }
    }
}
#endif

#ifdef CAPTURE_SUPPORT
QString LayerQtItem::layerCapturePresetKey() const {
    if (m_layer && m_layer->type() == BaseLayer::CAPTURE)
        return QString::fromStdString(static_cast<CaptureLayer*>(m_layer)->presetKey());
    return QString();
}

void LayerQtItem::setLayerCapturePresetKey(QString key) {
    if (m_layer && m_layer->isEnabled() && m_layer->type() == BaseLayer::CAPTURE) {
        CaptureLayer* captureLayer = static_cast<CaptureLayer*>(m_layer);
        if (QString::fromStdString(captureLayer->presetKey()) != key) {
            captureLayer->setPresetKey(key.toStdString());
            Q_EMIT layerValueChanged();
            Q_EMIT layerNeedsSave();
        }
    }
}

QString LayerQtItem::layerCaptureStatus() const {
    if (m_layer && m_layer->type() == BaseLayer::CAPTURE)
        return QString::fromStdString(static_cast<CaptureLayer*>(m_layer)->statusText());
    return QString();
}
#endif

void LayerQtItem::handleWindowChanged(QQuickWindow *win) {
    if (m_connectedWindow && m_connectedWindow != win) {
        disconnect(m_connectedWindow, nullptr, this, nullptr);
        if (m_timer)
            disconnect(m_timer, nullptr, m_connectedWindow, nullptr);
    }
    m_connectedWindow = win;
    if (win) {
        connect(win, &QQuickWindow::beforeSynchronizing, this, &LayerQtItem::sync,
                static_cast<Qt::ConnectionType>(Qt::DirectConnection | Qt::UniqueConnection));
        connect(win, &QQuickWindow::sceneGraphInvalidated, this, &LayerQtItem::cleanup,
                static_cast<Qt::ConnectionType>(Qt::DirectConnection | Qt::UniqueConnection));
        win->setColor(Qt::black);

        if (m_timer == nullptr) {
            m_timer = new QTimer();
            m_timer->setInterval((1.0f / 60.0f) * 1000.0f);

            // Refresh the reported audio level for visualization (e.g. the meter in LayerView).
            connect(m_timer, &QTimer::timeout, this, [this] {
                const float level = layerAudioLevel();
                if (level != m_lastEmittedAudioLevel) {
                    m_lastEmittedAudioLevel = level;
                    Q_EMIT layerAudioLevelChanged();
                }
                // Audio tracks can appear after the view is open (live streams whose PMT
                // arrives late). Poll so the LayerView audio controls show up as soon as they exist.
                const bool hasAudio = layerHasAudio();
                if (hasAudio != m_lastEmittedHasAudio) {
                    m_lastEmittedHasAudio = hasAudio;
                    if (hasAudio)
                        loadTracks(); // refresh the model so countTracks()/track menu reflect the new tracks
                    Q_EMIT layerHasAudioChanged();
                }
                // Loader failures (bad URL, missing yt-dlp, ...) arrive asynchronously from the
                // mpv event thread. On nodes the NodeLoaderVerifier refreshes the load status;
                // on the master nothing else does, so refresh it here for mpv-based layers
                // (cheap, idempotent) and poll so the LayerView error overlay appears or
                // disappears without reopening the view.
                if (m_layer && (m_layer->type() == BaseLayer::STREAM
                                || m_layer->type() == BaseLayer::YOUTUBE
                                || m_layer->type() == BaseLayer::VIDEO
                                || m_layer->type() == BaseLayer::AUDIO)) {
                    m_layer->collectLoadStatus();
                }
                const bool hasError = layerHasError();
                const QString sourceDescription = layerSourceDescription();
                if (sourceDescription != m_lastEmittedSourceDescription) {
                    m_lastEmittedSourceDescription = sourceDescription;
                    Q_EMIT layerSourceDescriptionChanged();
                }
                const QString errorText = hasError ? layerError() : QString();
                if (hasError != m_lastEmittedHasError || errorText != m_lastEmittedError) {
                    m_lastEmittedHasError = hasError;
                    m_lastEmittedError = errorText;
                    Q_EMIT layerErrorChanged();
                }
                refreshLayerFileStatus();
#ifdef SHADER_LAYER
                // The file is read again when it changes, and can then have other parameters.
                const ShaderLayer *shader = asShaderLayer(m_layer);
                const quint64 shaderRevision = shader ? shader->shaderRevision() : 0;
                if (shaderRevision != m_lastEmittedShaderRevision) {
                    m_lastEmittedShaderRevision = shaderRevision;
                    Q_EMIT layerShaderChanged();
                    Q_EMIT layerShaderValuesChanged();
                }
                pollShaderSound();
#endif
#ifdef CAPTURE_SUPPORT
                const QString captureStatus = layerCaptureStatus();
                if (captureStatus != m_lastEmittedCaptureStatus) {
                    m_lastEmittedCaptureStatus = captureStatus;
                    Q_EMIT layerCaptureStatusChanged();
                }
#endif
            });

            m_timer->start();
        }
        connect(m_timer, &QTimer::timeout, win, &QQuickWindow::update, Qt::UniqueConnection);
    }
}

void LayerQtItem::cleanup() {
    delete m_renderer;
    m_renderer = nullptr;

    // Render thread: the GUI thread waits while the scene graph is invalidated, so only the
    // reference is dropped here (the tracks model and connections belong to the GUI thread).
    if (m_layer && m_ownsLayer) {
        m_layerRef.reset();
        m_layer = nullptr;
    }
}

class CleanupJob : public QRunnable {
public:
    CleanupJob(LayerQtOpenGLObject *renderer) : m_renderer(renderer) {}
    void run() override { delete m_renderer; }

private:
    LayerQtOpenGLObject *m_renderer;
};

void LayerQtItem::releaseResources() {
    window()->scheduleRenderJob(new CleanupJob(m_renderer), QQuickWindow::BeforeSynchronizingStage);
    m_renderer = nullptr;
}

LayerQtOpenGLObject::LayerQtOpenGLObject(QObject* parent)
    : QObject(parent), m_window(nullptr) {
}

LayerQtOpenGLObject::~LayerQtOpenGLObject() {
    delete m_program;
    delete m_postProgram;
    releaseLayer();
}

void LayerQtOpenGLObject::releaseLayer() {
    if (m_layerRef && !m_ownsLayer) {
        // A slide layer: its OpenGL objects belong to the context of the 3D view, not to this
        // window's, so it must not be destroyed here. Leave the last reference to the GUI thread.
        QMetaObject::invokeMethod(QCoreApplication::instance(), [layer = m_layerRef]() mutable { layer.reset(); },
                                  Qt::QueuedConnection);
    }
    m_layerRef.reset();
    m_layer = nullptr;
}

void LayerQtOpenGLObject::setWindowSize(const QSize &size) {
    m_windowSize = size;
}

void LayerQtOpenGLObject::setViewportSize(const QSize &size) {
    m_viewportSize = size;
}

void LayerQtOpenGLObject::setPosition(const QPoint &position) {
    m_position = position;
}

void LayerQtOpenGLObject::setWindow(QQuickWindow *window) {
    m_window = window;
}

void LayerQtOpenGLObject::setUpdateLayer(bool value) {
    m_updateLayer = value;
}

void LayerQtOpenGLObject::setItemVisible(bool visible) {
    m_itemVisible = visible;
    if (m_layer) {
        m_layer->setShouldUpdateFrame(visible);
    }
}

void LayerQtOpenGLObject::setOwnsLayer(bool ownsLayer) {
    m_ownsLayer = ownsLayer;
}

void LayerQtOpenGLObject::reportSwap() {
    // Slide layers already report their swap from the 3D view, once per presented frame.
    if (m_ownsLayer && m_layer && m_layer->isEnabled()) {
        m_layer->reportSwap();
    }
}

BaseLayer *LayerQtOpenGLObject::layer() {
    return m_layer;
}

void LayerQtOpenGLObject::setLayer(const std::shared_ptr<BaseLayer> &l) {
    if (l == m_layerRef)
        return;
    releaseLayer(); // m_ownsLayer still describes the previous layer here
    m_layerRef = l;
    m_layer = m_layerRef.get();
}

QPoint LayerQtOpenGLObject::viewOffset() {
    return m_viewOffset;
}

QSize LayerQtOpenGLObject::viewSize() {
    return m_viewSize;
}

void LayerQtOpenGLObject::calculateViewParameters() {
    int viewW = m_viewportSize.width();
    int viewH = m_viewportSize.height();
    int offsetX = 0;
    int offsetY = 0;
    float ratioViewport = static_cast<float>(viewW) / static_cast<float>(viewH);
    float ratioLayer = static_cast<float>(m_layer->width()) / static_cast<float>(m_layer->height());
    if (ratioLayer > ratioViewport) {
        // Use full width of viewport
        if (ratioLayer > 1.f) {
            viewH = static_cast<int>(static_cast<float>(m_viewportSize.width()) / ratioLayer);
        }
        else {
            viewH = static_cast<int>(static_cast<float>(m_viewportSize.width()) * ratioLayer);
        }
        offsetY = static_cast<int>(0.5f * (static_cast<float>(m_viewportSize.height() - viewH)));
    }
    else if (ratioLayer < ratioViewport) {
        // Use full height of viewport
        if (ratioLayer > 1.f) {
            viewW = static_cast<int>(static_cast<float>(m_viewportSize.height()) * ratioLayer);
        }
        else {
            viewW = static_cast<int>(static_cast<float>(m_viewportSize.height()) / ratioLayer);
        }
        offsetX = static_cast<int>(0.5f * (static_cast<float>(m_viewportSize.width() - viewW)));
    }

    if (offsetX != m_viewOffset.x() || offsetY != m_viewOffset.y()
        || viewW != m_viewSize.width() || viewH != m_viewSize.height()) {
        m_viewOffset.setX(offsetX);
        m_viewOffset.setY(offsetY);
        m_viewSize.setWidth(viewW);
        m_viewSize.setHeight(viewH);
        Q_EMIT viewChanged();
    }
}

void LayerQtItem::createLayer(int type, QString filepath){
    BaseLayer* newLayer = BaseLayer::createLayer(true, type, get_proc_address_qopengl_v1, get_proc_address_qopengl_v2);
    newLayer->setFilePath(filepath.toStdString());
    // Default the no-signal image on when one is configured for this layer type.
    bool useNoSignalImage = false;
#ifdef CAPTURE_SUPPORT
    useNoSignalImage |= type == BaseLayer::CAPTURE && !ImageSettings::noSignalImageForCapture().isEmpty();
#endif
#ifdef DIRECTSHOW_SUPPORT
    useNoSignalImage |= type == BaseLayer::DIRECTSHOW && !ImageSettings::noSignalImageForDirectShow().isEmpty();
#endif
    if (useNoSignalImage)
        newLayer->setUseNoSignalImage(true);
    newLayer->initialize();

    // The renderer keeps the previous layer alive until the next sync.
    setCurrentLayer(makeLayerPtr(newLayer), true);
}

void LayerQtItem::start() {
    if (m_layer) {
        if (m_layer->type() == BaseLayer::CONTROL || m_layer->type() == BaseLayer::REST || m_layer->type() == BaseLayer::TCP) {
            m_layer->start();
        } else if (m_ownsLayer) {
            m_layer->setShouldUpdate(true);
            m_layer->start();
        }
    }
}

void LayerQtItem::stop() {
    if (m_layer) {
        if (m_layer->type() == BaseLayer::CONTROL || m_layer->type() == BaseLayer::REST || m_layer->type() == BaseLayer::TCP) {
            m_layer->stop();
        } else if (m_ownsLayer) {
            m_layer->setShouldUpdate(false);
            m_layer->stop();
        }
    }
}

void LayerQtItem::sync() {
    if (!m_renderer) {
        m_renderer = new LayerQtOpenGLObject();
        connect(window(), &QQuickWindow::beforeRendering, m_renderer, &LayerQtOpenGLObject::init, Qt::DirectConnection);
        connect(window(), &QQuickWindow::beforeRenderPassRecording, m_renderer, &LayerQtOpenGLObject::paint, Qt::DirectConnection);
        connect(window(), &QQuickWindow::frameSwapped, m_renderer, &LayerQtOpenGLObject::reportSwap, Qt::DirectConnection);
        connect(m_renderer, &LayerQtOpenGLObject::viewChanged, this, &LayerQtItem::updateView);
        connect(m_renderer, &LayerQtOpenGLObject::colorPicked, this, &LayerQtItem::colorPicked);
    }
    m_renderer->setShowPostEffects(m_showPostEffects);
    m_renderer->setLayer(m_layerRef);
    m_renderer->setWindowSize(window()->size() * window()->devicePixelRatio());
    m_renderer->setViewportSize(this->size().toSize() * window()->devicePixelRatio());
    m_renderer->setPosition(this->position().toPoint());
    m_renderer->setWindow(window());
    m_renderer->setUpdateLayer(m_updatingLayer);
    m_renderer->setItemVisible(isVisible());
    m_renderer->setOwnsLayer(m_ownsLayer);

    if (m_layer) {
        if (m_layer->type() == BaseLayer::LayerType::VIDEO || m_layer->type() == BaseLayer::LayerType::AUDIO
            || m_layer->type() == BaseLayer::LayerType::YOUTUBE) {
            Q_EMIT layerPositionChanged();
        }
    }
}

void LayerQtOpenGLObject::init() {
    if (!m_program) {
        QSGRendererInterface *rif = m_window->rendererInterface();
        Q_ASSERT(rif->graphicsApi() == QSGRendererInterface::OpenGL);

        QOpenGLContext* ctx = QOpenGLContext::currentContext();
        if (!ctx)
            return;

        // Point the private window at the same OpenGL context that is current on
        // the parent window's render thread. This guarantees that any GL objects
        // (textures, FBOs) created inside update() share the same namespace as
        // LayerQtOpenGLObject and LayersRendererQtOpenGLObject, which are also
        // driven by beforeRendering of the same parent window.
        m_window->setGraphicsDevice(QQuickGraphicsDevice::fromOpenGLContext(ctx));

        initializeOpenGLFunctions();

        // The plain program shows the texture as is. The post effects one is only used while
        // the layer has post effects to preview, over a checkerboard where they make it transparent.
        auto createProgram = [](bool postEffects) {
            auto *program = new QOpenGLShaderProgram();
            program->addCacheableShaderFromSourceCode(QOpenGLShader::Vertex, R"(
#version 460 core
in vec3 vertices;
in vec2 texcoords;
out vec2 coords;
out vec2 localCoords;
uniform bool flipY;
void main() {
    gl_Position = vec4(vertices, 1.0);
    localCoords = texcoords;
    coords = flipY ? vec2(texcoords.x, 1.0-texcoords.y) : texcoords;
}
)");
            program->addCacheableShaderFromSourceCode(QOpenGLShader::Fragment, QByteArray(R"(
#version 460 core
in vec2 coords;
in vec2 localCoords;
uniform sampler2D tex;
out vec4 out_color;
)") + cplay::anim::postGlsl(postEffects) + (postEffects ? R"(
void main() {
    vec4 c = cplayPost(coords, localCoords);
    vec2 cell = floor(gl_FragCoord.xy / 10.0);
    vec3 bg = mod(cell.x + cell.y, 2.0) < 1.0 ? vec3(0.32) : vec3(0.48);
    out_color = vec4(mix(bg, c.rgb, clamp(c.a, 0.0, 1.0)), 1.0);
}
)" : R"(
void main() {
    out_color = cplayPost(coords, localCoords);
}
)"));
            program->bindAttributeLocation("vertices", 0);
            program->bindAttributeLocation("texcoords", 1);
            program->link();
            return program;
        };
        m_program = createProgram(false);
        m_postProgram = createProgram(true);

        constexpr std::array<const float, 36> QuadVerts = {
            //     x     y     z      u    v      r    g    b    a
            -1.f, -1.f, -1.f, 0.f, 0.f, 1.f, 1.f, 1.f, 1.f,
            1.f, -1.f, -1.f, 1.f, 0.f, 1.f, 1.f, 1.f, 1.f,
            -1.f, 1.f, -1.f, 0.f, 1.f, 1.f, 1.f, 1.f, 1.f,
            1.f, 1.f, -1.f, 1.f, 1.f, 1.f, 1.f, 1.f, 1.f};

        m_vao.create();
        m_vao.bind();
        // setting up buffers
        m_vbo.create();
        m_vbo.setUsagePattern(QOpenGLBuffer::StaticDraw);
        m_vbo.bind();
        m_vbo.allocate(QuadVerts.data(), 36 * sizeof(float));

        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 9 * sizeof(float), nullptr);

        glEnableVertexAttribArray(1);
        glVertexAttribPointer(
            1,
            2,
            GL_FLOAT,
            GL_FALSE,
            9 * sizeof(float),
            reinterpret_cast<void *>(3 * sizeof(float)));

        glEnableVertexAttribArray(2);
        glVertexAttribPointer(
            2,
            4,
            GL_FLOAT,
            GL_FALSE,
            9 * sizeof(float),
            reinterpret_cast<void *>(5 * sizeof(float)));

        m_vao.release();
    }
}

void LayerQtOpenGLObject::paint() {
    if (!m_layer || !m_layer->isEnabled() || !m_itemVisible || !m_program) {
        return;
    }

    m_window->beginExternalCommands();
   
    // If layered not own, update is handled in the layermodel by it's owner
    if(m_ownsLayer) {
        m_layer->update();
    }

    if (!m_layer->ready()) {
        m_window->endExternalCommands();
        return;
    }

    if (m_ownsLayer) {
        if (m_layer->shouldUpdate() && m_layer->pause()) {
            m_layer->enableAudio(AudioSettings::enableAudioOnMaster());
            m_layer->start();
        }
        if (!m_layer->shouldUpdate() && !m_layer->pause()) {
            m_layer->stop();
        }
    }

    calculateViewParameters();

    const cplay::anim::PostEffects &fx = m_layer->postEffects();
    const bool showFx = m_showPostEffects && fx.active();
    QOpenGLShaderProgram *program = showFx ? m_postProgram : m_program;

    program->bind();

    program->enableAttributeArray(0);

    glActiveTexture(GL_TEXTURE1);
    // Held until the draw is issued, so the render thread of the 3D view does not write into it meanwhile.
    const unsigned int textureId = m_layer->acquireTextureForRead();
    glBindTexture(GL_TEXTURE_2D, textureId);

    program->setUniformValue("tex", 1);
    program->setUniformValue("flipY", (m_layer->renderFlipY() ? 1 : 0 ));
    if (showFx) {
        const auto params = fx.packParams();
        program->setUniformValue("postFlags", static_cast<GLint>(fx.enabled));
        program->setUniformValueArray("postParams", &params[0].x, cplay::anim::PostEffects::ParamCount, 4);
    }

    glViewport(m_viewOffset.x(), m_viewOffset.y(), m_viewSize.width(), m_viewSize.height());

    glDisable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    m_vao.bind();

    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    m_layer->releaseTextureForRead(textureId);

    m_vao.release();

    program->disableAttributeArray(0);
    program->release();

    glDisable(GL_BLEND);

    readPendingColorPick();

    m_window->endExternalCommands();

    glViewport(0, 0, m_windowSize.width(), m_windowSize.height());

#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
    m_window->resetOpenGLState();
#endif
}

void LayerQtOpenGLObject::setShowPostEffects(bool show) {
    m_showPostEffects = show;
}

void LayerQtOpenGLObject::requestColorPick(const QPointF &uv) {
    std::lock_guard<std::mutex> lock(m_pickMutex);
    m_pickUv = uv;
    m_pickPending = true;
}

void LayerQtOpenGLObject::readPendingColorPick() {
    QPointF uv;
    {
        std::lock_guard<std::mutex> lock(m_pickMutex);
        if (!m_pickPending)
            return;
        m_pickPending = false;
        uv = m_pickUv;
    }

    QOpenGLContext *ctx = QOpenGLContext::currentContext();
    auto *gl = ctx ? QOpenGLVersionFunctionsFactory::get<QOpenGLFunctions_4_5_Core>(ctx) : nullptr;
    const GLuint tex = m_layer->textureId();
    if (!gl || tex == 0 || !gl->initializeOpenGLFunctions())
        return;

    GLint w = 0;
    GLint h = 0;
    gl->glGetTextureLevelParameteriv(tex, 0, GL_TEXTURE_WIDTH, &w);
    gl->glGetTextureLevelParameteriv(tex, 0, GL_TEXTURE_HEIGHT, &h);
    if (w <= 0 || h <= 0)
        return;

    // Average a small neighbourhood, so one noisy camera pixel does not decide the color.
    constexpr int Radius = 2;
    const int cx = std::clamp(static_cast<int>(uv.x() * w), 0, w - 1);
    const int cy = std::clamp(static_cast<int>(uv.y() * h), 0, h - 1);
    const int x0 = std::max(cx - Radius, 0);
    const int y0 = std::max(cy - Radius, 0);
    const int rw = std::min(cx + Radius, w - 1) - x0 + 1;
    const int rh = std::min(cy + Radius, h - 1) - y0 + 1;
    std::vector<float> pixels(static_cast<size_t>(rw) * rh * 4, 0.f);
    while (gl->glGetError() != GL_NO_ERROR) {}
    gl->glPixelStorei(GL_PACK_ALIGNMENT, 4);
    gl->glGetTextureSubImage(tex, 0, x0, y0, 0, rw, rh, 1, GL_RGBA, GL_FLOAT,
                             static_cast<GLsizei>(pixels.size() * sizeof(float)), pixels.data());
    if (gl->glGetError() != GL_NO_ERROR)
        return;

    double rgb[3] = {0.0, 0.0, 0.0};
    for (size_t i = 0; i < pixels.size(); i += 4) {
        for (int c = 0; c < 3; ++c)
            rgb[c] += pixels[i + c];
    }
    const double n = static_cast<double>(rw * rh);
    Q_EMIT colorPicked(QColor::fromRgbF(static_cast<float>(std::clamp(rgb[0] / n, 0.0, 1.0)),
                                        static_cast<float>(std::clamp(rgb[1] / n, 0.0, 1.0)),
                                        static_cast<float>(std::clamp(rgb[2] / n, 0.0, 1.0))));
}

bool LayerQtItem::colorPickActive() const {
    return m_colorPickActive;
}

void LayerQtItem::setColorPickActive(bool active) {
    if (m_colorPickActive == active)
        return;
    m_colorPickActive = active;
    Q_EMIT colorPickActiveChanged();
}

bool LayerQtItem::showPostEffects() const {
    return m_showPostEffects;
}

void LayerQtItem::setShowPostEffects(bool show) {
    if (m_showPostEffects == show)
        return;
    m_showPostEffects = show;
    Q_EMIT showPostEffectsChanged();
}

void LayerQtItem::pickColor(qreal x, qreal y) {
    if (!m_renderer || !m_layer || m_viewSize.width() <= 0 || m_viewSize.height() <= 0)
        return;
    const qreal u = (x - m_viewOffset.x()) / m_viewSize.width();
    // The view is top-left based; the texture bottom-left, unless the layer is flipped.
    const qreal fromTop = (y - m_viewOffset.y()) / m_viewSize.height();
    if (u < 0.0 || u > 1.0 || fromTop < 0.0 || fromTop > 1.0)
        return;
    m_renderer->requestColorPick(QPointF(u, m_layer->renderFlipY() ? fromTop : 1.0 - fromTop));
    if (window())
        window()->update();
}

QString LayerQtItem::layerCaptureTargetNode() const {
    return m_layer ? QString::fromStdString(m_layer->targetNode()) : QString();
}

void LayerQtItem::setLayerCaptureTargetNode(QString role) {
    if (m_layer && m_layer->isEnabled() && QString::fromStdString(m_layer->targetNode()) != role) {
        m_layer->setTargetNode(role.toStdString());
        Q_EMIT layerValueChanged();
        Q_EMIT layerNeedsSave();
    }
}
