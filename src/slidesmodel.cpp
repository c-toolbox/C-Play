/*
 * SPDX-FileCopyrightText:
 * 2024-2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "slidesmodel.h"
#include "animation/effectpaste.h"
#include "layersmodel.h"
#include "locationsettings.h"
#include "presentationsettings.h"
#include "presentationtimelinemodel.h"
#include "layers/baselayer.h"
#ifdef PDF_SUPPORT
#include "layers/pdflayer.h"
#endif
#ifdef WEB_LAYER
#include "layers/weblayer.h"
#endif
#include "utils/listtext.h"
#include "utils/autosave.h"
#include "utils/documentvalidation.h"
#include "utils/jsonfile.h"
#include "utils/rowmove.h"
#include "utils/pathutils.h"
#include "utils/textencoding.h"
#include "utils/texturesubdivision.h"
#ifdef CAPTURE_SUPPORT
#include <chrono>
#include <thread>
#include <capture/capturelayer.h>
#endif
#include "utils/gpuplayerslots.h"
#include "utils/separatecopy.h"
#include <sgct/config.h>
#include <sgct/clustermanager.h>
#include <sgct/log.h>
#include <sgct/node.h>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QSaveFile>
#include <QScopedValueRollback>
#include <QTimer>
#include <QThread>

#include <algorithm>
#include <bit>
#include <format>
#include <functional>
#include <map>
#include <utility>

SlideVisibilityModel::SlideVisibilityModel(QList<QSharedPointer<LayersModel>>* slideList, QObject* parent)
    : QAbstractTableModel(parent), m_slideList(slideList){
    resetTable();
}

SlideVisibilityModel::~SlideVisibilityModel() {
}

int SlideVisibilityModel::rowCount(const QModelIndex &parent) const {
    if (parent.isValid())
        return 0;

    return static_cast<int>(m_visibilityLayers.size());
}

int SlideVisibilityModel::columnCount(const QModelIndex &parent) const {
    if (parent.isValid() || !m_slideList)
        return 0;

    //Column = Slides
    return static_cast<int>(m_slideList->size());
}

QVariant SlideVisibilityModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || !m_slideList || index.row() < 0 || index.column() < 0
        || index.row() >= static_cast<int>(m_visibilityLayers.size())
        || index.column() >= m_slideList->size()) {
        return QVariant();
    }

    //Rows = Layers
    //Column = Slides

    switch (role) {
    case DisplayRole:
        return QString(QStringLiteral("%1")).arg(calculateLocalIndex(index.column(), index.row()));
    case ColorRole:
        return cellColor(index.column(), index.row());
    case TextRole:
        return cellText(index.column(), index.row());
    case TimelineRole:
        return cellAnimated(index.column(), index.row());
    default:
        break;
    }

    return QVariant();
}

QVariant SlideVisibilityModel::headerData(int section, Qt::Orientation orientation, int role) const {
    if (role != Qt::DisplayRole || !m_slideList) {
        return QVariant();
    }

    if (orientation == Qt::Horizontal) {
        if(section >= 0 && section < m_slideList->size())
            return QString(QStringLiteral("%1")).arg(m_slideList->at(section)->getLayersName());
        else
            return QString(QStringLiteral("%1")).arg(section+1);
    }
    else if (orientation == Qt::Vertical) {
        //Count until we find correct layer
        int layerNum = 0;
        for (auto s : *m_slideList) {
            const Layers& slideLayers = s->getLayers();
            for (auto layer : slideLayers) {
                if (section == layerNum) {
                    return QString(QStringLiteral("%1")).arg(QString::fromStdString(layer.first->title()));
                }
                layerNum++;
            }
        }

        return QString(QStringLiteral("%1")).arg(section+1);
    }
    return QVariant();
}

QHash<int, QByteArray> SlideVisibilityModel::roleNames() const {
    QHash<int, QByteArray> roles;
    roles[DisplayRole] = "display";
    roles[ColorRole] = "color";
    roles[TextRole] = "text";
    roles[TimelineRole] = "timeline";
    return roles;
}

std::vector<std::pair<BaseLayer*, int>> SlideVisibilityModel::getLayersVisibility(int slideIdx) {
    std::vector<std::pair<BaseLayer*, int>> layersOperationsInSlide;
    if (!m_slideList || slideIdx < 0 || slideIdx >= m_slideList->size())
        return layersOperationsInSlide;

    int columns = static_cast<int>(m_slideList->size());
    for (int row = 0; row < static_cast<int>(m_visibilityLayers.size()); row++) {
        int keepIdx = (row * columns) + slideIdx;
        if (keepIdx >= 0 && keepIdx < static_cast<int>(m_keepVisibilityMatrix.size()) && m_visibilityLayers[row])
            layersOperationsInSlide.push_back(std::make_pair(m_visibilityLayers[row], m_keepVisibilityMatrix[keepIdx]));
    }

    return layersOperationsInSlide;
}

void SlideVisibilityModel::cellClicked(int column, int row) {
    if (!m_slideList || column < 0 || row < 0 || column >= m_slideList->size()
        || row >= static_cast<int>(m_visibilityLayers.size()))
        return;

    BaseLayer* foundLayer = findLayer(row);
    if (foundLayer) {
        // Calculate local index
        int localIndex = calculateLocalIndex(column, row, true);
        if (localIndex >= 0) {
            int currentKVS = foundLayer->keepVisibilityForNumSlides();
            foundLayer->setKeepVisibilityForNumSlides(localIndex);

            int maxColumns = m_slideList->size()-1;
            int lowIdx = 0;
            int highIdx = maxColumns;
            if (localIndex > currentKVS) {
                lowIdx = std::max(column - localIndex, 0);
                highIdx = std::min(column + localIndex + 1, maxColumns);
            }
            else {
                lowIdx = std::max(column - localIndex, 0);
                highIdx = std::min(column + currentKVS + 1, maxColumns);
            }
            Q_EMIT dataChanged(index(row, lowIdx), index(row, highIdx));
            if (localIndex != currentKVS)
                Q_EMIT keepVisibilityChanged(foundLayer);
        }
    }
}

bool SlideVisibilityModel::setKeepVisibility(BaseLayer *layer, int k) {
    if (!m_slideList || !layer)
        return false;
    for (int row = 0; row < static_cast<int>(m_visibilityLayers.size()); ++row) {
        if (m_visibilityLayers[row] != layer || row >= static_cast<int>(m_layerOwnerSlide.size()))
            continue;
        const int column = std::clamp(m_layerOwnerSlide[row] + std::max(0, k), 0,
                                      static_cast<int>(m_slideList->size()) - 1);
        cellClicked(column, row);
        return true;
    }
    return false;
}

void SlideVisibilityModel::resetTable() {
    beginResetModel();

    if (!m_slideList) {
        m_keepVisibilityMatrix.clear();
        m_visibilityLayers.clear();
        m_layerOwnerSlide.clear();
        endResetModel();
        return;
    }

    // Calculate the table/matrix for visibility of layers across slides
    std::vector<int> newKeepVisibilityMatrix;

    // Below vector contains all layers, in order from first to last slide.
    std::vector<BaseLayer*> newVisibilityLayers;

    // Track which slide index owns each layer row
    std::vector<int> newLayerOwnerSlide;

    // Negative number if column number is before the layer owner (the slide it is own by)
    // 0 if the column number equals the layer owner
    // Positive number for large then the layer owner
    
    //Column = Slides
    int columns = m_slideList->size();

    //Rows = Layers
    // Iterate a const view: non-const QList::begin()/end() detach independently, and the
    // render thread may snapshot (share) the list between those calls, which leaves
    // begin/end pointing into different buffers and reads garbage QSharedPointers.
    const QList<QSharedPointer<LayersModel>> slides = separateCopy(*m_slideList);
    int slideIdx = 0;
    for (const auto& s : slides) {
        const Layers& slideLayers = s->getLayers();
        for (auto layer : slideLayers) {
            newVisibilityLayers.push_back(layer.first.get());
            newLayerOwnerSlide.push_back(slideIdx);
        }
        slideIdx++;
    }
    int rows = static_cast<int>(newVisibilityLayers.size());

    //Fill matrix
    newKeepVisibilityMatrix.reserve(static_cast<size_t>(rows) * static_cast<size_t>(columns));
    for (int row = 0; row < rows; row++) {
        for (int column = 0; column < columns; column++)
            newKeepVisibilityMatrix.push_back(column - newLayerOwnerSlide[row]);
    }

    m_keepVisibilityMatrix = newKeepVisibilityMatrix;
    m_visibilityLayers = newVisibilityLayers;
    m_layerOwnerSlide = newLayerOwnerSlide;

    endResetModel();
}

BaseLayer* SlideVisibilityModel::findLayer(int row) {
    int layerNum = 0;
    const QList<QSharedPointer<LayersModel>> slides = separateCopy(*m_slideList);
    for (const auto& s : slides) {
        const Layers& slideLayers = s->getLayers();
        for (auto layer : slideLayers) {
            if (row == layerNum && layer.first) {
                return layer.first.get();
            }
            layerNum++;
        }
    }
    return nullptr;
}

int SlideVisibilityModel::calculateLocalIndex(int column, int row, bool ignoreKeepValue) const {
    if (!m_slideList || column < 0 || row < 0)
        return -1;

    // Negative number if column number is before the layer owner (the slide it is own by)
    // 0 if the column number equals the layer owner
    // Positive number for large then the layer owner

    int layerNum = 0;
    int slideNum = 0;
    for (auto s : *m_slideList) {
        const Layers& slideLayers = s->getLayers();
        for (auto layer : slideLayers) {
            if (row == layerNum) {
                if (!layer.first)
                    return -1;
                if(ignoreKeepValue)
                    return column - slideNum;
                else
                    return column - slideNum - layer.first->keepVisibilityForNumSlides();
            }
            layerNum++;
        }
        slideNum++;
    }

    return column - slideNum;
}

QString SlideVisibilityModel::cellColor(int column, int row) const {
    // Negative number = grey
    // First zero, where visibility starts = green (or cyan if timeline keyframes)
    // Other zeros, still visible = white (or cyan if that slide animates the layer)
    // One, where layer fade = red
    // Positive value above one = black

    if (!m_slideList || column < 0 || row < 0 || column >= m_slideList->size()
        || row >= static_cast<int>(m_visibilityLayers.size()))
        return QStringLiteral("grey");

    int keepIdx = (row * m_slideList->size()) + column;

    if(keepIdx < 0 || keepIdx >= static_cast<int>(m_keepVisibilityMatrix.size()) || !m_visibilityLayers[row])
        return QStringLiteral("grey");

    int val = m_keepVisibilityMatrix[keepIdx];

    if (val == 0) {
        if (cellAnimated(column, row))
            return QStringLiteral("cyan");
        return QStringLiteral("green");
    }
    else if (val < 0) {
        return QStringLiteral("grey");
    }

    val -= m_visibilityLayers[row]->keepVisibilityForNumSlides();
    if (val <= 0) {
        if (cellAnimated(column, row))
            return QStringLiteral("cyan");
        return QStringLiteral("white");
    }
    else if (val == 1) {
        return QStringLiteral("red");
    }
    else {
        return QStringLiteral("black");
    }
}

QString SlideVisibilityModel::cellText(int column, int row) const {
    int keepIdx = m_slideList ? (row * m_slideList->size()) + column : -1;

    if (!m_slideList || column < 0 || row < 0 || column >= m_slideList->size()
        || keepIdx < 0 || keepIdx >= static_cast<int>(m_keepVisibilityMatrix.size())
        || row >= static_cast<int>(m_visibilityLayers.size()) || !m_visibilityLayers[row])
        return QStringLiteral("");

    int val = m_keepVisibilityMatrix[keepIdx];
    if(val == 0) {
        if (cellAnimated(column, row))
            return QStringLiteral("Timeline Intro");
        return QStringLiteral("0% -> 100%");
    }
    else if (val < 0)
        return QStringLiteral("");

    val -= m_visibilityLayers[row]->keepVisibilityForNumSlides();
    if (val <= 0) {
        // Kept from an earlier slide: listed as a reference in this slide.
        if (cellAnimated(column, row))
            return QStringLiteral("Ref. Timeline");
        return QStringLiteral("Ref. 100%");
    }
    else if (val == 1) {
        // The last slide showing the layer runs its exit.
        if (cellAnimated(column - 1, row))
            return QStringLiteral("Timeline Outro");
        return QStringLiteral("100% -> 0%");
    }
    else {
        return QStringLiteral("");
    }
}

bool SlideVisibilityModel::cellAnimated(int column, int row) const {
    if (!m_slideList || row < 0 || row >= static_cast<int>(m_layerOwnerSlide.size())
        || row >= static_cast<int>(m_visibilityLayers.size())
        || column < 0 || column >= m_slideList->size() || !m_slideList->at(column))
        return false;

    // A timeline slide plays its whole timeline over its own layers; otherwise a slide
    // only animates the layers it has effects (or a track) for.
    const LayersModel *slide = m_slideList->at(column).get();
    if (m_layerOwnerSlide[row] == column && slide->getHasTimeline())
        return slide->hasTimelineKeyframes();
    return slide->hasTrackForLayer(m_visibilityLayers[row]);
}

SlidesModel::SlidesModel(QObject *parent)
    : QAbstractListModel(parent),
    m_masterSlide(new LayersModel(this)),
    m_dummySlide(new LayersModel(this))
    , m_visibilityModel(new SlideVisibilityModel(&m_slides, this))
    , m_slideFadeTime(0)
    , m_slidesName(QStringLiteral(""))
    , m_slidesPath(QStringLiteral("")) {
    m_masterSlide->setLayersName(QStringLiteral("Master"));
    m_masterSlide->setHierarchy(BaseLayer::LayerHierarchy::BACK);
    m_masterSlide->setLayersCanBeLocked(true);
    m_dummySlide->setLayersEnabled(false);
    m_preloadLayers = PresentationSettings::preLoadLayers();
    m_clearCopyTimer = new QTimer(this);
    m_clearCopyTimer->setInterval(30000);
    m_clearCopyTimer->setSingleShot(true);
    connect(m_clearCopyTimer, &QTimer::timeout, this, &SlidesModel::clearCopyLayer);
    m_autosaveTimer = new QTimer(this);
    m_autosaveTimer->setInterval(Autosave::intervalMs);
    m_autosaveTimer->setSingleShot(true);
    connect(m_autosaveTimer, &QTimer::timeout, this, &SlidesModel::autosave);
    auto *releaseTimer = new QTimer(this);
    connect(releaseTimer, &QTimer::timeout, this, &SlidesModel::releaseDistantPlayers);
    releaseTimer->start(500);
    // Not restarted by further edits, so continuous edits are still autosaved regularly.
    // The timer as context queues the start when the flag is set from the render thread.
    connect(this, &SlidesModel::slidesNeedsSaveChanged, m_autosaveTimer, [this]() {
        if (m_slidesNeedsSave && !m_autosaveTimer->isActive())
            m_autosaveTimer->start();
    });
    // Edits since the last autosave are written on exit, before the slides are cleared for shutdown.
    connect(QCoreApplication::instance(), &QCoreApplication::aboutToQuit, this, [this]() {
        if (m_autosaveTimer->isActive()) {
            m_autosaveTimer->stop();
            autosave();
        }
    });
    connect(this, &SlidesModel::slideModelChanged, this, &SlidesModel::rebuildReferences);
    connect(this, &SlidesModel::slideModelChanged, m_visibilityModel, &SlideVisibilityModel::resetTable);
    connect(this, &SlidesModel::triggeredSlideChanged, this, &SlidesModel::updateRemainingAnimationSteps);
    m_autoAdvanceTimer = new QTimer(this);
    m_autoAdvanceTimer->setInterval(50);
    connect(m_autoAdvanceTimer, &QTimer::timeout, this, &SlidesModel::onAutoAdvanceTick);
    connect(this, &SlidesModel::triggeredSlideChanged, this, [this]() {
        // Triggering the same slide again can fade it out or restart it.
        m_autoAdvanceHold.invalidate();
        updateAutoAdvance();
    });
    connect(this, &SlidesModel::slideModelChanged, this, &SlidesModel::updateAutoAdvance);
    connect(this, &SlidesModel::selectedSlideChanged, this, &SlidesModel::updateRemainingAnimationSteps);
    connect(this, &SlidesModel::slideModelChanged, this, &SlidesModel::updateRemainingAnimationSteps);
    connect(m_visibilityModel, &SlideVisibilityModel::keepVisibilityChanged, this, [this](BaseLayer *layer) {
        rebuildReferences();
        updateReferenceOutroFades(layer);
        setSlidesNeedsSave(true);
    });
    connect(m_masterSlide, &LayersModel::layersNeedsSaveChanged, this, &SlidesModel::setLayersNeedsSave);
    // Media visibility changes are ignored while the master is skipped, so catch up when it returns.
    connect(m_masterSlide, &LayersModel::slideSkippedChanged, this, [this]() {
        if (!m_masterSlide->slideSkipped() && m_lastMediaVisibility >= 0)
            checkMasterLayersRunBasedOnMediaVisibility(m_lastMediaVisibility);
    });
    // Media visibility only controls master BACK layers. A layer moved to FRONT gets back
    // what media visibility took from it, a layer moved to BACK follows media visibility.
    connect(m_masterSlide, &LayersModel::layerHierarchyChanged, this, [this](int ownIdx) {
        if (m_masterSlide->slideSkipped() || m_lastMediaVisibility < 0)
            return;
        const Layers& slideLayers = m_masterSlide->getLayers();
        if (ownIdx < 0 || ownIdx >= slideLayers.size() || !slideLayers[ownIdx].first)
            return;
        auto layer = slideLayers[ownIdx].first;
        if (layer->hierarchy() == BaseLayer::LayerHierarchy::BACK) {
            checkMasterLayersRunBasedOnMediaVisibility(m_lastMediaVisibility);
        }
        else if (PresentationSettings::mediaVisibilityControlMasterLayers()) {
            layer->setAlpha(1.f);
            m_masterSlide->updateLayer(ownIdx);
        }
        else if (m_lastMediaVisibility == 100 && layer->alpha() > 0.f && layer->pause()) {
            layer->requestStart();
        }
    });
#ifdef WEB_LAYER
    QPointer<SlidesModel> self(this);
    WebLayer::setPageSlideStepHandler([self](uint64_t webLayerId, bool forward) {
        if (self)
            self->onWebPageSlideStep(webLayerId, forward);
    });
#endif
    m_timelineModel = new PresentationTimelineModel(this, this);
}

SlidesModel::~SlidesModel() {
#ifdef WEB_LAYER
    WebLayer::setPageSlideStepHandler({});
#endif
    clearAllForShutdown();
    m_slides.clear();
    delete m_masterSlide;
    delete m_dummySlide;
    delete m_visibilityModel;
}

int SlidesModel::rowCount(const QModelIndex &parent) const {
    if (parent.isValid())
        return 0;

    return m_slides.size();
}

QVariant SlidesModel::data(const QModelIndex &index, int role) const {
    if (!index.isValid() || m_slides.empty())
        return QVariant();

    const int row = index.row();
    if (row < 0 || row >= m_slides.size() || !m_slides[row])
        return QVariant();

    auto slideItem = m_slides.at(row);

    switch (role) {
    case NameRole:
        return QVariant(slideItem->getLayersName());
    case PathRole:
        return QVariant(slideItem->getLayersPath());
    case LayersRole:
        return QVariant(slideItem->numberOfLayers());
    case RefsRole:
        return QVariant(slideItem->numberOfReferences());
    case LayerMinStatusRole:
        return QVariant(slideItem->minLayerStatus());
    case LayerMaxStatusRole:
        return QVariant(slideItem->maxLayerStatus());
    case LockedRole:
        return QVariant(slideItem->getLayersCanBeLocked());
    case LockedCountRole:
        return QVariant(slideItem->getLockedLayerCount());
    case VisibilityRole: {
        // The timeline position tells the visibility of a running timeline or exit; every tick
        // and stop sets the slide visibility as well. A slide left without an exit stays at the
        // end of its intro, while the fade in of the triggered slide (or its own fade out) sets
        // its visibility.
        const bool timelineShown = slideItem->timelineRunning() || slideItem->outroRunning();
        int tlVis = timelineShown ? slideTimelineVisibility(index.row()) : -1;
        if (tlVis >= 0)
            return QVariant(tlVis);
        return QVariant(slideItem->getLayersVisibility());
    }
    case SkippedRole:
        return QVariant(slideItem->slideSkipped());
    }

    return QVariant();
}

QHash<int, QByteArray> SlidesModel::roleNames() const {
    QHash<int, QByteArray> roles;
    roles[NameRole] = "name";
    roles[PathRole] = "filepath";
    roles[LayersRole] = "layers";
    roles[RefsRole] = "refs";
    roles[LayerMinStatusRole] = "layerminstatus";
    roles[LayerMaxStatusRole] = "layermaxstatus";
    roles[LockedRole] = "locked";
    roles[LockedCountRole] = "countlocked";
    roles[VisibilityRole] = "visibility";
    roles[SkippedRole] = "skipped";
    return roles;
}

int SlidesModel::numberOfSlides() {
    return m_slides.size();
}

bool SlidesModel::needsSync() {
    return m_syncRequest.pending();
}

void SlidesModel::setNeedsSync(bool value) {
    if (value) {
        setNeedSync();
    }
    else {
        m_syncRequest.clear();
    }
    Q_EMIT needsSyncChanged();
}

void SlidesModel::markAllLayersNeedSync() {
    std::lock_guard<std::recursive_mutex> lock(m_slidesMutex);
    for (auto& slide : m_slides) {
        if (slide)
            slide->markAllLayersNeedSync();
    }
}

bool SlidesModel::preLoadLayers() {
    return m_preloadLayers;
}

void SlidesModel::setPreLoadLayers(bool value) {
    m_preloadLayers = value;
    setNeedSync();
    Q_EMIT preLoadLayersChanged();
}

int SlidesModel::selectedSlideIdx() {
    return m_selectedSlideIdx;
}

void SlidesModel::setSelectedSlideIdx(int value) {
    m_previousSelectedSlideIdx = m_selectedSlideIdx;
    m_selectedSlideIdx = std::max(value, -1);
    if (m_selectedSlideIdx >= 0 && m_selectedSlideIdx < numberOfSlides()) {
        for (auto layer : m_slides[m_selectedSlideIdx]->getLayers()) {
            if (layer.first)
                layer.first->setShouldPreLoad(true);
        }
    }
    else if (m_selectedSlideIdx == -1) {
        for (auto layer : m_masterSlide->getLayers()) {
            if (layer.first)
                layer.first->setShouldPreLoad(true);
        }
    }
    Q_EMIT selectedSlideChanged();
}

int SlidesModel::previousSlideIdx() {
    return m_previousSelectedSlideIdx;
}

int SlidesModel::nextSlideIdx() {
    if (m_selectedSlideIdx + 1 < m_slides.size())
        return m_selectedSlideIdx + 1;
    else if (m_slides.empty())
        return -1;
    else
        return 0;
}

int SlidesModel::triggeredSlideIdx() {
    return m_triggeredSlideIdx;
}

bool SlidesModel::startFromSlide(int index, int manualHoldMs, int clickWaitMs) {
    const auto slides = snapshotSlides();
    if (index < 0 || index >= slides.size() || !slides[index])
        return false;

    const int previous = previousNotSkippedSlideIdx(index);
    const auto restore = m_timelineModel->startLayers(index, manualHoldMs, clickWaitMs);
    m_transitionExits.clear();
    // Detach the old trigger while clearing fades. Visibility notifications
    // must not run a crossfade or start any of the old slide's commands.
    m_triggeredSlideIdx = -1;
    setPauseLayerUpdate(false);
    for (const auto &slide : slides) {
        if (slide)
            slide->resetForShowStart();
    }
    for (const auto &item : restore) {
        if (!m_masterSlide->containsLayer(item.layer.get()))
            item.layer->setAnimState(item.sample.animation);
        item.layer->restoreShowState(item.sample.alpha, item.elapsedMs);
    }
    if (previous >= 0)
        slides[previous]->setLayersVisibility(100, false);

    m_triggeredSlideIdx = previous;
    setSelectedSlideIdx(index);
    setSlideFadeTime(PresentationSettings::fadeDurationToNextSlide());
    setNeedSync();
    triggerSlide(index, true);
    return true;
}

void SlidesModel::setTriggeredSlideIdx(int value) {
    triggerSlide(value, false);
}

void SlidesModel::triggerSlide(int value, bool directStart) {
    // Finish a previous wipe before switching clocks, even on an interrupted cue.
    advanceTransitionExits(1.f);
    m_previousTriggeredSlideIdx = m_triggeredSlideIdx;
    m_triggeredSlideIdx = std::max(value, -1);

    // A slide that is left must not keep playing its intro: its ticks would set its layers'
    // alpha against the fade out (or the exit) and make them blink.
    if (m_previousTriggeredSlideIdx != m_triggeredSlideIdx
        && m_previousTriggeredSlideIdx >= 0 && m_previousTriggeredSlideIdx < m_slides.size()
        && m_slides[m_previousTriggeredSlideIdx])
        m_slides[m_previousTriggeredSlideIdx]->stopTimeline();

    if (m_previousTriggeredSlideIdx != m_triggeredSlideIdx
        && m_previousTriggeredSlideIdx >= 0 && m_previousTriggeredSlideIdx < m_slides.size()
        && m_triggeredSlideIdx >= 0 && m_triggeredSlideIdx < m_slides.size()) {
        const auto &incoming = m_slides[m_triggeredSlideIdx];
        const auto &previous = m_slides[m_previousTriggeredSlideIdx];
        if (incoming->transition().spatial()) {
            for (const auto &layer : previous->renderOrderShared()) {
                if (layer && !incoming->containsLayer(layer.get())
                    && previous->acceptsTransition(layer.get(), cplay::anim::EffectPhase::Outro))
                    m_transitionExits.insert(layer.get(), layer);
            }
        }
    }
    updateTimelineSuppression(directStart);
    // Same for shows/hides of single layers started on another slide (needs the suppression above).
    if (m_previousTriggeredSlideIdx != m_triggeredSlideIdx) {
        for (int i = 0; i < m_slides.size(); ++i) {
            if (i != m_triggeredSlideIdx && m_slides[i])
                m_slides[i]->stopLeftSlideLayerTransitions();
        }
    }
    if (m_triggeredSlideIdx >= 0 && m_triggeredSlideIdx < m_slides.size() && m_slides[m_triggeredSlideIdx])
        m_slides[m_triggeredSlideIdx]->applyCarriedPoses();
    // The render stack follows the triggered slide; nodes need the new layer order.
    if (m_previousTriggeredSlideIdx != m_triggeredSlideIdx)
        setNeedSync();

    Q_EMIT triggeredSlideChanged();
}

int SlidesModel::triggeredSlideVisibility() {
    if (m_triggeredSlideIdx >= 0 && m_triggeredSlideIdx < m_slides.size())
        return slide(m_triggeredSlideIdx)->getLayersVisibility();
    else
        return 0;
}

// A layer of the slide that is left. One that was not fully shown yet waits for the fade to come
// down to it, instead of flashing up first.
static float leavingAlpha(const BaseLayer *layer, float valF) {
    return std::min(layer->alpha(), (1.f - valF) * layer->maximumAlpha());
}

void SlidesModel::setTriggeredSlideVisibility(int value) {
    // Visibiity scheme
    // Calculate based on keepVisibilityForNumSlides which layers should
    // have 100%(i.e. value) or which should have 0% (100 - value)
    // The SlideVisibilityModel has the visbility matrix precalculated
    // to run this scheme on.

    float valF = static_cast<float>(value) * 0.01f;

    // Propogate down
    if (m_triggeredSlideIdx >= 0 && m_triggeredSlideIdx < m_slides.size()) {
        std::vector<std::pair<BaseLayer*, int>> layers = m_visibilityModel->getLayersVisibility(m_triggeredSlideIdx);
        for (int i = 0; i < layers.size(); i++) {
            if (!layers[i].first || layers[i].first->visibilitySetByHand())
                continue;
            int localIdx = layers[i].second;

            if (localIdx == 0) { // Exact
                const auto &incoming = m_slides[m_triggeredSlideIdx];
                if ((incoming->transition().spatial() || layers[i].first->animState().hasSpatialEffect())
                    && incoming->acceptsTransition(layers[i].first, cplay::anim::EffectPhase::Intro)) {
                    cplay::anim::LayerAnimState state;
                    if (m_previousTriggeredSlideIdx != m_triggeredSlideIdx)
                        incoming->transition().apply(valF, false, state);
                    layers[i].first->setAnimState(state);
                }
                layers[i].first->setAlpha(valF * layers[i].first->maximumAlpha());
                continue;
            }
            else if (localIdx < 0) {  //Upcoming
                // Shown by the slide that was left (jumped back): fade it out with that slide.
                if (!fadeOutLeftSlideLayer(layers[i].first, valF))
                    layers[i].first->setAlpha(0.f); //0%

                //Let's start updating certain number of upcoming slides
                if (-localIdx <= PresentationSettings::updateUpcomingSlideCount()) {
                    layers[i].first->setShouldPreLoad(true);
                }
                continue;
            }

            localIdx -= layers[i].first->keepVisibilityForNumSlides();
            if (localIdx <= 0) {
                // Kept from an earlier slide; this slide's timeline drives it if it animates it.
                if (!slide(m_triggeredSlideIdx)->isLayerTimelineDriven(layers[i].first))
                    layers[i].first->setAlpha(1.f); // 100%
                continue;
            }
            else if (localIdx == 1) {
                if(layers[i].first->alpha() > 0.f && !previousSlideExitDrivesLayer(layers[i].first))
                    layers[i].first->setAlpha(leavingAlpha(layers[i].first, valF));
                continue;
            }
            else {
                // Shown by the slide that was left (jumped ahead): fade it out with that slide.
                if (!fadeOutLeftSlideLayer(layers[i].first, valF))
                    layers[i].first->setAlpha(0.f); // 0%
                // Slide hidden again. Let's skip it.
                if (layers[i].first->alpha() <= 0.f)
                    layers[i].first->setShouldUpdate(false);
                continue;
            }
        }

        slide(m_triggeredSlideIdx)->setLayersVisibility(value, false);
        updateSlide(m_triggeredSlideIdx);

        if (m_previousTriggeredSlideIdx != m_triggeredSlideIdx
            && m_previousTriggeredSlideIdx >= 0 && m_previousTriggeredSlideIdx < m_slides.size()
            && slide(m_previousTriggeredSlideIdx)->getLayersVisibility() > 0
            // A running exit sets the visibility of that slide itself.
            && !slide(m_previousTriggeredSlideIdx)->outroRunning()){
            slide(m_previousTriggeredSlideIdx)->setLayersVisibility(100 - value, false);
            updateSlide(m_previousTriggeredSlideIdx);
        }
    }

    Q_EMIT triggeredSlideVisibilityChanged();
}

int SlidesModel::slideFadeTime() {
    return m_slideFadeTime;
}

void SlidesModel::setSlideFadeTime(int value) {
    m_slideFadeTime = value;
    Q_EMIT slideFadeTimeChanged();
}

int SlidesModel::previousTriggeredIdx() {
    return m_previousTriggeredSlideIdx;
}

int SlidesModel::nextNotSkippedSlideIdx(int idx) {
    std::lock_guard<std::recursive_mutex> lock(m_slidesMutex);
    for (int i = std::max(idx + 1, 0); i < m_slides.size(); i++) {
        if (m_slides[i] && !m_slides[i]->slideSkipped())
            return i;
    }
    return -1;
}

int SlidesModel::previousNotSkippedSlideIdx(int idx) {
    std::lock_guard<std::recursive_mutex> lock(m_slidesMutex);
    for (int i = std::min(idx - 1, static_cast<int>(m_slides.size()) - 1); i >= 0; i--) {
        if (m_slides[i] && !m_slides[i]->slideSkipped())
            return i;
    }
    return -1;
}

LayersModel *SlidesModel::masterSlide() {
    return m_masterSlide;
}

LayersModel *SlidesModel::slide(int i) {
    // Also called from the HTTP server thread.
    std::lock_guard<std::recursive_mutex> lock(m_slidesMutex);
    if (i == -1)
        return masterSlide();
    else if (i >= 0 && m_slides.size() > i && m_slides[i])
        return m_slides[i].get();
    else
        return m_dummySlide;
}

LayersModel* SlidesModel::slide(std::string name) {
    // Returning first with correct name
    QString nameLowCase = QString::fromStdString(name).toLower();
    if (nameLowCase == QStringLiteral("master")) {
        return masterSlide();
    }
    std::lock_guard<std::recursive_mutex> lock(m_slidesMutex);
    for (int i = 0; i < m_slides.size(); i++) {
        if (m_slides[i] && m_slides[i]->getLayersName().toLower() == nameLowCase) {
            return slide(i);
        }
    }
    return nullptr;
}

LayersModel *SlidesModel::selectedSlide() {
    return slide(m_selectedSlideIdx);
}

QSharedPointer<LayersModel> SlidesModel::slideShared(int i) {
    std::lock_guard<std::recursive_mutex> lock(m_slidesMutex);
    if (i >= 0 && m_slides.size() > i && m_slides[i])
        return m_slides[i];
    else
        return QSharedPointer<LayersModel>();
}

QList<QSharedPointer<LayersModel>> SlidesModel::snapshotSlides() {
    std::lock_guard<std::recursive_mutex> lock(m_slidesMutex);
    return separateCopy(m_slides);
}

bool SlidesModel::trySnapshotSlides(QList<QSharedPointer<LayersModel>>& out, bool* consumeSync) {
    std::unique_lock<std::recursive_mutex> lock(m_slidesMutex, std::try_to_lock);
    if (!lock.owns_lock())
        return false;
    if (consumeSync)
        *consumeSync = m_syncRequest.consume();
    out = separateCopy(m_slides);
    return true;
}

std::vector<std::shared_ptr<BaseLayer>> SlidesModel::buildRenderStack(const QList<QSharedPointer<LayersModel>>& slides, bool* busy) const {
    std::vector<std::shared_ptr<BaseLayer>> stack;
    const int t = m_triggeredSlideIdx;
    const auto layersOf = [busy](LayersModel& slide, bool renderOrder) {
        std::vector<std::shared_ptr<BaseLayer>> layers;
        if (busy) {
            *busy |= !slide.layersForFeed(layers, renderOrder);
        } else if (renderOrder) {
            layers = slide.renderOrderShared();
        } else {
            for (const auto& entry : slide.getLayers())
                layers.push_back(entry.first);
        }
        return layers;
    };

    std::vector<std::shared_ptr<BaseLayer>> top;
    QSet<const BaseLayer*> inTop;
    if (t >= 0 && t < slides.size() && slides[t]) {
        top = layersOf(*slides[t], true);
        for (const auto& l : top)
            inTop.insert(l.get());
    }

    // Other slides (e.g. one still fading out) stay below the triggered slide.
    for (int s = 0; s < slides.size(); ++s) {
        if (!slides[s] || s == t)
            continue;
        const auto owned = layersOf(*slides[s], false);
        for (auto it = owned.rbegin(); it != owned.rend(); ++it) {
            if (*it && !inTop.contains(it->get()))
                stack.push_back(*it);
        }
    }
    for (auto it = top.rbegin(); it != top.rend(); ++it) {
        if (*it)
            stack.push_back(*it);
    }
    return stack;
}

bool SlidesModel::tryRenderStack(std::vector<std::shared_ptr<BaseLayer>>& out) {
    QList<QSharedPointer<LayersModel>> slides;
    if (!trySnapshotSlides(slides))
        return false;
    out = buildRenderStack(slides);
    return true;
}

void SlidesModel::rebuildReferences() {
    const QList<QSharedPointer<LayersModel>> slides = snapshotSlides();

    QSet<const BaseLayer*> alive;
    for (const auto& s : slides) {
        if (!s)
            continue;
        for (const auto& l : s->getLayers()) {
            if (l.first)
                alive.insert(l.first.get());
        }
    }

    for (int j = 0; j < slides.size(); ++j) {
        if (!slides[j])
            continue;
        QVector<LayerReference> refs;
        // Nearest earlier slide first.
        for (int i = j - 1; i >= 0; --i) {
            if (!slides[i])
                continue;
            const Layers owned = slides[i]->getLayers();
            for (int k = 0; k < owned.size(); ++k) {
                const auto& l = owned[k].first;
                if (l && l->keepVisibilityForNumSlides() >= j - i) {
                    LayerReference r;
                    r.layer = l;
                    r.owner = slides[i].get();
                    r.slideOffset = j - i;
                    r.ownerLayerIdx = k;
                    refs.append(r);
                }
            }
        }
        slides[j]->pruneReferenceTracks(alive);
        slides[j]->setReferencedLayers(refs);
    }
    if (rowCount() > 0)
        Q_EMIT dataChanged(index(0, 0), index(rowCount() - 1, 0), {RefsRole});

    updateTimelineSuppression();
    scheduleMovePoseUpdate();
}

void SlidesModel::updateReferenceOutroFades(BaseLayer *layer) {
    if (!layer)
        return;
    const QList<QSharedPointer<LayersModel>> slides = snapshotSlides();

    int owner = -1;
    for (int i = 0; i < slides.size() && owner < 0; ++i) {
        if (!slides[i])
            continue;
        for (const auto &l : slides[i]->getLayers()) {
            if (l.first.get() == layer) {
                owner = i;
                break;
            }
        }
    }
    if (owner < 0)
        return;

    const int last = owner + layer->keepVisibilityForNumSlides();
    bool changed = false;
    for (int j = owner + 1; j < slides.size(); ++j) {
        if (!slides[j])
            continue;
        if (j == last)
            changed |= slides[j]->addReferenceOutroFade(layer);
        else
            changed |= slides[j]->removeReferenceOutroFade(layer);
    }
    if (changed)
        m_visibilityModel->resetTable();
}

void SlidesModel::scheduleMovePoseUpdate() {
    if (m_movePoseUpdatePending)
        return;
    m_movePoseUpdatePending = true;
    QTimer::singleShot(0, this, &SlidesModel::updateMovePoses);
}

void SlidesModel::updateMovePoses() {
    m_movePoseUpdatePending = false;
    const QList<QSharedPointer<LayersModel>> slides = snapshotSlides();

    std::unordered_map<const BaseLayer*, cplay::anim::PlanePose> carried;
    for (const auto& s : slides) {
        if (!s)
            continue;
        const auto order = s->renderOrderShared();
        std::unordered_map<const BaseLayer*, cplay::anim::PlanePose> entry;
        for (const auto& l : order) {
            auto it = carried.find(l.get());
            if (it != carried.end())
                entry.emplace(l.get(), it->second);
        }
        s->setEntryPoses(std::move(entry));
        for (const auto& l : order) {
            cplay::anim::PlanePose pose;
            if (l && s->finalMovePose(l.get(), pose))
                carried[l.get()] = pose;
        }
    }

    const int t = m_triggeredSlideIdx;
    if (t >= 0 && t < slides.size() && slides[t])
        slides[t]->applyCarriedPoses();
}

void SlidesModel::updateTimelineSuppression(bool directStart) {
    const QList<QSharedPointer<LayersModel>> slides = snapshotSlides();
    const int t = m_triggeredSlideIdx;

    QSet<const BaseLayer*> live;
    if (t >= 0 && t < slides.size() && slides[t]) {
        for (const auto& l : slides[t]->renderOrderShared())
            live.insert(l.get());
    }

    for (int i = 0; i < slides.size(); ++i) {
        if (!slides[i])
            continue;
        QSet<const BaseLayer*> suppressed;
        if (i != t || directStart) {
            for (const auto& l : slides[i]->renderOrderShared()) {
                if (i != t && (live.contains(l.get()) || m_transitionExits.contains(l.get())))
                    suppressed.insert(l.get());
                // Even a keyframe on the outgoing slide must never replay a
                // previous command. A carried command is already visible to the
                // crossfade, while the incoming slide's own commands run normally.
                if (!directStart || !l || (i != t && i != m_previousTriggeredSlideIdx)
                    || (l->type() != BaseLayer::REST && l->type() != BaseLayer::CONTROL && l->type() != BaseLayer::TCP))
                    continue;
                if (i == t) {
                    if (!slides[i]->isReference(slides[i]->rowOfLayer(l.get())))
                        continue;
                    l->restoreShowState(1.f, 0);
                }
                suppressed.insert(l.get());
            }
        }
        slides[i]->setTimelineSuppressedLayers(suppressed, i == t);
    }
}

SlideVisibilityModel* SlidesModel::visibilityModel() {
    return m_visibilityModel;
}

namespace {
// The 3D view and the node sync iterate their own copy of the slide list, so the last reference
// to a removed slide can be dropped on their threads. A slide has a timer, which must be stopped
// on the GUI thread: destroyed elsewhere, its next tick is sent to a deleted slide (crash).
void deleteSlideOnOwnThread(LayersModel *slide) {
    if (slide->thread() == QThread::currentThread())
        delete slide;
    else
        slide->deleteLater();
}
}

void SlidesModel::insertSlideRow(int row, const QSharedPointer<LayersModel> &slide) {
    std::lock_guard<std::recursive_mutex> lock(m_slidesMutex);
    beginInsertRows(QModelIndex(), row, row);
    m_slides.insert(row, slide);
    // Slide indices at or after the row move down one (negative values are "none" markers).
    for (int *idx : {&m_selectedSlideIdx, &m_previousSelectedSlideIdx, &m_triggeredSlideIdx, &m_previousTriggeredSlideIdx,
                     &m_slideToPasteIdx, &m_autoAdvanceSlide}) {
        if (*idx >= row)
            *idx += 1;
    }
    endInsertRows();
}

void SlidesModel::insertNewSlide(int row) {
    {
        std::lock_guard<std::recursive_mutex> lock(m_slidesMutex);
        const QSharedPointer<LayersModel> slide(new LayersModel(this), &deleteSlideOnOwnThread);
        insertSlideRow(row, slide);
        setSlidesNeedsSave(true);
        setNeedSync();

        LayersModel *lm = slide.get();
        connect(lm, &LayersModel::layersModelChanged, this, &SlidesModel::slideContentChanged);
        connect(lm, &LayersModel::layersNeedsSaveChanged, this, &SlidesModel::setLayersNeedsSave);
        connect(lm, &LayersModel::timelineChanged, this, &SlidesModel::scheduleMovePoseUpdate);
        connect(lm, &LayersModel::layerVisibilitySpanChanged, this, &SlidesModel::updateReferenceOutroFades);
        connect(lm, &LayersModel::autoAdvanceMsChanged, this, &SlidesModel::updateAutoAdvance);

        // A step started or ended, the timeline moved (also jumps and seeks), or the steps or
        // the exit of the triggered slide changed.
        const auto stepsChanged = [this, lm]() {
            if (m_triggeredSlideIdx >= 0 && m_triggeredSlideIdx < m_slides.size()
                && m_slides[m_triggeredSlideIdx].get() == lm)
                updateRemainingAnimationSteps();
        };
        connect(lm, &LayersModel::animationStepChanged, this, stepsChanged);
        connect(lm, &LayersModel::timelinePositionChanged, this, stepsChanged);
        connect(lm, &LayersModel::timelineStopped, this, stepsChanged);
        connect(lm, &LayersModel::outroStarted, this, stepsChanged);
        connect(lm, &LayersModel::outroStopped, this, stepsChanged);
        connect(lm, &LayersModel::slideSkippedChanged, this, [this, lm]() {
            updateAutoAdvance();
            for (int i = 0; i < m_slides.size(); ++i) {
                if (m_slides[i].get() == lm) {
                    updateSlide(i);
                    break;
                }
            }
        });
        connect(lm, &LayersModel::layersVisibilityChanged, this, [this, lm]() {
            for (int i = 0; i < m_slides.size(); ++i) {
                if (m_slides[i].get() == lm) {
                    updateSlide(i);
                    onSlideVisibilityChanged(i);
                    break;
                }
            }
        });
    }
}

int SlidesModel::addSlide() {
    insertNewSlide(static_cast<int>(m_slides.size()));
    Q_EMIT slideModelChanged();
    return static_cast<int>(m_slides.size()) - 1;
}

std::vector<std::shared_ptr<BaseLayer>> SlidesModel::layersKeptTo(int lastVisible, int row) const {
    std::vector<std::shared_ptr<BaseLayer>> kept;
    std::lock_guard<std::recursive_mutex> lock(m_slidesMutex);
    for (int i = 0; i < row && i < m_slides.size(); ++i) {
        if (!m_slides[i])
            continue;
        for (const auto &entry : m_slides[i]->getLayers()) {
            const auto &layer = entry.first;
            if (layer && layer->keepVisibilityForNumSlides() > 0 && i + layer->keepVisibilityForNumSlides() >= lastVisible)
                kept.push_back(layer);
        }
    }
    return kept;
}

int SlidesModel::insertSlidesAfter(int i, int count) {
    const int last = static_cast<int>(m_slides.size());
    const int row = i < 0 || i >= last ? last : i + 1;
    // Layers kept from a slide before the new ones to a slide after them stay visible through
    // them, so every slide still shows the same layers.
    std::vector<std::shared_ptr<BaseLayer>> kept;
    if (row < last)
        kept = layersKeptTo(row, row);
    for (int n = 0; n < count; ++n)
        insertNewSlide(row + n);
    for (const auto &layer : kept)
        layer->setKeepVisibilityForNumSlides(layer->keepVisibilityForNumSlides() + count);
    return row;
}

int SlidesModel::addSlideAfter(int i) {
    const int row = insertSlidesAfter(i, 1);
    Q_EMIT slideModelChanged();
    return row;
}

namespace {
// The name field of the slide list cuts longer names.
constexpr int kMaxSlideNameLength = 24;

// name with suffix at its end, shortened to fit.
QString slideNameWithSuffix(const QString &name, const QString &suffix) {
    return name.left(kMaxSlideNameLength - suffix.size()).trimmed() + suffix;
}
}

int SlidesModel::pdfPageCount(const QString &path) const {
#ifdef PDF_SUPPORT
    return PdfLayer::pagesInFile(PathUtils::toLocalPath(path).toStdString());
#else
    Q_UNUSED(path)
    return 0;
#endif
}

int SlidesModel::addPdfSlides(const QString &path, int i, int gridMode, int templateRow) {
#ifdef PDF_SUPPORT
    const QString file = PathUtils::toLocalPath(path);
    const int pages = pdfPageCount(file);
    if (pages <= 0)
        return -1;

    std::shared_ptr<BaseLayer> placement;
    if (const LayersModel *selected = selectedSlide(); selected && templateRow >= 0) {
        const auto rows = selected->renderOrderShared();
        if (templateRow < static_cast<int>(rows.size()))
            placement = rows[templateRow];
    }

    // Nothing loads until every layer has its page.
    const bool paused = pauseLayerUpdate();
    setPauseLayerUpdate(true);
    QScopedValueRollback<bool> adding(m_addingSlides, true);
    const QString title = QFileInfo(file).completeBaseName();
    const int first = insertSlidesAfter(i, pages);
    for (int page = 1; page <= pages; ++page) {
        const QSharedPointer<LayersModel> target = m_slides[first + page - 1];
        target->setLayersName(slideNameWithSuffix(title, QStringLiteral(" %1").arg(page)));
        const int row = target->addLayer(title, BaseLayer::PDF, file, BaseLayer::No_2D, gridMode);
        const auto layer = std::dynamic_pointer_cast<PdfLayer>(target->layerShared(0));
        if (row < 0 || !layer)
            continue;
        layer->setPage(page);
        if (placement)
            target->overwriteLayerProperties(placement.get(), row);
        // Shown with its slide, whatever the default visibility of new layers is.
        layer->setAlpha(0.f);
    }
    setPauseLayerUpdate(paused);
    Q_EMIT slideModelChanged();
    return first;
#else
    Q_UNUSED(path)
    Q_UNUSED(i)
    Q_UNUSED(gridMode)
    Q_UNUSED(templateRow)
    return -1;
#endif
}

int SlidesModel::duplicateSlide(int i) {
    const QSharedPointer<LayersModel> source = slideShared(i);
    if (!source)
        return -1;

    // No relative paths, as when undoing a removal.
    QJsonObject data;
    source->encodeToJSON(data, QStringList());
    data.insert(QStringLiteral("name"), slideNameWithSuffix(source->getLayersName(), tr(" copy")));
    // Hidden, also when the source is the live slide.
    data.insert(QStringLiteral("visibility"), 0);
    // Not locked, so the copy can be edited and removed.
    data.remove(QStringLiteral("lockableLayers"));
    // Own thumbnail, as a new capture is written to the file of the slide.
    data.remove(QStringLiteral("thumbnailFile"));
    data.remove(QStringLiteral("thumbnail"));
    // The layers visible in the source from earlier slides just stay as they are in the copy.
    data.remove(QStringLiteral("referenceAnimations"));

    const QJsonArray sourceLayers = data.value(QStringLiteral("layers")).toArray();
    QJsonArray layers;
    // Render order names of the source's layers in the copy: own layers are "L<index>",
    // layers of earlier slides "R<slides back>:<index>" (see LayersModel::encodeToJSON).
    QHash<QString, QString> renderNames;
    for (int l = 0; l < sourceLayers.size(); ++l) {
        QJsonObject layer = sourceLayers.at(l).toObject();
        const QString name = QStringLiteral("L%1").arg(l);
        if (layer.value(QStringLiteral("keepVisibilityForNumSlides")).toInt() > 0) {
            renderNames.insert(name, QStringLiteral("R1:%1").arg(l));
            continue;
        }
        renderNames.insert(name, QStringLiteral("L%1").arg(layers.size()));
        layer.insert(QStringLiteral("visibility"), 0);
        layers.append(layer);
    }
    data.insert(QStringLiteral("layers"), layers);

    QJsonArray sourceOrder = data.value(QStringLiteral("renderOrder")).toArray();
    // Not written for a slide with only own layers, which are in render order.
    if (sourceOrder.isEmpty()) {
        for (int l = 0; l < sourceLayers.size(); ++l)
            sourceOrder.append(QStringLiteral("L%1").arg(l));
    }
    QJsonArray order;
    for (const auto &value : std::as_const(sourceOrder)) {
        const QString name = value.toString();
        const QStringList reference = name.mid(1).split(QLatin1Char(':'));
        if (name.startsWith(QLatin1Char('R')) && reference.size() == 2)
            order.append(QStringLiteral("R%1:%2").arg(reference[0].toInt() + 1).arg(reference[1]));
        else if (renderNames.contains(name))
            order.append(renderNames.value(name));
    }
    data.insert(QStringLiteral("renderOrder"), order);

    const int row = i + 1;
    const auto kept = layersKeptTo(i, row);
    const auto keptAfterSource = layersKeptTo(row, row);
    insertNewSlide(row);
    for (const auto &layer : kept)
        layer->setKeepVisibilityForNumSlides(layer->keepVisibilityForNumSlides() + 1);

    const QSharedPointer<LayersModel> copy = m_slides[row];
    copy->decodeFromJSON(data, QStringList());
    if (!source->thumbnail().isEmpty())
        copy->setThumbnail(source->thumbnail());
    Q_EMIT slideModelChanged();
    // The default fade out of a layer that was last shown by the source moves to the copy.
    for (const auto &layer : kept) {
        if (std::find(keptAfterSource.cbegin(), keptAfterSource.cend(), layer) == keptAfterSource.cend())
            updateReferenceOutroFades(layer.get());
    }
    updateSlide(row);
    return row;
}

struct SlidesModel::RemovalStep {
    // A removed slide is kept, without its layers, so undo puts back the same slide that
    // layer removals further down the undo stack point at.
    struct Slide {
        int row = -1;
        QSharedPointer<LayersModel> slide;
        QJsonObject data;
        // Its layers, in the order they are saved in data.
        QVector<std::weak_ptr<BaseLayer>> layers;
    };
    struct Layer {
        QPointer<LayersModel> slide;
        RemovedLayer removed;
    };
    // In removal order, highest row first.
    QVector<Slide> slides;
    QVector<Layer> layers;
};

namespace {
// Steps that can be undone in each list. Older steps are dropped.
constexpr int kMaxUndoSteps = 50;
// Edits of the same property of a layer within this time of each other are one undo step.
constexpr qint64 kSameEditMs = 1000;
// Edits of any property of a layer within this time come from one click: one undo step too.
constexpr qint64 kSameClickMs = 30;

// Rows highest first, so removing one row does not shift the rows still to be removed.
QList<int> descendingUniqueRows(QList<int> rows) {
    std::sort(rows.begin(), rows.end(), std::greater<int>());
    rows.erase(std::unique(rows.begin(), rows.end()), rows.end());
    return rows;
}
}

void SlidesModel::removeSlide(int i) {
    removeSlides({i});
}

bool SlidesModel::removeSlides(const QList<int> &rows) {
    auto step = std::make_shared<RemovalStep>();
    {
        std::lock_guard<std::recursive_mutex> lock(m_slidesMutex);
        for (const int i : descendingUniqueRows(rows)) {
            if(i < 0 || i >= m_slides.size() || (m_slides[i] && m_slides[i]->getLayersCanBeLocked()))
                continue;

            RemovalStep::Slide removed;
            removed.row = i;
            removed.slide = m_slides[i];
            if (removed.slide) {
                // No relative paths, so the snapshot does not depend on where the presentation is saved.
                removed.slide->encodeToJSON(removed.data, QStringList());
                // Brought back hidden; it is no longer the triggered slide.
                removed.data.insert(QStringLiteral("visibility"), 0);
                const Layers layers = removed.slide->getLayers();
                for (const auto &layer : layers)
                    removed.layers.append(layer.first);
            }

            beginRemoveRows(QModelIndex(), i, i);
            m_slides.removeAt(i);

            if (m_triggeredSlideIdx == i)
                m_triggeredSlideIdx = -1;
            else if (m_triggeredSlideIdx > i)
                m_triggeredSlideIdx -= 1;

            if (m_previousTriggeredSlideIdx == i)
                m_previousTriggeredSlideIdx = -2;
            else if (m_previousTriggeredSlideIdx > i)
                m_previousTriggeredSlideIdx -= 1;

            if (m_previousSelectedSlideIdx == i)
                m_previousSelectedSlideIdx = -2;
            else if (m_previousSelectedSlideIdx > i)
                m_previousSelectedSlideIdx -= 1;

            if (m_selectedSlideIdx == i)
                m_selectedSlideIdx = -1;

            endRemoveRows();
            step->slides.append(removed);
        }

        if (step->slides.isEmpty())
            return false;

        setSlidesNeedsSave(true);
        setNeedSync();
    }

    // Release the media of the removed slides now, as before undo existed; undo decodes them again.
    for (const auto &removed : std::as_const(step->slides)) {
        if (removed.slide) {
            removed.slide->clearLayers();
            removed.slide->setReferencedLayers({});
        }
    }
    pushRemovalStep(step);

    if (m_slides.isEmpty()) {
        setSelectedSlideIdx(-1);
    }

    Q_EMIT slideModelChanged();
    return true;
}

bool SlidesModel::removeLayers(LayersModel *slide, const QList<int> &rows) {
    if (!slide)
        return false;

    auto step = std::make_shared<RemovalStep>();
    for (const int row : descendingUniqueRows(rows)) {
        RemovedLayer removed = slide->takeLayer(row);
        if (removed.isValid())
            step->layers.append({QPointer<LayersModel>(slide), removed});
    }
    return pushRemovalStep(step);
}

bool SlidesModel::undoRemove() {
    while (!m_removalUndo.isEmpty()) {
        const std::shared_ptr<RemovalStep> step = m_removalUndo.takeLast();
        bool restored = false;

        // Rows were removed highest first, so they are put back lowest first.
        for (auto it = step->slides.crbegin(); it != step->slides.crend(); ++it) {
            if (!it->slide)
                continue;
            insertSlideRow(std::clamp(it->row, 0, static_cast<int>(m_slides.size())), it->slide);
            QJsonObject data = it->data;
            it->slide->decodeFromJSON(data, QStringList());
            const Layers layers = it->slide->getLayers();
            if (layers.size() == it->layers.size()) {
                for (int i = 0; i < layers.size(); ++i)
                    followLayerInUndo(it->layers[i], layers[i].first);
            }
            restored = true;
        }

        for (auto it = step->layers.crbegin(); it != step->layers.crend(); ++it) {
            std::shared_ptr<BaseLayer> layer;
            if (it->slide && it->slide->restoreLayer(it->removed, &layer)) {
                restored = true;
                if (layer)
                    followLayerInUndo(it->removed.layer, layer);
                if (it->slide == selectedSlide())
                    updateSelectedSlide();
            }
        }

        if (!restored)
            continue; // Everything of this step is gone, try the one before.

        setSlidesNeedsSave(true);
        setNeedSync();
        Q_EMIT slideModelChanged();
        return true;
    }
    return false;
}

bool SlidesModel::pushRemovalStep(const std::shared_ptr<RemovalStep> &step) {
    if (!step || (step->slides.isEmpty() && step->layers.isEmpty()))
        return false;
    m_removalUndo.append(step);
    while (m_removalUndo.size() > kMaxUndoSteps)
        m_removalUndo.removeFirst();
    return true;
}

void SlidesModel::clearUndo() {
    m_removalUndo.clear();
    m_layerEditUndo.clear();
}

struct SlidesModel::LayerEditStep {
    // A placement edit: the layer, its sublayer (1 is the first, 0 is the layer itself), the
    // placement before the edit, which property was edited and when it last was.
    QList<PlacementEdit> placements;
    bool arrangement = false;
    QByteArray what;
    QElapsedTimer lastEdit;
    // Reordering and effect pastes belong to the slide where the edit was made.
    QPointer<LayersModel> slide;
    QVector<std::weak_ptr<BaseLayer>> order;
    LayersModel::EffectBatch effects;
    std::weak_ptr<BaseLayer> sourceLayer;
    LayersModel::MediaSource previousSource;
};

namespace {
// Also for layers that have been destroyed.
bool sameLayer(const std::weak_ptr<BaseLayer> &a, const std::weak_ptr<BaseLayer> &b) {
    return !a.owner_before(b) && !b.owner_before(a);
}

// The layer itself for 0, or its sublayer (1 is the first). Null when there is no such sublayer.
std::shared_ptr<BaseLayer> layerOrSubLayer(const std::shared_ptr<BaseLayer> &layer, int subLayer) {
    if (!layer || subLayer <= 0)
        return layer;
    const auto &subLayers = layer->getSubLayers();
    return subLayer <= static_cast<int>(subLayers.size()) ? subLayers[subLayer - 1] : nullptr;
}
}

void SlidesModel::pushLayerEditStep(const std::shared_ptr<LayerEditStep> &step) {
    m_layerEditUndo.append(step);
    while (m_layerEditUndo.size() > kMaxUndoSteps)
        m_layerEditUndo.removeFirst();
    Q_EMIT layerEditRecorded();
}

void SlidesModel::recordPlacementEdit(const std::shared_ptr<BaseLayer> &layer, int subLayer, const char *what) {
    const auto target = layerOrSubLayer(layer, subLayer);
    if (!target)
        return;
    if (!m_layerEditUndo.isEmpty()) {
        LayerEditStep &last = *m_layerEditUndo.last();
        if (!last.arrangement && !last.placements.isEmpty() && last.placements.first().subLayer == subLayer
            && sameLayer(last.placements.first().layer, layer)
            && last.lastEdit.elapsed() < (last.what == what ? kSameEditMs : kSameClickMs)) {
            last.what = what;
            last.lastEdit.start();
            return;
        }
    }
    auto step = std::make_shared<LayerEditStep>();
    step->placements.append(PlacementEdit{layer, subLayer, target->placement()});
    step->what = what;
    step->lastEdit.start();
    pushLayerEditStep(step);
}

void SlidesModel::recordPlacementEdited(const std::shared_ptr<BaseLayer> &layer, int subLayer, const BaseLayer::Placement &before) {
    const auto target = layerOrSubLayer(layer, subLayer);
    if (!target || target->placement() == before)
        return;
    auto step = std::make_shared<LayerEditStep>();
    step->placements.append(PlacementEdit{layer, subLayer, before});
    step->lastEdit.start();
    pushLayerEditStep(step);
}

void SlidesModel::recordArrangement(const QList<PlacementEdit> &edits) {
    if (edits.isEmpty())
        return;
    auto step = std::make_shared<LayerEditStep>();
    step->arrangement = true;
    step->placements = edits;
    pushLayerEditStep(step);
    setNeedSync();
}

QString SlidesModel::replaceMediaSource(int row, uint identifier, const QUrl &file) {
    LayersModel *slide = selectedSlide();
    const auto layer = slide ? slide->rowLayerShared(row) : nullptr;
    if (!layer || layer->identifier() != identifier || !slide->getLayersEnabled() || !layer->hasFileSource())
        return tr("The layer is no longer available for replacement.");
    if (file.isLocalFile() && QDir::fromNativeSeparators(QString::fromStdString(layer->filepath())) == file.toLocalFile())
        return {};
    LayersModel::MediaSource source;
    const QString error = slide->prepareMediaSource(*layer, file, source);
    if (!error.isEmpty())
        return error;
    auto step = std::make_shared<LayerEditStep>();
    step->sourceLayer = layer;
    if (!slide->applyMediaSource(row, source, &step->previousSource))
        return tr("Could not replace the source of %1.").arg(QString::fromStdString(layer->title()));
    pushLayerEditStep(step);
    setNeedSync();
    return {};
}

// A value snapshot, independent of the regular layer clipboard and its timeout.
struct SlidesModel::EffectClipboard {
    QString title;
    cplay::anim::CopiedEffects effects;
};

QVariantMap SlidesModel::copiedEffects() const {
    if (!m_copiedEffects)
        return {};
    const auto &effects = m_copiedEffects->effects;
    return {{QStringLiteral("title"), m_copiedEffects->title},
            {QStringLiteral("entrance"), effects.phases[0].size()},
            {QStringLiteral("exit"), effects.phases[1].size()},
            {QStringLiteral("post"), std::popcount(effects.post.enabled)}};
}

bool SlidesModel::copyEffects(int row) {
    LayersModel *slide = selectedSlide();
    if (!slide || !slide->layerSupportsAnimation(row)
        || (!slide->layerHasEffects(row) && !slide->layerHasPostEffects(row)))
        return false;
    const auto layer = slide->rowLayerShared(row);
    if (!layer)
        return false;
    m_copiedEffects = std::make_shared<EffectClipboard>(slide->layerTitle(row),
        cplay::anim::CopiedEffects(slide->snapshotTrack(layer.get()).track.effects, layer->postEffects()));
    Q_EMIT copiedEffectsChanged();
    return true;
}

QVariantList SlidesModel::effectPasteTargets(const QList<int> &rows) {
    QVariantList targets;
    LayersModel *slide = selectedSlide();
    if (!slide || !slide->getLayersEnabled())
        return targets;
    const QSet<int> marked(rows.cbegin(), rows.cend());
    for (int row = 0; row < slide->rowCount(); ++row) {
        if (!marked.contains(row) || !slide->layerSupportsAnimation(row))
            continue;
        if (const auto layer = slide->rowLayerShared(row))
            targets.append(QVariantMap{{QStringLiteral("id"), layer->identifier()},
                                       {QStringLiteral("title"), slide->layerTitle(row)}});
    }
    return targets;
}

int SlidesModel::pasteEffects(const QList<uint> &ids, bool entrance, bool exit, bool post, bool append) {
    LayersModel *slide = selectedSlide();
    if (!slide || !slide->getLayersEnabled() || !m_copiedEffects || ids.isEmpty())
        return 0;
    auto source = m_copiedEffects->effects;
    if (!entrance)
        source.phases[0].clear();
    if (!exit)
        source.phases[1].clear();
    if (!post)
        source.post = {};

    auto step = std::make_shared<LayerEditStep>();
    step->slide = slide;
    step->effects = slide->pasteEffects(ids, source, append);
    if (step->effects.changes.isEmpty())
        return 0;
    pushLayerEditStep(step);
    setNeedSync();
    return step->effects.changes.size();
}

void SlidesModel::recordLayerOrder() {
    LayersModel *slide = selectedSlide();
    if (!slide || slide->rowCount() < 2)
        return;
    auto step = std::make_shared<LayerEditStep>();
    step->slide = slide;
    step->order = slide->rowOrder();
    step->lastEdit.start();
    pushLayerEditStep(step);
}

QString SlidesModel::undoLayerEdit() {
    if (m_layerEditUndo.isEmpty())
        return QString();
    const std::shared_ptr<LayerEditStep> step = m_layerEditUndo.takeLast();

    if (!step->effects.changes.isEmpty()) {
        if (!step->slide || !step->slide->exchangeEffects(step->effects))
            return {};
        // A shared layer may now be on screen in a different slide.
        if (LayersModel *selected = selectedSlide(); selected && selected != step->slide) {
            for (const auto &change : std::as_const(step->effects.changes)) {
                if (change.post) {
                    const int row = selected->rowOfLayer(change.layer.lock().get());
                    if (row >= 0)
                        Q_EMIT selected->postEffectsChanged(row);
                }
            }
        }
        setNeedSync();
        return tr("Undid pasting effects in %1").arg(step->slide->getLayersName());
    }

    if (step->slide) {
        if (!step->slide->restoreRowOrder(step->order))
            return QString();
        return tr("Undid the reordering of the layers in %1").arg(step->slide->getLayersName());
    }

    if (step->placements.isEmpty() && step->sourceLayer.expired())
        return QString();
    // Resolve ownership once for the whole edit. Layers may have moved slides since.
    QHash<BaseLayer *, LayersModel *> owners;
    const auto collect = [&owners](LayersModel *slide) {
        const Layers layers = slide->getLayers();
        for (const auto &entry : layers)
            owners.insert(entry.first.get(), slide);
    };
    collect(masterSlide());
    const QList<QSharedPointer<LayersModel>> slides = snapshotSlides();
    for (const auto &slide : slides)
        collect(slide.get());
    if (const auto layer = step->sourceLayer.lock()) {
        LayersModel *owner = owners.value(layer.get());
        if (!owner || !owner->applyMediaSource(owner->rowOfLayer(layer.get()), step->previousSource))
            return {};
        if (LayersModel *selected = selectedSlide(); selected && selected != owner)
            selected->updateLayerRow(layer.get());
        setNeedSync();
        return tr("Restored the source of %1").arg(QString::fromStdString(layer->title()));
    }
    QString message;
    for (const PlacementEdit &edit : step->placements) {
        const auto layer = edit.layer.lock();
        LayersModel *owner = owners.value(layer.get());
        if (!layer || !owner)
            continue;
        if (step->arrangement && edit.subLayer > 0 && layer->textureDivisionMode() != TextureSubdivision::Duplicate)
            continue;
        const auto target = layerOrSubLayer(layer, edit.subLayer);
        if (!target || target->placement() == edit.before)
            continue;
        target->setPlacement(edit.before);
        layer->applyTextureDivisionMerge();
        owner->setLayersNeedsSave(true);
        owner->updateLayerRow(layer.get());
        if (LayersModel *selected = selectedSlide(); selected && selected != owner)
            selected->updateLayerRow(layer.get());
        message = step->arrangement ? tr("Undid the layer arrangement")
            : tr("Undid the change of position or size of %1 in %2")
                .arg(QString::fromStdString(layer->title()), owner->getLayersName());
    }
    if (!message.isEmpty())
        setNeedSync();
    return message;
}

void SlidesModel::followLayerInUndo(const std::weak_ptr<BaseLayer> &from, const std::shared_ptr<BaseLayer> &to) {
    for (const auto &step : std::as_const(m_layerEditUndo)) {
        if (sameLayer(step->sourceLayer, from))
            step->sourceLayer = to;
        for (auto &change : step->effects.changes) {
            if (sameLayer(change.layer, from))
                change.layer = to;
        }
        for (PlacementEdit &edit : step->placements) {
            if (sameLayer(edit.layer, from))
                edit.layer = to;
        }
        for (auto &layer : step->order) {
            if (sameLayer(layer, from))
                layer = to;
        }
    }
}

void SlidesModel::moveSlide(int i, int t) {
    {
        std::lock_guard<std::recursive_mutex> lock(m_slidesMutex);
        if (i < 0 || t < 0 || i >= m_slides.size() || t >= m_slides.size() || i == t) {
            Q_EMIT dataChanged(index(i, 0), index(t, 0));
            Q_EMIT slideModelChanged();
            return;
        }

        int destinationRow = (t > i) ? (t + 1) : t;

        if (!beginMoveRows(QModelIndex(), i, i, QModelIndex(), destinationRow)) {
            Q_EMIT dataChanged(index(i, 0), index(t, 0));
            Q_EMIT slideModelChanged();
            return;
        }

        m_slides.move(i, t);
        m_previousSelectedSlideIdx = t;

        m_triggeredSlideIdx = ModelUtils::rowAfterMove(m_triggeredSlideIdx, i, t);
        m_previousTriggeredSlideIdx = ModelUtils::rowAfterMove(m_previousTriggeredSlideIdx, i, t);

        endMoveRows();

        Q_EMIT dataChanged(index(t, 0), index(t, 0));
        setSlidesNeedsSave(true);
        setNeedSync();
    }

    Q_EMIT slideModelChanged();
}

void SlidesModel::moveSlideUp(int i) {
    {
        std::lock_guard<std::recursive_mutex> lock(m_slidesMutex);
        if (i < 1 || i >= m_slides.size())
            return;
        if (!beginMoveRows(QModelIndex(), i, i, QModelIndex(), i - 1))
            return;
        m_slides.move(i, i - 1);
        m_previousSelectedSlideIdx = i - 1;

        if (m_triggeredSlideIdx == i)
            m_triggeredSlideIdx = i - 1;
        else if (m_triggeredSlideIdx == i-1)
            m_triggeredSlideIdx = i;

        if (m_previousTriggeredSlideIdx == i)
            m_previousTriggeredSlideIdx = i - 1;
        else if (m_previousTriggeredSlideIdx == i - 1)
            m_previousTriggeredSlideIdx = i;

        endMoveRows();
        setSlidesNeedsSave(true);
        setNeedSync();
    }

    Q_EMIT slideModelChanged();
}

void SlidesModel::moveSlideDown(int i) {
    {
        std::lock_guard<std::recursive_mutex> lock(m_slidesMutex);
        if (i < 0 || i >= (m_slides.size() - 1))
            return;
        if (!beginMoveRows(QModelIndex(), i + 1, i + 1, QModelIndex(), i))
            return;
        m_slides.move(i, i + 1);
        m_previousSelectedSlideIdx = i + 1;

        if (m_triggeredSlideIdx == i)
            m_triggeredSlideIdx = i + 1;
        else if (m_triggeredSlideIdx == i + 1)
            m_triggeredSlideIdx = i;

        if (m_previousTriggeredSlideIdx == i)
            m_previousTriggeredSlideIdx = i + 1;
        else if (m_previousTriggeredSlideIdx == i + 1)
            m_previousTriggeredSlideIdx = i;

        endMoveRows();
        setSlidesNeedsSave(true);
        setNeedSync();
    }

    Q_EMIT slideModelChanged();
}

void SlidesModel::updateSlide(int i) {
    if (i >= 0 && i < m_slides.size()) {
        // Called from the render thread too (layer status changes inside
        // runRenderOnLayersThatShouldUpdate), and emitting model signals into QML
        // from there is not allowed. Bounce it onto the thread the model lives on.
        if (QThread::currentThread() != thread()) {
            QMetaObject::invokeMethod(this, [this, i]() { updateSlide(i); }, Qt::QueuedConnection);
            return;
        }
        Q_EMIT dataChanged(index(i, 0), index(i, 0));
    }
}

void SlidesModel::updateSelectedSlide() {
    if (m_selectedSlideIdx >= 0 && m_selectedSlideIdx < m_slides.size())
        updateSlide(m_selectedSlideIdx);
}

void SlidesModel::clearSlides() {
    advanceTransitionExits(1.f);
    clearUndo();
    {
        std::lock_guard<std::recursive_mutex> lock(m_slidesMutex);
        //Move all locked slides above unlocked ones
        //Remove unlocked slides
        int unlockedSlides = 0;
        int lockedSlides = 0;
        for (int i = 0; i < m_slides.size(); i++) {
            if (m_slides[i] && m_slides[i]->getLayersCanBeLocked()) {
                if (unlockedSlides > 0) {
                    if (beginMoveRows(QModelIndex(), i, i, QModelIndex(), lockedSlides)) {
                        m_slides.move(i, lockedSlides);
                        endMoveRows();
                    }
                }
                lockedSlides++;
            }
            else {
                unlockedSlides++;
            }
        }
        if (lockedSlides < m_slides.size()) {
            beginRemoveRows(QModelIndex(), lockedSlides, m_slides.size() - 1);
            for (int i = 0; i < lockedSlides; i++) {
                m_slides[i]->clearLayers();
                updateSlide(i);
            }
            m_slides.erase(m_slides.begin() + lockedSlides, m_slides.end());
            endRemoveRows();
        }
        else {
            for (int i = 0; i < lockedSlides; i++) {
                m_slides[i]->clearLayers();
                updateSlide(i);
            }
        }
        m_masterSlide->clearLayers();
        m_masterSlide->setSlideSkipped(false);
        setSlidesName(QStringLiteral(""));
        setSlidesPath(QStringLiteral(""));
        setSlidesNeedsSave(false);
        setNeedSync();

        m_selectedSlideIdx = -1;
        m_previousSelectedSlideIdx = -1;
        m_triggeredSlideIdx = -1;
        m_previousTriggeredSlideIdx = -1;
    }

    Q_EMIT selectedSlideChanged();
    Q_EMIT triggeredSlideChanged();
    Q_EMIT slideModelChanged();
}

void SlidesModel::clearAllForShutdown() {
    std::lock_guard<std::recursive_mutex> lock(m_slidesMutex);
    clearUndo();

    if (m_masterSlide)
        m_masterSlide->clearLayers();

    // Iterate a snapshot: clearLayers() emits signals whose handlers may modify
    // m_slides (same thread, recursive mutex), invalidating live iterators.
    const auto slidesSnapshot = separateCopy(m_slides);
    for (const auto& slide : slidesSnapshot) {
        if (slide)
            slide->clearLayers();
    }

    m_layerToCopyFrom.reset();
}

void SlidesModel::slideContentChanged() {
    if (!m_addingSlides)
        Q_EMIT slideModelChanged();
}

void SlidesModel::copyLayer() {
    LayersModel* src = selectedSlide();
    m_layerToCopyFrom = src ? src->getLayerToCopy() : std::shared_ptr<BaseLayer>();
    m_clearCopyTimer->start();
}

void SlidesModel::clearCopyLayer() {
    m_layerToCopyFrom.reset();
    Q_EMIT copyCleared();
}

bool SlidesModel::copyIsAvailable() {
    return !m_layerToCopyFrom.expired();
}

void SlidesModel::pasteLayer() {
    std::shared_ptr<BaseLayer> src = m_layerToCopyFrom.lock();
    if (!src)
        return;
    LayersModel* slideToPaste = slide(getSlideToPasteIdx());
    if (slideToPaste) {
        slideToPaste->addCopyOfLayer(src);
        updateSlide(getSlideToPasteIdx());
        m_clearCopyTimer->start();
    }
}

void SlidesModel::pasteLayerAsProperties(int layerIdx) {
    std::shared_ptr<BaseLayer> src = m_layerToCopyFrom.lock();
    if (!src || !selectedSlide())
        return;
    selectedSlide()->overwriteLayerProperties(src.get(), layerIdx);
    m_clearCopyTimer->start();
}

void SlidesModel::setSlideToPasteIdx(int value) {
    m_slideToPasteIdx = value;
}

int SlidesModel::getSlideToPasteIdx() {
    return m_slideToPasteIdx;
}

void SlidesModel::setSlidesNeedsSave(bool value) {
    m_slidesNeedsSave = value;
    Q_EMIT slidesNeedsSaveChanged();
}

bool SlidesModel::getSlidesNeedsSave() {
    return m_slidesNeedsSave;
}

void SlidesModel::setLayersNeedsSave(bool value) {
    if (value)
        setSlidesNeedsSave(true);
}

void SlidesModel::setSlidesName(QString name) {
    m_slidesName = name;
    Q_EMIT slidesNameChanged();
}

QString SlidesModel::getSlidesName() const {
    return m_slidesName;
}

void SlidesModel::setSlidesPath(QString path) {
    m_slidesPath = path;
}

QString SlidesModel::getSlidesPath() const {
    return m_slidesPath;
}

QUrl SlidesModel::getSlidesPathAsURL() const {
    return PathUtils::toFileUrl(m_slidesPath);
}

bool SlidesModel::hasPresentationFile() const {
    return !m_slidesPath.isEmpty() && !Autosave::isAutosave(m_slidesPath);
}

std::string SlidesModel::getSlidesAsFormattedString(int charsPerItem) const {
    std::string fullItemList = "";
    for (int i = 0; i < m_slides.size(); i++) {
        std::string title = std::to_string(i + 1) + ". ";

        if (m_slides[i])
            title += m_slides[i]->getLayersName().toStdString();

        ListText::fitTitle(title, charsPerItem);

        fullItemList += title;
        if (i < m_slides.size() - 1)
            fullItemList += "\n";
    }
    return fullItemList;
}

QString SlidesModel::makePathRelativeTo(const QString &filePath, const QStringList &pathsToConsider) {
    return PathUtils::makePathRelativeTo(filePath, pathsToConsider);
}

bool SlidesModel::loadFromJSONFile(const QString &path) {
    if (!beginPresentationLoad(path))
        return false;
    finishPresentationLoad();
    return true;
}

bool SlidesModel::beginPresentationLoad(const QString &path) {
    if (!m_pendingPresentation.isNull())
        return false;
    const QStringList locations = { LocationSettings::cPlayMediaLocation(), LocationSettings::cPlayFileLocation(),
                                    LocationSettings::univiewVideoLocation() };
    QFile file(m_masterSlide->checkAndCorrectPath(path, locations));
    if (!file.open(QIODevice::ReadOnly)) {
        qWarning() << QStringLiteral("Cannot open presentation") << path << file.errorString();
        return false;
    }
    const auto document = QJsonDocument::fromJson(TextEncoding::toUtf8(file.readAll()));
    if (file.error() != QFileDevice::NoError || !DocumentValidation::validPresentation(document)) {
        qWarning() << QStringLiteral("Invalid presentation") << path;
        return false;
    }

    // Keep the validated snapshot across the renderer's clear-to-load delay.
    m_pendingPresentation = document;
    m_pendingPresentationPath = QFileInfo(file).absoluteFilePath();
    clearSlides();
    return true;
}

void SlidesModel::finishPresentationLoad() {
    if (m_pendingPresentation.isNull())
        return;
    const QFileInfo jsonFileInfo(m_pendingPresentationPath);
    const QJsonObject obj = m_pendingPresentation.object();
    m_pendingPresentation = QJsonDocument();
    m_pendingPresentationPath.clear();

    QStringList fileSearchPaths;
    fileSearchPaths.append(jsonFileInfo.absoluteDir().absolutePath());
    fileSearchPaths.append(LocationSettings::cPlayMediaLocation());
    fileSearchPaths.append(LocationSettings::cPlayFileLocation());
    fileSearchPaths.append(LocationSettings::univiewVideoLocation());

    if (obj.contains(QStringLiteral("master"))) {
        QJsonValue value = obj.value(QStringLiteral("master"));
        QJsonObject o = value.toObject();
        m_masterSlide->decodeFromJSON(o, fileSearchPaths);
        m_masterSlide->setLayersName(QStringLiteral("Master"));
    }

    bool slideVisible = false;
    if (obj.contains(QStringLiteral("slides"))) {
        QJsonValue value = obj.value(QStringLiteral("slides"));
        QJsonArray array = value.toArray();
        for (auto v : array) {
            QJsonObject o = v.toObject();
            int idx = addSlide();
            m_slides[idx]->decodeFromJSON(o, fileSearchPaths);
            if (!slideVisible && m_slides[idx]->getLayersVisibility() > 0) {
                slideVisible = true;
                m_previousTriggeredSlideIdx = idx - 1;
                m_selectedSlideIdx = idx;
                m_triggeredSlideIdx = idx;
            }
        }
    }

    if (!slideVisible)
        m_selectedSlideIdx = -1;

    // Always preload the first slide after loading a presentation,
    // even if preLoadLayers is not enabled.
    if (!m_slides.empty()) {
        for (auto layer : m_slides[0]->getLayers()) {
            if (layer.first)
                layer.first->setShouldPreLoad(true);
        }
    }

    updateRecentLoadedPresentations(jsonFileInfo.absoluteFilePath());
    setSlidesPath(jsonFileInfo.absoluteFilePath());
    setSlidesName(jsonFileInfo.baseName());
    setSlidesNeedsSave(false);
    setNeedSync();

    Q_EMIT presentationHasLoaded();
}

QJsonDocument SlidesModel::asJSONDocument(const QStringList &pathsToConsider) {
    QJsonDocument doc;
    QJsonObject obj = doc.object();

    QJsonObject masterSlideData;
    m_masterSlide->encodeToJSON(masterSlideData, pathsToConsider);
    obj.insert(QStringLiteral("master"), masterSlideData);

    QJsonArray slidesArray;
    for (auto slide : m_slides) {
        if (!slide)
            continue;
        QJsonObject slideData;
        slide->encodeToJSON(slideData, pathsToConsider);
        slidesArray.push_back(QJsonValue(slideData));
    }
    obj.insert(QString(QStringLiteral("slides")), QJsonValue(slidesArray));

    doc.setObject(obj);
    return doc;
}

bool SlidesModel::saveAsJSONFile(const QString &path) {
    QString fileToSave = PathUtils::toLocalPath(path);
    QFileInfo fileToSaveInfo(fileToSave);

    QStringList pathsToConsider;
    pathsToConsider.append(fileToSaveInfo.absoluteDir().absolutePath());
    pathsToConsider.append(LocationSettings::cPlayMediaLocation());
    pathsToConsider.append(LocationSettings::cPlayFileLocation());
    pathsToConsider.append(LocationSettings::univiewVideoLocation());

    // Check the destination before creating thumbnail files for a Save As.
    QSaveFile file(fileToSave);
    if (!file.open(QIODevice::WriteOnly)) {
        qWarning() << QStringLiteral("Failed to save presentation") << fileToSave << file.errorString();
        return false;
    }

    // Thumbnails without a file yet, or left in the folder of another location (save as).
    const QString folder = thumbnailFolder(fileToSave);
    for (int i = -1; i < numberOfSlides(); i++) {
        LayersModel *slideToStore = slide(i);
        const QFileInfo thumbnailInfo(slideToStore->thumbnailFile());
        if (slideToStore->thumbnail().isEmpty() || (thumbnailInfo.exists() && thumbnailInfo.absoluteDir() == QDir(folder)))
            continue;
        writeThumbnailFile(slideToStore, folder);
    }

    if (!JsonFile::writeAndCommit(file, asJSONDocument(pathsToConsider)))
        return false;

    setSlidesName(fileToSaveInfo.baseName());
    setSlidesPath(fileToSave);
    updateRecentLoadedPresentations(fileToSave);
    setSlidesNeedsSave(false);
    return true;
}

QString SlidesModel::thumbnailFolder(const QString &slidesPath) const {
    QString location = LocationSettings::presentationThumbnailLocation();
    if (location.isEmpty() && !slidesPath.isEmpty() && !Autosave::isAutosave(slidesPath))
        location = QFileInfo(slidesPath).absolutePath();
    if (location.isEmpty())
        location = LocationSettings::cPlayFileLocation();
    return location.isEmpty() ? QString() : QDir(location).filePath(QStringLiteral("cplaypres_thumbnails"));
}

void SlidesModel::storeThumbnail(LayersModel *slide) {
    writeThumbnailFile(slide, thumbnailFolder(m_slidesPath));
}

void SlidesModel::writeThumbnailFile(LayersModel *slide, const QString &folder) {
    QString file;
    if (!folder.isEmpty() && QDir().mkpath(folder)) {
        const QDir dir(folder);
        // A slide keeps its file in the folder, others get the next free number as
        // presentations can share the folder.
        file = slide->thumbnailFile();
        if (file.isEmpty() || QFileInfo(file).absoluteDir() != dir) {
            int number = 1;
            do {
                file = dir.filePath(QStringLiteral("thumbnail_%1.jpg").arg(number++));
            } while (QFile::exists(file));
        }

        // QSaveFile, so a failed write leaves the thumbnail in the file intact.
        QSaveFile thumbnailFile(file);
        if (!thumbnailFile.open(QIODevice::WriteOnly) || thumbnailFile.write(slide->thumbnail()) != slide->thumbnail().size() || !thumbnailFile.commit()) {
            qDebug() << QStringLiteral("Failed to write slide thumbnail: ") << file;
            file.clear();
        }
    }
    // Without a file the thumbnail is saved inside the presentation.
    slide->setThumbnailFile(file);
}

void SlidesModel::autosave() {
    // Saved or cleared since the edit that started the timer.
    if (!m_slidesNeedsSave)
        return;
    if (numberOfSlides() == 0 && m_masterSlide->getLayers().size() == 0)
        return;

    // Absolute paths, as the autosave is not in the folder of the presentation.
    const QString path = Autosave::filePathFor(m_slidesPath, m_slidesName, QStringLiteral("cplaypres"));
    Autosave::write(path, asJSONDocument({}));
}

void SlidesModel::runStartAfterPresentationLoad() {
    // Let's start all layers that have a visibility
    for (int i = -1; i < numberOfSlides(); i++) {
        const Layers& slideLayers = slide(i)->getLayers();
        for (auto layer : slideLayers) {
            if (layer.first && layer.first->alpha() > 0.f) {
                // requestStart(): a layer whose load is still in progress (e.g. a slow
                // stream) records the request and starts as soon as it becomes ready,
                // instead of the play signal being dropped because start() requires
                // ready() right now.
                layer.first->requestStart();
            }

        }
    }
    setNeedSync();
    setSlidesNeedsSave(false);
}

void SlidesModel::runUpdateAudioOutputOnLayers() {
    for (int i = -1; i < numberOfSlides(); i++) {
        const Layers& slideLayers = slide(i)->getLayers();
        for (auto layer : slideLayers) {
            if (layer.first)
                layer.first->updateAudioOutput();
        }
    }
}

int SlidesModel::layersMasterVolume() const {
    return qRound(m_volumeScaling * 100.f);
}

LayersModel *SlidesModel::slideFromRef(const QString &slideRef) {
    LayersModel *target = slideRef.isEmpty() ? selectedSlide() : slide(slideRef.toStdString());
    bool isNumber = false;
    const int idx = slideRef.toInt(&isNumber);
    // A name wins, so a slide named "2" is not mistaken for an index.
    if (!target && isNumber && idx >= -1 && idx < numberOfSlides())
        target = slide(idx);
    return target;
}

bool SlidesModel::setSlideVolume(const QString &slideRef, int level) {
    LayersModel *target = slideFromRef(slideRef);
    if (!target)
        return false;
    // From Control layers and TCP, which run the show: not a change to save.
    target->setLiveSlideVolume(level);
    return true;
}

bool SlidesModel::fadeSlideVolume(const QString &slideRef, bool up) {
    LayersModel *target = slideFromRef(slideRef);
    if (!target)
        return false;
    target->fadeSlideVolume(up);
    return true;
}

QStringList SlidesModel::slideNames() {
    QStringList names{QStringLiteral("Master")};
    for (const auto &s : snapshotSlides()) {
        if (s)
            names.append(s->getLayersName());
    }
    return names;
}

void SlidesModel::runUpdateVolumeOnLayers(int volume) {
    m_volumeScaling = static_cast<float>(volume) / 100.f;
    Q_EMIT layersMasterVolumeChanged();
    for (int i = -1; i < numberOfSlides(); i++) {
        const Layers& slideLayers = slide(i)->getLayers();
        for (auto layer : slideLayers) {
            if (!layer.first)
                continue;
            layer.first->setVolumeScaling(m_volumeScaling);
            layer.first->setVolume(layer.first->volumeAtAlpha(layer.first->alpha()), false);
        }
    }
}

void SlidesModel::runUpdateMuteOnLayers(bool mute) {
    for (int i = -1; i < numberOfSlides(); i++) {
        const Layers& slideLayers = slide(i)->getLayers();
        for (auto layer : slideLayers) {
            if (!layer.first)
                continue;
            layer.first->setVolumeMute(mute);
        }
    }
}

void SlidesModel::checkMasterLayersRunBasedOnMediaVisibility(int mediaVisibility) {
    // Start/stop master layers that are visible dependent on media visibility
    m_lastMediaVisibility = mediaVisibility;
    if (masterSlide()->slideSkipped())
        return;
    const Layers& slideLayers = masterSlide()->getLayers();
    for (int i = 0; i < slideLayers.size(); i++) {
        if (!slideLayers[i].first)
            continue;
        // Front layers are rendered above the media, so media visibility must not affect them.
        if (slideLayers[i].first->hierarchy() == BaseLayer::LayerHierarchy::FRONT)
            continue;
        if (PresentationSettings::mediaVisibilityControlMasterLayers()) {
            slideLayers[i].first->setAlpha(static_cast<float>(100 - mediaVisibility) / 100.f * slideLayers[i].first->maximumAlpha());
            masterSlide()->updateLayer(i);
        }
        else {
            if (slideLayers[i].first->alpha() > 0.f) {
                if (mediaVisibility < 100 && slideLayers[i].first->pause()) {
                    slideLayers[i].first->requestStart();
                }
                else if (mediaVisibility == 100 && !slideLayers[i].first->pause()) {
                    slideLayers[i].first->stop();
                }
            }
        }
    }
}

bool SlidesModel::pauseLayerUpdate() {
    return m_pauseLayerUpdate;
}
void SlidesModel::setPauseLayerUpdate(bool value) {
    m_pauseLayerUpdate = value;
    // A slide transition starts or ends (Slides.qml): the next one sets every layer again.
    for (const auto &slide : std::as_const(m_slides)) {
        for (const auto &layer : slide->getLayers()) {
            if (layer.first)
                layer.first->setVisibilitySetByHand(false);
        }
    }
    Q_EMIT pauseLayerUpdateChanged();
}

QStringList SlidesModel::recentPresentations() const {
    return PresentationSettings::recentLoadedPresentations();
}

void SlidesModel::setRecentPresentations(QStringList list) {
    PresentationSettings::setRecentLoadedPresentations(list);
    PresentationSettings::self()->save();
    Q_EMIT recentPresentationsChanged();
}

void SlidesModel::clearRecentPresentations() {
    QStringList empty;
    PresentationSettings::setRecentLoadedPresentations(empty);
    Q_EMIT recentPresentationsChanged();
    PresentationSettings::self()->save();
}

void SlidesModel::releaseLayerGraphics() {
    if (m_masterSlide)
        m_masterSlide->releaseLayerGraphics();
    // The GUI thread can hold the list while it waits for this thread, so do not wait for long.
    QList<QSharedPointer<LayersModel>> slides;
    for (int i = 0; i < 100 && !trySnapshotSlides(slides); ++i)
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    for (const auto &slide : std::as_const(slides)) {
        if (slide)
            slide->releaseLayerGraphics();
    }
}

void SlidesModel::runRenderOnLayersThatShouldUpdate(bool updateRendering) {
#ifdef CAPTURE_SUPPORT
    // Captures of layers deleted on the GUI thread are closed here, on the render thread that owns them.
    CaptureLayer::processPendingGLCleanup();
#endif

    // A slide fade pauses the layer updates, so they do not hold up the fade. The shown layers
    // that send their texture to the nodes (node stream, or NDI) are still updated: the nodes
    // only get their frames from here, and would otherwise show nothing until the fade is done.
    const bool outputsOnly = pauseLayerUpdate();

    const bool preload = preLoadLayers();

    // Master slide: m_masterSlide is a stable member, never removed from the model
    // while the app runs, so it is safe to use directly from the render thread.
    if (m_masterSlide) {
        m_masterSlide->runRenderOnLayersThatShouldUpdate(updateRendering, preload, outputsOnly);
    }

    // The slides themselves must not be reached through slide(i)/numberOfSlides():
    // those read m_slides without m_slidesMutex and return a raw pointer. At startup
    // (clearSlides() + addSlide() from a presentation load, which the layers panel
    // opening triggers) the GUI thread erases and reallocs m_slides underneath the
    // render thread, destroying the LayersModel - and with it its m_layers container
    // and mutex - while this loop is iterating it. That produced use-after-free
    // crashes on a garbage BaseLayer vtable inside runRenderOnLayersThatShouldUpdate.
    // Take a shared-pointer snapshot instead: it keeps every LayersModel alive for
    // the duration of the loop even if the GUI thread removes it in the meantime,
    // and the per-model m_layersMutex then does its job again.
    QList<QSharedPointer<LayersModel>> slides;
    if (!trySnapshotSlides(slides)) {
        // GUI thread is mid-modification of the slide list: skip this frame.
        return;
    }
    for (int i = 0; i < slides.size(); i++) {
        if (pauseLayerUpdate() && !outputsOnly) {
            break;
        }
        if (slides[i] && slides[i]->runRenderOnLayersThatShouldUpdate(updateRendering, preload, outputsOnly || pauseLayerUpdate())) {
            updateSlide(i);
        }
    }
}

// How many video players the layers of one C-Play process may keep loaded: all processes on a
// computer share the slots (see GpuPlayerSlot). The nodes load what the master loads, so the
// computer that runs the most of the processes decides.
static int playersPerProcess() {
    static const int limit = [] {
        const sgct::ClusterManager &cluster = sgct::ClusterManager::instance();
        std::map<std::string, int> processes;
        int most = 1;
        for (int i = 0; i < cluster.numberOfNodes(); ++i) {
            std::string address = cluster.node(i).address();
            if (address.starts_with("127."))
                address = "localhost";
            most = std::max(most, ++processes[address]);
        }
        // Two less, for the videos that load before the ones of older slides are released.
        return std::max(GpuPlayerSlot::ForLayers / most - 2, 4);
    }();
    return limit;
}

void SlidesModel::releaseDistantPlayers() {
    // Everything stays loaded on request; players without a slot then decode on the CPU.
    // Also during a slide change (pauseLayerUpdate()): someone who steps on before each one
    // ends would otherwise load more and more players.
    if (preLoadLayers())
        return;

    int held = 0;
    for (const auto &layer : m_masterSlide->getLayers()) {
        if (layer.first && layer.first->holdsPlayer())
            ++held;
    }

    const int count = static_cast<int>(m_slides.size());
    const int current = std::clamp(m_triggeredSlideIdx >= 0 ? m_triggeredSlideIdx : m_selectedSlideIdx,
                                   0, std::max(count - 1, 0));
    const int keepAhead = std::max(PresentationSettings::updateUpcomingSlideCount(), 1);
    constexpr int KeepBehind = 2;
    std::vector<std::pair<int, std::shared_ptr<BaseLayer>>> distant;
    for (int i = 0; i < count; ++i) {
        if (!m_slides[i])
            continue;
        // The last slide is followed by the first.
        const int ahead = (i - current + count) % count;
        const int behind = (current - i + count) % count;
        for (const auto &entry : m_slides[i]->getLayers()) {
            const auto &layer = entry.first;
            if (!layer || !layer->holdsPlayer() || layer->shouldRelease())
                continue;
            ++held;
            const bool isNear = ahead <= keepAhead || behind <= KeepBehind + layer->keepVisibilityForNumSlides();
            const bool inUse = layer->alpha() > 0.f || !layer->pause() || layer->shouldUpdateFrame()
                || layer->ndiOutputEnabled() || layer->nodeStreamOutputEnabled();
            if (!isNear && !inUse && i != m_selectedSlideIdx)
                distant.emplace_back(std::min(ahead, behind), layer);
        }
    }

    // The driver had no room for a player: keep fewer from now on.
    static int limit = playersPerProcess();
    static int shortagesSeen = 0;
    if (const int shortages = GpuPlayerSlot::shortages(); shortages != shortagesSeen) {
        shortagesSeen = shortages;
        limit = std::clamp(held - 1, 3, limit);
    }

    std::ranges::stable_sort(distant, std::greater{}, &std::pair<int, std::shared_ptr<BaseLayer>>::first);
    for (const auto &[distance, layer] : distant) {
        if (held <= limit)
            break;
        layer->setShouldUpdate(false);
        layer->requestRelease();
        --held;
    }
}

void SlidesModel::setNeedSync() {
    m_syncRequest.request(PresentationSettings::networkSyncIterations());
}

void SlidesModel::updateRecentLoadedPresentations(QString path) {
    // Autosaves are listed on their own.
    if (Autosave::isAutosave(path))
        return;
    QStringList recentPresentations = PresentationSettings::recentLoadedPresentations();
    recentPresentations.push_front(path);
    recentPresentations.removeDuplicates();
    if (recentPresentations.size() > 8)
        recentPresentations.pop_back();
    PresentationSettings::setRecentLoadedPresentations(recentPresentations);
    Q_EMIT recentPresentationsChanged();
    PresentationSettings::self()->save();
}

void SlidesModel::advanceTransitionExits(float progress) {
    if (m_transitionExits.isEmpty())
        return;
    if (m_triggeredSlideIdx < 0 || m_triggeredSlideIdx >= m_slides.size()) {
        m_transitionExits.clear();
        return;
    }
    const auto &transition = m_slides[m_triggeredSlideIdx]->transition();
    for (const auto &weak : std::as_const(m_transitionExits)) {
        const auto layer = weak.lock();
        if (!layer || layer->visibilitySetByHand())
            continue;
        // Keep the layer's last pose. The two sides share a mask and clock,
        // even when an explicit exit on a different layer lasts longer.
        auto state = layer->animState();
        state.maskType = 0;
        state.particleMode = 0;
        state.alphaMul = 1.f;
        transition.apply(progress, true, state);
        layer->setAnimState(state);
        layer->setAlpha(leavingAlpha(layer.get(), progress));
    }
    if (progress >= 1.f)
        m_transitionExits.clear();
}

bool SlidesModel::previousSlideExitDrivesLayer(const BaseLayer *layer) const {
    if (m_transitionExits.contains(layer))
        return true;
    const int prev = m_previousTriggeredSlideIdx;
    if (!layer || prev == m_triggeredSlideIdx || prev < 0 || prev >= m_slides.size() || !m_slides.at(prev))
        return false;
    const LayersModel *prevSlide = m_slides.at(prev).get();
    return prevSlide->outroRunning() && prevSlide->containsLayer(layer);
}

bool SlidesModel::fadeOutLeftSlideLayer(BaseLayer *layer, float valF) {
    // Next to the triggered slide, the left slide's layers are at localIdx 1 and fade there.
    // After a jump they are upcoming or hidden again in the visibility matrix, and would be
    // cut to 0% every frame while the left slide may still be fading them in its exit.
    const int prev = m_previousTriggeredSlideIdx;
    if (!layer || prev == m_triggeredSlideIdx || prev < 0 || prev >= m_slides.size() || !m_slides.at(prev)
        || !m_slides.at(prev)->containsLayer(layer))
        return false;
    if (layer->alpha() > 0.f && !previousSlideExitDrivesLayer(layer))
        layer->setAlpha(leavingAlpha(layer, valF));
    return true;
}

void SlidesModel::onSlideVisibilityChanged(int slideIdx) {
    if (slideIdx != m_triggeredSlideIdx)
        return;
    const auto &incoming = m_slides[slideIdx];
    if (!m_transitionExits.isEmpty()) {
        const float progress = incoming->timelineRunning()
            ? incoming->transitionProgress(incoming->timelinePositionMs())
            : incoming->getLayersVisibility() / 100.f;
        advanceTransitionExits(progress);
    }
    if (!slideHasTimelineKeyframes(slideIdx))
        return;

    int value = slide(slideIdx)->getLayersVisibility();
    float valF = static_cast<float>(value) * 0.01f;

    std::vector<std::pair<BaseLayer*, int>> layers = m_visibilityModel->getLayersVisibility(slideIdx);
    for (int i = 0; i < static_cast<int>(layers.size()); i++) {
        if (!layers[i].first || layers[i].first->visibilitySetByHand())
            continue;
        int localIdx = layers[i].second;

        if (localIdx == 0) {
            // The intro just applied every own layer at full precision. A
            // first frame below 1% rounds down to zero in the slide envelope;
            // writing it back would stop media and fire commands a second time.
            if (slide(slideIdx)->timelineRunning() || slide(slideIdx)->isLayerTimelineDriven(layers[i].first))
                continue;
            layers[i].first->setAlpha(valF * layers[i].first->maximumAlpha());
            continue;
        }
        else if (localIdx < 0) {  // Upcoming
            if (!fadeOutLeftSlideLayer(layers[i].first, valF))
                layers[i].first->setAlpha(0.f);
            if (-localIdx <= PresentationSettings::updateUpcomingSlideCount()) {
                layers[i].first->setShouldPreLoad(true);
            }
            continue;
        }

        localIdx -= layers[i].first->keepVisibilityForNumSlides();
        if (localIdx <= 0) {
            // Kept from an earlier slide; animated by this slide's timeline when it has a track.
            if (!slide(slideIdx)->isLayerTimelineDriven(layers[i].first))
                layers[i].first->setAlpha(1.f); // 100%
            continue;
        }
        else if (localIdx == 1) {
            if (layers[i].first->alpha() > 0.f && !previousSlideExitDrivesLayer(layers[i].first))
                layers[i].first->setAlpha(leavingAlpha(layers[i].first, valF));
            continue;
        }
        else {
            if (!fadeOutLeftSlideLayer(layers[i].first, valF))
                layers[i].first->setAlpha(0.f); // 0%
            if (layers[i].first->alpha() <= 0.f)
                layers[i].first->setShouldUpdate(false);
            continue;
        }
    }

    if (m_previousTriggeredSlideIdx != m_triggeredSlideIdx
        && m_previousTriggeredSlideIdx >= 0 && m_previousTriggeredSlideIdx < m_slides.size()
        && slide(m_previousTriggeredSlideIdx)->getLayersVisibility() > 0
        && !slide(m_previousTriggeredSlideIdx)->outroRunning()) {
        slide(m_previousTriggeredSlideIdx)->setLayersVisibility(100 - value, false);
        updateSlide(m_previousTriggeredSlideIdx);
    }
}

void SlidesModel::startTimeline(int slideIdx) {
    if (slideIdx < 0 || slideIdx >= m_slides.size())
        return;
    m_slides[slideIdx]->startTimeline();
}

void SlidesModel::startTimelineFrom(int slideIdx, int startMs) {
    if (slideIdx < 0 || slideIdx >= m_slides.size())
        return;
    m_slides[slideIdx]->startTimelineFrom(startMs);
}

void SlidesModel::startTimelineReverse(int slideIdx) {
    if (slideIdx < 0 || slideIdx >= m_slides.size())
        return;
    m_slides[slideIdx]->startTimelineReverse();
}

void SlidesModel::startTimelineIntro(int slideIdx) {
    if (slideIdx < 0 || slideIdx >= m_slides.size())
        return;
    m_slides[slideIdx]->startTimelineIntro();
}

void SlidesModel::startTimelineOutro(int slideIdx, int fromOutroMs) {
    if (slideIdx < 0 || slideIdx >= m_slides.size())
        return;
    m_slides[slideIdx]->startTimelineOutro(fromOutroMs);
}

void SlidesModel::stopTimeline(int slideIdx) {
    if (slideIdx < 0 || slideIdx >= m_slides.size())
        return;
    m_slides[slideIdx]->stopTimeline();
}

void SlidesModel::stopOutro(int slideIdx) {
    if (slideIdx < 0 || slideIdx >= m_slides.size())
        return;
    m_slides[slideIdx]->stopOutro();
}

void SlidesModel::stopAllTimelines() {
    for (int i = 0; i < m_slides.size(); ++i) {
        if (m_slides[i])
            m_slides[i]->stopAllTimelines();
    }
}

bool SlidesModel::timelineRunning(int slideIdx) const {
    if (slideIdx < 0 || slideIdx >= m_slides.size())
        return false;
    return m_slides.at(slideIdx)->timelineRunning();
}

bool SlidesModel::timelineReversed(int slideIdx) const {
    if (slideIdx < 0 || slideIdx >= m_slides.size())
        return false;
    return m_slides.at(slideIdx)->timelineReversed();
}

int SlidesModel::timelineSlideIdx() const {
    // For backward compatibility: return first slide with running timeline
    for (int i = 0; i < m_slides.size(); ++i) {
        if (m_slides.at(i)->timelineRunning())
            return i;
    }
    return -1;
}

int SlidesModel::timelinePositionMs(int slideIdx) const {
    if (slideIdx < 0 || slideIdx >= m_slides.size())
        return 0;
    return m_slides.at(slideIdx)->timelinePositionMs();
}

bool SlidesModel::outroRunning(int slideIdx) const {
    if (slideIdx < 0 || slideIdx >= m_slides.size())
        return false;
    return m_slides.at(slideIdx)->outroRunning();
}

bool SlidesModel::slideHasTimelineKeyframes(int slideIdx) const {
    if (slideIdx < 0 || slideIdx >= m_slides.size())
        return false;
    return m_slides.at(slideIdx)->hasTimelineKeyframes();
}

void SlidesModel::jumpToIntroStart(int slideIdx) {
    if (slideIdx < 0 || slideIdx >= m_slides.size())
        return;
    m_slides[slideIdx]->jumpToIntroStart();
    updateSlide(slideIdx);
}

void SlidesModel::jumpToOutroStart(int slideIdx) {
    if (slideIdx < 0 || slideIdx >= m_slides.size())
        return;
    m_slides[slideIdx]->jumpToOutroStart();
    updateSlide(slideIdx);
}

bool SlidesModel::nextAnimationStep() {
    if (m_triggeredSlideIdx < 0 || m_triggeredSlideIdx >= m_slides.size() || !m_slides[m_triggeredSlideIdx])
        return false;
    return m_slides[m_triggeredSlideIdx]->playNextAnimationStep();
}

bool SlidesModel::previousAnimationStep() {
    if (m_triggeredSlideIdx < 0 || m_triggeredSlideIdx >= m_slides.size() || !m_slides[m_triggeredSlideIdx])
        return false;
    return m_slides[m_triggeredSlideIdx]->playPreviousAnimationStep();
}

bool SlidesModel::hasPendingAnimationStep() const {
    if (m_triggeredSlideIdx < 0 || m_triggeredSlideIdx >= m_slides.size() || !m_slides[m_triggeredSlideIdx])
        return false;
    return m_slides[m_triggeredSlideIdx]->hasPendingAnimationStep();
}

int SlidesModel::remainingAnimationSteps() const {
    return m_remainingAnimationSteps;
}

void SlidesModel::updateRemainingAnimationSteps() {
    int steps = 0;
    if (m_selectedSlideIdx == m_triggeredSlideIdx && m_triggeredSlideIdx >= 0
        && m_triggeredSlideIdx < m_slides.size() && m_slides[m_triggeredSlideIdx])
        steps = m_slides[m_triggeredSlideIdx]->remainingAnimationSteps();
    if (steps == m_remainingAnimationSteps)
        return;
    m_remainingAnimationSteps = steps;
    Q_EMIT remainingAnimationStepsChanged();
}

void SlidesModel::setAutoAdvanceEnabled(bool value) {
    if (m_autoAdvanceEnabled == value)
        return;
    m_autoAdvanceEnabled = value;
    updateAutoAdvance();
    Q_EMIT autoAdvanceEnabledChanged();
}

void SlidesModel::updateAutoAdvance() {
    if (!m_autoAdvanceTimer)
        return;
    const int idx = m_triggeredSlideIdx;
    LayersModel *s = idx >= 0 && idx < m_slides.size() ? m_slides[idx].get() : nullptr;
    if (!m_autoAdvanceEnabled || !s || s->autoAdvanceMs() <= 0 || nextNotSkippedSlideIdx(idx) < 0) {
        m_autoAdvanceTimer->stop();
        m_autoAdvanceSlide = -1;
        m_autoAdvanceHold.invalidate();
        return;
    }
    if (idx != m_autoAdvanceSlide) {
        m_autoAdvanceSlide = idx;
        m_autoAdvanceHold.invalidate();
    }
    if (!m_autoAdvanceTimer->isActive())
        m_autoAdvanceTimer->start();
}

void SlidesModel::onAutoAdvanceTick() {
    const int idx = m_triggeredSlideIdx;
    LayersModel *s = idx >= 0 && idx < m_slides.size() ? m_slides[idx].get() : nullptr;
    if (!s || idx != m_autoAdvanceSlide || !m_autoAdvanceEnabled || s->autoAdvanceMs() <= 0) {
        updateAutoAdvance();
        return;
    }
    // Wait for the actual fade or animation. Its length can differ from the default
    // slide fade, and the presenter can skip ahead or pause at a click step.
    if (s->getLayersVisibility() < 100 || s->hasPendingAnimationStep()
        || s->timelineRunning() || s->outroRunning()) {
        m_autoAdvanceHold.invalidate();
        return;
    }
    if (!m_autoAdvanceHold.isValid())
        m_autoAdvanceHold.start();
    if (m_autoAdvanceHold.elapsed() < s->autoAdvanceMs())
        return;

    // As "next slide": the next slide that is not skipped, selected too when the live slide was.
    m_autoAdvanceTimer->stop();
    const int next = nextNotSkippedSlideIdx(idx);
    if (next < 0)
        return;
    setSlideFadeTime(PresentationSettings::fadeDurationToNextSlide());
    if (m_selectedSlideIdx == idx)
        setSelectedSlideIdx(next);
    setTriggeredSlideIdx(next);
}

int SlidesModel::autoAdvanceRemainingMs() const {
    const int idx = m_triggeredSlideIdx;
    const LayersModel *s = idx >= 0 && idx < m_slides.size() ? m_slides[idx].get() : nullptr;
    if (!s || !m_autoAdvanceEnabled || s->autoAdvanceMs() <= 0 || idx != m_autoAdvanceSlide
        || !m_autoAdvanceTimer || !m_autoAdvanceTimer->isActive())
        return -1;
    if (!m_autoAdvanceHold.isValid())
        return s->autoAdvanceMs();
    return static_cast<int>(std::max<qint64>(0, s->autoAdvanceMs() - m_autoAdvanceHold.elapsed()));
}

bool SlidesModel::offerStepToWebLayers(bool forward) {
#ifdef WEB_LAYER
    if (m_triggeredSlideIdx < 0 || m_triggeredSlideIdx >= m_slides.size() || !m_slides[m_triggeredSlideIdx])
        return false;
    QSharedPointer<LayersModel> slide = m_slides[m_triggeredSlideIdx];
    std::vector<std::shared_ptr<BaseLayer>> webLayers;
    const int rows = slide->rowCount();
    for (int row = 0; row < rows; ++row) {
        std::shared_ptr<BaseLayer> layer = slide->rowLayerShared(row);
        if (!layer || layer->type() != BaseLayer::WEB || !layer->isEnabled() || layer->alpha() <= 0.f)
            continue;
        if (static_cast<WebLayer *>(layer.get())->takesSlideSteps())
            webLayers.push_back(std::move(layer));
    }
    if (webLayers.empty())
        return false;
    sgct::Log::Info(std::format("Slide keys: the {} key goes to {} web page(s) of slide {} first.",
                                forward ? "next" : "previous", webLayers.size(), m_triggeredSlideIdx + 1));

    // The slide steps once every page has handed the key back. A page that used it never
    // answers "not used", so the slide stays (the page took its own step).
    struct Offer {
        size_t waiting = 0;
        bool used = false;
    };
    auto offer = std::make_shared<Offer>();
    offer->waiting = webLayers.size();
    const quint64 id = ++m_webStepOfferId;
    const int slideIdx = m_triggeredSlideIdx;
    QPointer<SlidesModel> self(this);
    for (const auto &layer : webLayers) {
        static_cast<WebLayer *>(layer.get())->offerSlideStep(forward, [self, id, offer, forward, slideIdx](bool used) {
            if (!self || self->m_webStepOfferId != id)
                return;
            offer->used = offer->used || used;
            if (used)
                sgct::Log::Info("Slide keys: a web page used the key (its own step), the slide stays.");
            if (--offer->waiting != 0 || offer->used)
                return;
            sgct::Log::Info("Slide keys: no web page used the key, the slide steps.");
            // Queued: an answer can come right away (no renderer), and the step must not
            // re-enter the action that made the offer. Dropped if the slide changed meanwhile.
            QMetaObject::invokeMethod(self, [self, id, forward, slideIdx]() {
                if (self && self->m_webStepOfferId == id && self->m_triggeredSlideIdx == slideIdx)
                    Q_EMIT self->webSlideStep(forward);
                else
                    sgct::Log::Info("Slide keys: the step was dropped (the slide changed or a newer step came).");
            }, Qt::QueuedConnection);
        });
    }
    return true;
#else
    Q_UNUSED(forward);
    return false;
#endif
}

void SlidesModel::onWebPageSlideStep(quint64 webLayerId, bool forward) {
#ifdef WEB_LAYER
    // Only a page that is shown, on the triggered slide, steps the presentation: pages of other
    // slides keep running (preloaded or fading out) and must not change the slide. Once the
    // slide changed, the calling page is no longer on the triggered slide, so a page that keeps
    // calling steps the presentation once (or one animation step per call).
    bool shown = false;
    if (m_triggeredSlideIdx >= 0 && m_triggeredSlideIdx < m_slides.size() && m_slides[m_triggeredSlideIdx]) {
        QSharedPointer<LayersModel> slide = m_slides[m_triggeredSlideIdx];
        const int rows = slide->rowCount();
        for (int row = 0; row < rows && !shown; ++row) {
            std::shared_ptr<BaseLayer> layer = slide->rowLayerShared(row);
            shown = layer && layer->type() == BaseLayer::WEB &&
                    static_cast<WebLayer *>(layer.get())->webLayerId() == webLayerId && layer->isEnabled() &&
                    layer->alpha() > 0.f;
        }
    }
    if (!shown) {
        sgct::Log::Info(std::format("A web page asked for the {} slide but is not shown on the triggered slide ({}): ignored.",
                                    forward ? "next" : "previous", m_triggeredSlideIdx + 1));
        return;
    }
    sgct::Log::Info(std::format("A web page of slide {} asked for the {} slide.", m_triggeredSlideIdx + 1,
                                forward ? "next" : "previous"));
    // Ends a pending step key offer: a page that calls cplay.next() from its key handler and
    // leaves the key unused must not step the slide twice. Requests in the same moment collapse
    // into one step for the same reason.
    const quint64 id = ++m_webStepOfferId;
    const int slideIdx = m_triggeredSlideIdx;
    QPointer<SlidesModel> self(this);
    QMetaObject::invokeMethod(this, [self, id, forward, slideIdx]() {
        if (self && self->m_webStepOfferId == id && self->m_triggeredSlideIdx == slideIdx)
            Q_EMIT self->webSlideStep(forward);
        else
            sgct::Log::Info("The web page's slide step was dropped (the slide changed or a newer step came).");
    }, Qt::QueuedConnection);
#else
    Q_UNUSED(webLayerId);
    Q_UNUSED(forward);
#endif
}

int SlidesModel::slideTimelineVisibility(int slideIdx) const {
    if (slideIdx < 0 || slideIdx >= m_slides.size())
        return -1;
    return m_slides.at(slideIdx)->timelineVisibility();
}
