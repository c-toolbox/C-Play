/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "presentationtimelinemodel.h"
#include "layersmodel.h"
#include "slidesmodel.h"
#include <layers/baselayer.h>

#include <QTimer>
#include <algorithm>

PresentationTimelineModel::PresentationTimelineModel(SlidesModel *slides, QObject *parent)
    : QAbstractListModel(parent)
    , m_slides(slides)
    , m_rebuildTimer(new QTimer(this))
{
    m_rebuildTimer->setSingleShot(true);
    m_rebuildTimer->setInterval(100);
    connect(m_rebuildTimer, &QTimer::timeout, this, &PresentationTimelineModel::rebuild);

    if (m_slides) {
        connect(m_slides, &SlidesModel::slideModelChanged, this, &PresentationTimelineModel::scheduleRebuild);
        connect(m_slides, &SlidesModel::presentationHasLoaded, this, &PresentationTimelineModel::scheduleRebuild);
        // Steps of another presentation cannot be undone here.
        connect(m_slides, &SlidesModel::presentationHasLoaded, this, &PresentationTimelineModel::clearUndo);
        if (m_slides->visibilityModel())
            connect(m_slides->visibilityModel(), &SlideVisibilityModel::keepVisibilityChanged,
                    this, &PresentationTimelineModel::scheduleRebuild);
        if (LayersModel *master = m_slides->masterSlide()) {
            connect(master, &LayersModel::layersModelChanged, this, &PresentationTimelineModel::scheduleRebuild);
            connect(master, &LayersModel::layersNameChanged, this, &PresentationTimelineModel::scheduleRebuild);
        }
    }
}

int PresentationTimelineModel::rowCount(const QModelIndex &parent) const {
    if (parent.isValid())
        return 0;
    return static_cast<int>(m_lanes.size());
}

QVariant PresentationTimelineModel::data(const QModelIndex &index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= m_lanes.size())
        return QVariant();
    const Lane &lane = m_lanes.at(index.row());
    switch (role) {
    case Qt::DisplayRole:
    case TitleRole:
        return lane.title;
    case TypeRole:
        return lane.type;
    case OwnerSlideRole:
        return lane.ownerSlide;
    case OwnerRowRole:
        return lane.ownerRow;
    case FirstSlideRole:
        return lane.firstSlide;
    case LastSlideRole:
        return lane.lastSlide;
    case MasterRole:
        return lane.master;
    case SegmentsRole:
        return lane.segments;
    case MediaRole:
        return lane.media;
    default:
        break;
    }
    return QVariant();
}

QHash<int, QByteArray> PresentationTimelineModel::roleNames() const {
    QHash<int, QByteArray> roles;
    roles[TitleRole] = "title";
    roles[TypeRole] = "layerType";
    roles[OwnerSlideRole] = "ownerSlide";
    roles[OwnerRowRole] = "ownerRow";
    roles[FirstSlideRole] = "firstSlide";
    roles[LastSlideRole] = "lastSlide";
    roles[MasterRole] = "master";
    roles[SegmentsRole] = "segments";
    roles[MediaRole] = "media";
    return roles;
}

void PresentationTimelineModel::setActive(bool value) {
    if (m_active == value)
        return;
    m_active = value;
    Q_EMIT activeChanged();
    if (m_active)
        rebuild();
    else
        m_rebuildTimer->stop();
}

void PresentationTimelineModel::scheduleRebuild() {
    if (m_active && !m_rebuildTimer->isActive())
        m_rebuildTimer->start();
}

void PresentationTimelineModel::reconnectSlides() {
    for (const auto &c : std::as_const(m_slideConnections))
        disconnect(c);
    m_slideConnections.clear();
    if (!m_slides)
        return;
    const QList<QSharedPointer<LayersModel>> slides = m_slides->snapshotSlides();
    for (const auto &s : slides) {
        if (!s)
            continue;
        LayersModel *slide = s.get();
        m_slideConnections.append(connect(slide, &LayersModel::timelineChanged, this, &PresentationTimelineModel::scheduleRebuild));
        m_slideConnections.append(connect(slide, &LayersModel::layersModelChanged, this, &PresentationTimelineModel::scheduleRebuild));
        m_slideConnections.append(connect(slide, &LayersModel::layersNameChanged, this, &PresentationTimelineModel::scheduleRebuild));
        m_slideConnections.append(connect(slide, &LayersModel::slideSkippedChanged, this, &PresentationTimelineModel::scheduleRebuild));
        m_slideConnections.append(connect(slide, &LayersModel::layerVisibilitySpanChanged, this, &PresentationTimelineModel::scheduleRebuild));
    }
}

void PresentationTimelineModel::rebuild() {
    m_rebuildTimer->stop();
    reconnectSlides();

    QVector<Lane> lanes;
    QVariantList slideInfo;
    int masterLanes = 0;

    if (m_slides) {
        const QList<QSharedPointer<LayersModel>> slides = m_slides->snapshotSlides();
        const int slideCount = static_cast<int>(slides.size());

        for (int s = 0; s < slideCount; ++s) {
            const LayersModel *slide = slides.at(s).get();
            QVariantMap info;
            info[QStringLiteral("name")] = slide ? slide->getLayersName() : QString();
            info[QStringLiteral("introMs")] = slide ? slide->viewIntroMs() : 0;
            info[QStringLiteral("outroMs")] = slide ? slide->viewOutroMs() : 0;
            info[QStringLiteral("hasTimeline")] = slide && slide->getHasTimeline();
            info[QStringLiteral("animated")] = slide && slide->hasTimelineKeyframes();
            info[QStringLiteral("skipped")] = slide && slide->slideSkipped();
            info[QStringLiteral("autoAdvanceMs")] = slide ? slide->autoAdvanceMs() : 0;
            QVariantList steps;
            if (slide && slide->hasTimelineKeyframes()) {
                const int introMs = slide->viewIntroMs();
                const QVariantList starts = slide->introStepStarts();
                for (const QVariant &v : starts) {
                    if (v.toInt() < introMs)
                        steps.append(v);
                }
            }
            info[QStringLiteral("steps")] = steps;
            slideInfo.append(info);
        }

        if (LayersModel *master = m_slides->masterSlide()) {
            const Layers masterLayers = master->getLayers();
            for (const auto &l : masterLayers) {
                if (!l.first)
                    continue;
                Lane lane;
                lane.title = QString::fromStdString(l.first->title());
                lane.type = QString::fromStdString(l.first->typeName());
                lane.ownerSlide = -1;
                lane.ownerRow = master->rowOfLayer(l.first.get());
                lane.firstSlide = 0;
                lane.lastSlide = std::max(0, slideCount - 1);
                lane.master = true;
                lane.media = mediaOf(l.first.get());
                lanes.append(lane);
                ++masterLanes;
            }
        }

        for (int owner = 0; owner < slideCount; ++owner) {
            const LayersModel *ownerSlide = slides.at(owner).get();
            if (!ownerSlide)
                continue;
            const Layers ownLayers = ownerSlide->getLayers();
            for (const auto &l : ownLayers) {
                const BaseLayer *layer = l.first.get();
                if (!layer)
                    continue;
                Lane lane;
                lane.title = QString::fromStdString(layer->title());
                lane.type = QString::fromStdString(layer->typeName());
                lane.ownerSlide = owner;
                lane.ownerRow = ownerSlide->rowOfLayer(layer);
                lane.firstSlide = owner;
                lane.lastSlide = std::clamp(owner + std::max(0, layer->keepVisibilityForNumSlides()), owner, slideCount - 1);
                lane.media = mediaOf(l.first.get());
                for (int s = lane.firstSlide; s <= lane.lastSlide; ++s) {
                    const LayersModel *slide = slides.at(s).get();
                    if (!slide)
                        continue;
                    QVariantMap segment = slide->timelineViewOfLayer(layer, s == lane.lastSlide);
                    if (segment.isEmpty())
                        continue;
                    segment[QStringLiteral("slide")] = s;
                    lane.segments.append(segment);
                }
                lanes.append(lane);
            }
        }
    }

    // Same lanes (an edit, a retiming): update in place so the view keeps its scroll position.
    if (lanes.size() == m_lanes.size() && !lanes.isEmpty()) {
        m_lanes = lanes;
        m_masterLaneCount = masterLanes;
        Q_EMIT dataChanged(index(0), index(static_cast<int>(m_lanes.size()) - 1));
    }
    else {
        beginResetModel();
        m_lanes = lanes;
        m_masterLaneCount = masterLanes;
        endResetModel();
    }
    m_slideInfo = slideInfo;
    Q_EMIT slidesChanged();
}

// ---- Editing ---------------------------------------------------------------------

LayersModel *PresentationTimelineModel::slideAt(int slideIdx) const {
    if (!m_slides || slideIdx < 0 || slideIdx >= m_slides->numberOfSlides())
        return nullptr;
    return m_slides->slide(slideIdx);
}

LayersModel *PresentationTimelineModel::ownerAt(int ownerSlide) const {
    if (ownerSlide == -1)
        return m_slides ? m_slides->masterSlide() : nullptr;
    return slideAt(ownerSlide);
}

void PresentationTimelineModel::pushUndo(LayersModel *slide, const std::shared_ptr<BaseLayer> &layer, bool span) {
    UndoStep step;
    step.kind = span ? UndoStep::Span : UndoStep::Track;
    step.slide = slide;
    step.layer = layer;
    step.keepVisibility = layer->keepVisibilityForNumSlides();
    if (!span)
        step.track = slide->snapshotTrack(layer.get());
    pushStep(step);
}

void PresentationTimelineModel::pushStep(const UndoStep &step) {
    m_undo.append(step);
    while (m_undo.size() > 100)
        m_undo.removeFirst();
    Q_EMIT canUndoChanged();
}

void PresentationTimelineModel::clearUndo() {
    if (m_undo.isEmpty())
        return;
    m_undo.clear();
    Q_EMIT canUndoChanged();
}

bool PresentationTimelineModel::setFade(int slideIdx, int row, int phase, int startMs, int endMs) {
    LayersModel *slide = slideAt(slideIdx);
    const std::shared_ptr<BaseLayer> layer = slide ? slide->rowLayerShared(row) : nullptr;
    if (!layer)
        return false;
    pushUndo(slide, layer, false);
    if (slide->setFadeRamp(layer.get(), phase, startMs, endMs))
        return true;
    m_undo.removeLast();
    Q_EMIT canUndoChanged();
    return false;
}

bool PresentationTimelineModel::setFadeEasing(int slideIdx, int row, int phase, int easing) {
    LayersModel *slide = slideAt(slideIdx);
    const std::shared_ptr<BaseLayer> layer = slide ? slide->rowLayerShared(row) : nullptr;
    if (!layer)
        return false;
    pushUndo(slide, layer, false);
    if (slide->setFadeEasing(layer.get(), phase, easing))
        return true;
    m_undo.removeLast();
    Q_EMIT canUndoChanged();
    return false;
}

bool PresentationTimelineModel::setFadeTrigger(int slideIdx, int row, int phase, int trigger) {
    LayersModel *slide = slideAt(slideIdx);
    const std::shared_ptr<BaseLayer> layer = slide ? slide->rowLayerShared(row) : nullptr;
    if (!layer)
        return false;
    pushUndo(slide, layer, false);
    if (slide->setFadeTrigger(layer.get(), phase, trigger))
        return true;
    m_undo.removeLast();
    Q_EMIT canUndoChanged();
    return false;
}

bool PresentationTimelineModel::resetFade(int slideIdx, int row, int phase) {
    LayersModel *slide = slideAt(slideIdx);
    const std::shared_ptr<BaseLayer> layer = slide ? slide->rowLayerShared(row) : nullptr;
    if (!layer)
        return false;
    pushUndo(slide, layer, false);
    if (slide->resetFade(layer.get(), phase))
        return true;
    m_undo.removeLast();
    Q_EMIT canUndoChanged();
    return false;
}

bool PresentationTimelineModel::moveKeyframe(int slideIdx, int row, int kfIdx, int localMs, double alpha, bool inOutro) {
    LayersModel *slide = slideAt(slideIdx);
    const std::shared_ptr<BaseLayer> layer = slide ? slide->rowLayerShared(row) : nullptr;
    if (!layer)
        return false;
    pushUndo(slide, layer, false);
    if (slide->moveKeyframe(layer.get(), kfIdx, localMs, static_cast<float>(alpha), inOutro))
        return true;
    m_undo.removeLast();
    Q_EMIT canUndoChanged();
    return false;
}

bool PresentationTimelineModel::setSpan(int ownerSlide, int ownerRow, int lastSlide) {
    LayersModel *slide = slideAt(ownerSlide);
    const std::shared_ptr<BaseLayer> layer = slide ? slide->rowLayerShared(ownerRow) : nullptr;
    if (!layer || !m_slides || !m_slides->visibilityModel())
        return false;
    const int k = std::max(0, lastSlide - ownerSlide);
    if (k == layer->keepVisibilityForNumSlides())
        return false;
    pushUndo(slide, layer, true);
    if (m_slides->visibilityModel()->setKeepVisibility(layer.get(), k))
        return true;
    m_undo.removeLast();
    Q_EMIT canUndoChanged();
    return false;
}

bool PresentationTimelineModel::setAutoAdvance(int slideIdx, int ms) {
    LayersModel *slide = slideAt(slideIdx);
    ms = std::max(0, ms);
    if (!slide || slide->autoAdvanceMs() == ms)
        return false;
    UndoStep step;
    step.kind = UndoStep::AutoAdvance;
    step.slide = slide;
    step.autoAdvanceMs = slide->autoAdvanceMs();
    pushStep(step);
    slide->setAutoAdvanceMs(ms);
    return true;
}

QVariantMap PresentationTimelineModel::mediaOf(BaseLayer *layer) {
    QVariantMap m;
    // Only layers that play media have an end-of-file mode.
    const bool available = layer && layer->eofMode() >= 0;
    m[QStringLiteral("available")] = available;
    if (!available)
        return m;
    m[QStringLiteral("enabled")] = layer->loopTimeEnabled();
    m[QStringLiteral("start")] = layer->loopTimeA();
    m[QStringLiteral("end")] = layer->loopTimeB();
    // 0: pause at the end, otherwise loop.
    m[QStringLiteral("loop")] = layer->eofMode() != 0;
    return m;
}

QVariantMap PresentationTimelineModel::mediaSection(int ownerSlide, int ownerRow) const {
    LayersModel *slide = ownerAt(ownerSlide);
    const std::shared_ptr<BaseLayer> layer = slide ? slide->rowLayerShared(ownerRow) : nullptr;
    QVariantMap m = mediaOf(layer.get());
    if (layer && m.value(QStringLiteral("available")).toBool()) {
        // Known once the media is loaded on this machine (0 otherwise).
        m[QStringLiteral("duration")] = std::max(0.0, layer->duration());
        m[QStringLiteral("position")] = std::max(0.0, layer->position());
    }
    return m;
}

bool PresentationTimelineModel::setMediaSection(int ownerSlide, int ownerRow, bool enabled, double start, double end) {
    LayersModel *slide = ownerAt(ownerSlide);
    const std::shared_ptr<BaseLayer> layer = slide ? slide->rowLayerShared(ownerRow) : nullptr;
    if (!layer || layer->eofMode() < 0)
        return false;
    start = std::max(0.0, start);
    end = std::max(start, end);
    if (layer->loopTimeEnabled() == enabled && qFuzzyCompare(1.0 + layer->loopTimeA(), 1.0 + start)
        && qFuzzyCompare(1.0 + layer->loopTimeB(), 1.0 + end))
        return false;
    UndoStep step;
    step.kind = UndoStep::Media;
    step.slide = slide;
    step.layer = layer;
    step.mediaEnabled = layer->loopTimeEnabled();
    step.mediaStart = layer->loopTimeA();
    step.mediaEnd = layer->loopTimeB();
    pushStep(step);
    layer->setLoopTime(start, end, enabled);
    slide->setLayersNeedsSave(true);
    scheduleRebuild();
    return true;
}

std::shared_ptr<BaseLayer> PresentationTimelineModel::moveLayerOwner(LayersModel *from, const std::shared_ptr<BaseLayer> &layer,
                                                                    int toSlide, int keep, QVector<SlideTrack> tracks) {
    if (!m_slides || !from || !layer)
        return nullptr;
    const QList<QSharedPointer<LayersModel>> slides = m_slides->snapshotSlides();
    const int count = static_cast<int>(slides.size());
    int fromIdx = -1;
    for (int i = 0; i < count; ++i) {
        if (slides[i].get() == from)
            fromIdx = i;
    }
    if (fromIdx < 0 || toSlide < 0 || toSlide >= count || !slides[toSlide] || toSlide == fromIdx)
        return nullptr;
    LayersModel *to = slides[toSlide].get();
    const int ownerRow = from->rowOfLayer(layer.get());
    if (ownerRow < 0)
        return nullptr;

    // Each slide keeps its row and animation of the layer.
    if (tracks.isEmpty()) {
        for (const auto &s : slides) {
            const int row = s ? s->rowOfLayer(layer.get()) : -1;
            if (row >= 0)
                tracks.append({QPointer<LayersModel>(s.get()), row, s->snapshotTrack(layer.get())});
        }
    }
    int targetRow = 0;
    for (const SlideTrack &t : std::as_const(tracks)) {
        if (t.slide == to)
            targetRow = t.row;
    }

    const Layers before = to->getLayers();
    RemovedLayer removed = from->takeLayer(ownerRow);
    if (removed.data.isEmpty())
        return nullptr;
    const RemovedLayer original = removed;
    removed.row = targetRow;
    if (!to->restoreLayer(removed)) {
        from->restoreLayer(original);
        return nullptr;
    }
    std::shared_ptr<BaseLayer> moved;
    for (const auto &l : to->getLayers()) {
        bool known = false;
        for (const auto &b : before)
            known = known || b.first == l.first;
        if (!known && l.first)
            moved = l.first;
    }
    if (!moved)
        return nullptr;
    // restoreLayer creates a new object on both move and undo. Earlier edits (including
    // earlier moves) must follow it even after the retired layer has been destroyed.
    for (UndoStep &step : m_undo) {
        if (step.layer.lock() == layer)
            step.layer = moved;
    }
    moved->setKeepVisibilityForNumSlides(std::max(0, keep));
    to->setLayersNeedsSave(true);
    m_slides->rebuildReferences();

    for (const SlideTrack &t : std::as_const(tracks)) {
        if (!t.slide)
            continue;
        LayersModel::TrackSnapshot snapshot = t.track;
        // Only the layer's track: the slide keeps its current timing.
        const LayersModel::TrackSnapshot now = t.slide->snapshotTrack(nullptr);
        snapshot.duration = now.duration;
        snapshot.outroStart = now.outroStart;
        t.slide->restoreTrack(moved.get(), snapshot);
        const int row = t.slide->rowOfLayer(moved.get());
        if (row >= 0 && t.row >= 0 && t.row < t.slide->rowCount() && row != t.row)
            t.slide->moveLayer(row, t.row);
    }
    Q_EMIT m_slides->visibilityModel()->keepVisibilityChanged(moved.get());
    m_slides->setSlidesNeedsSave(true);
    Q_EMIT m_slides->slideModelChanged();
    return moved;
}

bool PresentationTimelineModel::moveToSlide(int ownerSlide, int ownerRow, int toSlide, bool keepSpanLength) {
    LayersModel *from = slideAt(ownerSlide);
    const std::shared_ptr<BaseLayer> layer = from ? from->rowLayerShared(ownerRow) : nullptr;
    if (!layer || !m_slides || toSlide == ownerSlide || toSlide < 0 || toSlide >= m_slides->numberOfSlides())
        return false;
    // Only own layers change owner (a reference in that row belongs to an earlier slide).
    bool own = false;
    for (const auto &l : from->getLayers())
        own = own || l.first == layer;
    if (!own)
        return false;

    const int keep = layer->keepVisibilityForNumSlides();
    const int last = ownerSlide + std::max(0, keep);
    UndoStep step;
    step.kind = UndoStep::Move;
    step.slide = from;
    step.keepVisibility = keep;
    const QList<QSharedPointer<LayersModel>> slides = m_slides->snapshotSlides();
    for (const auto &s : slides) {
        const int row = s ? s->rowOfLayer(layer.get()) : -1;
        if (row >= 0)
            step.tracks.append({QPointer<LayersModel>(s.get()), row, s->snapshotTrack(layer.get())});
    }
    const int newKeep = keepSpanLength ? std::min(std::max(0, keep), m_slides->numberOfSlides() - 1 - toSlide)
                                       : std::max(0, last - toSlide);
    const std::shared_ptr<BaseLayer> moved = moveLayerOwner(from, layer, toSlide, std::max(0, newKeep), {});
    if (!moved)
        return false;
    step.layer = moved;
    pushStep(step);
    return true;
}

QStringList PresentationTimelineModel::easingNames() const {
    return m_slides && m_slides->masterSlide() ? m_slides->masterSlide()->easingNames() : QStringList();
}

bool PresentationTimelineModel::undo() {
    while (!m_undo.isEmpty()) {
        const UndoStep step = m_undo.takeLast();
        const std::shared_ptr<BaseLayer> layer = step.layer.lock();
        if (!step.slide || (!layer && step.kind != UndoStep::AutoAdvance))
            continue;
        bool done = false;
        switch (step.kind) {
        case UndoStep::Span:
            done = m_slides && m_slides->visibilityModel()
                && m_slides->visibilityModel()->setKeepVisibility(layer.get(), step.keepVisibility);
            break;
        case UndoStep::Track:
            done = step.slide->restoreTrack(layer.get(), step.track);
            break;
        case UndoStep::AutoAdvance:
            step.slide->setAutoAdvanceMs(step.autoAdvanceMs);
            done = true;
            break;
        case UndoStep::Media:
            layer->setLoopTime(step.mediaStart, step.mediaEnd, step.mediaEnabled);
            step.slide->setLayersNeedsSave(true);
            scheduleRebuild();
            done = true;
            break;
        case UndoStep::Move: {
            // Back to the old owner, with the span and every slide's track and row from before.
            LayersModel *owner = nullptr;
            const QList<QSharedPointer<LayersModel>> slides = m_slides ? m_slides->snapshotSlides() : QList<QSharedPointer<LayersModel>>();
            int oldIdx = -1;
            for (int i = 0; i < slides.size(); ++i) {
                if (slides[i].get() == step.slide)
                    oldIdx = i;
                for (const auto &l : slides[i] ? slides[i]->getLayers() : Layers()) {
                    if (l.first == layer)
                        owner = slides[i].get();
                }
            }
            done = owner && oldIdx >= 0 && moveLayerOwner(owner, layer, oldIdx, step.keepVisibility, step.tracks);
            break;
        }
        }
        if (done) {
            Q_EMIT canUndoChanged();
            return true;
        }
    }
    Q_EMIT canUndoChanged();
    return false;
}
