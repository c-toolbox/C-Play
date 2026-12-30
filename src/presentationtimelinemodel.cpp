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
#include <layers/controllayer.h>
#include <layers/restlayer.h>
#include "utils/showrehearsal.h"
#ifdef CLUX_SUPPORT
#include "application.h"
#include "clux/cluxpreviewrenderer.h"
#endif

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

namespace {
QVariantList describeSlides(const QList<QSharedPointer<LayersModel>> &slides) {
    QVariantList result;
    for (const auto &slide : slides) {
        QVariantMap info;
        info[QStringLiteral("name")] = slide ? slide->getLayersName() : QString();
        const int introMs = slide ? slide->viewIntroMs() : 0;
        info[QStringLiteral("introMs")] = introMs;
        info[QStringLiteral("outroMs")] = slide ? slide->viewOutroMs() : 0;
        info[QStringLiteral("hasTimeline")] = slide && slide->getHasTimeline();
        info[QStringLiteral("animated")] = slide && slide->hasTimelineKeyframes();
        info[QStringLiteral("skipped")] = !slide || slide->slideSkipped();
        info[QStringLiteral("autoAdvanceMs")] = slide ? slide->autoAdvanceMs() : 0;
        QVariantList steps;
        if (slide && slide->hasTimelineKeyframes()) {
            const QVariantList starts = slide->introStepStarts();
            for (const QVariant &v : starts) {
                if (v.toInt() < introMs)
                    steps.append(v);
            }
        }
        info[QStringLiteral("steps")] = steps;
        result.append(info);
    }
    return result;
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

        slideInfo = describeSlides(slides);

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
                    const auto *next = s + 1 < slideCount ? slides.at(s + 1).get() : nullptr;
                    QVariantMap segment = slide->timelineViewOfLayer(layer, s == lane.lastSlide, next);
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

namespace {
using namespace Qt::StringLiterals;

bool isCommand(const BaseLayer &layer) {
    return layer.type() == BaseLayer::REST || layer.type() == BaseLayer::TCP || layer.type() == BaseLayer::CONTROL;
}

void readCue(cplay::rehearsal::Cues &cues, const BaseLayer &layer, qint64 at) {
    if (layer.type() == BaseLayer::REST) {
        const auto &rest = static_cast<const RestLayer &>(layer);
        cues.rest(rest.method(), QString::fromStdString(rest.url()), at);
    } else if (layer.type() == BaseLayer::CONTROL) {
        const auto &control = static_cast<const ControlLayer &>(layer);
        cues.control(QString::fromStdString(control.operation()), QString::fromStdString(control.parameter()), at);
    } else {
        ++cues.unmodelled;
    }
}

// Keep both layer opacity (which drives playback) and the render-time modifiers.
QVariantMap layerReport(BaseLayer &layer, int owner, const LayersModel::RehearsalSample &sample,
                        qint64 elapsedMs, bool exiting, bool inSpan) {
    using namespace cplay::rehearsal;
    const auto &a = sample.animation;
    QVariantMap report{{u"title"_s, QString::fromStdString(layer.title())},
                       {u"type"_s, QString::fromStdString(layer.typeName())},
                       {u"owner"_s, owner}, {u"exiting"_s, exiting}, {u"inSpan"_s, inSpan},
                       {u"alpha"_s, sample.alpha}, {u"visibility"_s, sample.alpha * a.alphaMul},
                       {u"effects"_s, sample.effects}, {u"keyframes"_s, sample.keyframes}};
    if (layer.eofMode() >= 0 && inSpan) {
        const bool section = layer.loopTimeEnabled();
        const auto time = mediaTime(elapsedMs, layer.duration(), section ? layer.loopTimeA() : 0.,
                                    section ? layer.loopTimeB() : 0., layer.eofMode() != 0);
        report[u"playing"_s] = sample.alpha > 0 && !time.paused;
        report[u"position"_s] = time.seconds;
        report[u"elapsedOnly"_s] = !time.lengthKnown;
    }
    if (a.hasMask()) {
        report[u"mask"_s] = a.maskProgress;
        report[u"maskInverted"_s] = a.maskInvert != 0;
    }
    if (a.hasParticles())
        report[u"particles"_s] = a.particleProgress;
    if (a.scale != 1.f)
        report[u"scale"_s] = a.scale;
    if (a.spin != 0.f)
        report[u"spin"_s] = a.spin;
    if (a.move != glm::vec2(0.f))
        report[u"move"_s] = QVariantList{a.move.x, a.move.y};
    if (a.rotateOffset != glm::vec3(0.f)) {
        const auto v = layer.rotate() + a.rotateOffset;
        report[u"rotation"_s] = QVariantList{v.x, v.y, v.z};
    }
    if (a.translateOffset != glm::vec3(0.f)) {
        const auto v = layer.translate() + a.translateOffset;
        report[u"translation"_s] = QVariantList{v.x, v.y, v.z};
    }
    if (a.planeAngleOffset != glm::vec3(0.f) || a.planePosOffset != glm::vec3(0.f)) {
        report[u"angles"_s] = QVariantList{layer.planeAzimuth() + a.planeAngleOffset.x,
            layer.planeElevation() + a.planeAngleOffset.y, layer.planeRoll() + a.planeAngleOffset.z};
        const auto horizontal = layer.planeCircular() ? layer.planeCentreDegrees() : layer.planeHorizontal();
        report[u"plane"_s] = QVariantList{horizontal + a.planePosOffset.x, layer.planeVertical() + a.planePosOffset.y,
                                         layer.planeDistance() + a.planePosOffset.z};
        report[u"circular"_s] = layer.planeCircular();
    }
    return report;
}
}

QVariantMap PresentationTimelineModel::rehearsalState(qint64 showMs, int manualHoldMs, int clickWaitMs,
                                                       bool includeHidden) const {
    return sampleShow(showMs, manualHoldMs, clickWaitMs, includeHidden, -1, nullptr);
}

QVariantMap PresentationTimelineModel::slideStartInfo(int slide, int manualHoldMs, int clickWaitMs) const {
    if (slide < 0)
        return {};
    return sampleShow(0, manualHoldMs, clickWaitMs, false, slide, nullptr);
}

QList<PresentationTimelineModel::StartLayer> PresentationTimelineModel::startLayers(
        int slide, int manualHoldMs, int clickWaitMs) const {
    QList<StartLayer> layers;
    sampleShow(0, manualHoldMs, clickWaitMs, false, slide, &layers);
    return layers;
}

QVariantMap PresentationTimelineModel::sampleShow(qint64 showMs, int manualHoldMs, int clickWaitMs,
        bool includeHidden, int beforeSlide, QList<StartLayer> *restore) const {
    using namespace Qt::StringLiterals;
    using namespace cplay::rehearsal;
    if (!m_slides)
        return {};
    const auto slides = m_slides->snapshotSlides();
    const auto info = describeSlides(slides);
    const bool entry = beforeSlide >= 0;
    if (beforeSlide >= slides.size() || (entry && !slides[beforeSlide]))
        return {};
    const auto clocks = schedule(entry ? info.first(beforeSlide) : info, manualHoldMs, clickWaitMs);
    if (clocks.isEmpty() && !entry)
        return {};

    const qint64 end = clocks.isEmpty() ? 0 : clocks.last().end();
    const qint64 duration = entry ? end : end + slides[clocks.last().slide]->viewOutroMs();
    const qint64 now = entry ? end : std::clamp<qint64>(showMs, 0, duration);
    int current = -1;
    QVariantList plan;
    for (int i = 0; i < clocks.size(); ++i) {
        const auto &clock = clocks[i];
        if (clock.start <= now)
            current = i;
        if (entry)
            continue;
        plan.append(QVariantMap{{u"slide"_s, clock.slide}, {u"start"_s, clock.start},
            {u"holdStart"_s, clock.holdStart()}, {u"end"_s, clock.end()},
            {u"steps"_s, info[clock.slide].toMap().value(u"steps"_s)},
            {u"label"_s, u"%1. %2"_s.arg(clock.slide + 1).arg(slides[clock.slide]->getLayersName())}});
    }
    int waiting = 0;
    const int local = current < 0 ? 0 : clocks[current].animationTime(now, &waiting);
    const bool finalExit = !entry && now >= end;
    const auto *incoming = current < 0 ? nullptr : slides[clocks[current].slide].get();
    const float fade = incoming ? incoming->transitionProgress(local) : 0.f;
    Cues cues;
    QVariantList layers;
    QSet<const BaseLayer *> seen;
    QHash<const BaseLayer *, qint64> starts;
    QHash<const BaseLayer *, int> owners;

    // Master layers are independent of slide triggers. Use their configured
    // visibility as the initial condition, with a skipped master suppressed.
    const auto *master = m_slides->masterSlide();
    for (const auto &layer : master->renderOrderShared()) {
        if (!layer)
            continue;
        LayersModel::RehearsalSample sample;
        sample.alpha = master->slideSkipped() ? 0.f : layer->alpha();
        if (isCommand(*layer)) {
            if (sample.alpha > 0)
                readCue(cues, *layer, 0);
        } else if (includeHidden || sample.alpha > 0) {
            if (restore && layer->eofMode() >= 0)
                restore->append({layer, sample, now});
            layers.append(layerReport(*layer, -1, sample, now, false, sample.alpha > 0));
        }
    }
    for (int i = 0; i < slides.size(); ++i) {
        if (slides[i]) {
            for (const auto &owned : slides[i]->getLayers())
                owners.insert(owned.first.get(), i);
        }
    }

    // Only the active slide and its predecessor can still have running layers.
    // Avoid evaluating the animation tracks of unrelated media on every seek.
    QSet<const BaseLayer *> players;
    for (int i = std::max(0, current - 1); i <= current; ++i) {
        for (const auto &layer : slides[clocks[i].slide]->renderOrderShared()) {
            if (layer && layer->eofMode() >= 0)
                players.insert(layer.get());
        }
    }

    // Visit the cue boundaries only. Earlier slides contribute scene actions,
    // transport changes and the last start of a carried player. No frames are run.
    for (int i = 0; i <= current; ++i) {
        const auto &cue = clocks[i];
        const auto &slide = slides[cue.slide];
        const bool previous = !entry && i == current - 1 && !finalExit;
        const bool leaving = previous || (i == current && finalExit);
        const qint64 exitTime = now - cue.end();
        const bool hasExit = slide->hasTimelineKeyframes() && slide->hasOutro();
        const int time = i == current ? local : cue.intro;
        const auto at = [&](int ms, bool afterClick) {
            return ms > cue.intro ? cue.end() + ms - cue.intro : cue.timeOf(ms, afterClick);
        };
        const auto order = slide->renderOrderShared();
        for (const auto &layer : order) {
            if (!layer)
                continue;
            const auto *key = layer.get();
            if (isCommand(*layer)) {
                if (!seen.contains(key) && layer->maximumAlpha() > 0)
                    readCue(cues, *layer, cue.start);
                seen.insert(key);
                continue;
            }
            const bool carried = previous && incoming->containsLayer(key);
            const bool paired = previous && !carried && incoming->transition().spatial()
                && slide->acceptsTransition(key, cplay::anim::EffectPhase::Outro);
            const bool ownExit = hasExit && !paired;
            const bool draw = i == current || (previous && !carried && (ownExit ? exitTime < slide->viewOutroMs() : fade < 1.f));
            if (!draw && !players.contains(key))
                continue;
            const int exitMs = draw && leaving && ownExit ? int(exitTime) : -1;
            auto sample = slide->rehearsalSample(slide->rowOfLayer(key), time, exitMs);
            if (draw && leaving && !ownExit) {
                const float mix = finalExit ? float(exitTime) / slide->viewOutroMs() : fade;
                sample.alpha = std::min(sample.alpha, layer->maximumAlpha() * (1.f - mix));
                if (paired) {
                    incoming->transition().apply(mix, true, sample.animation);
                    sample.effects = {QString::fromUtf8(cplay::anim::effectPresetName(incoming->transition().preset))};
                }
            }
            qint64 elapsedMs = 0;
            if (players.contains(key)) {
                qint64 start = starts.value(key, cue.start);
                if (sample.restartMs >= 0)
                    start = at(sample.restartMs, !sample.restartOnArrival);
                if (sample.alpha > 0.f) {
                    starts.insert(key, start);
                    elapsedMs = now - start;
                } else {
                    // A player pauses on the first zero frame. Its position
                    // stays there until it starts again from the in point.
                    const qint64 paused = sample.pauseMs > sample.restartMs ? at(sample.pauseMs, false)
                        : leaving ? now : cue.start;
                    elapsedMs = paused - start;
                    starts.remove(key);
                }
            }
            if (draw) {
                if (restore)
                    restore->append({layer, sample, elapsedMs});
                seen.insert(key);
                layers.append(layerReport(*layer, owners.value(key), sample, elapsedMs, leaving, true));
            }
        }
    }
    if (includeHidden) {
        for (int i = 0; i < slides.size(); ++i) {
            if (!slides[i])
                continue;
            for (const auto &owned : slides[i]->getLayers()) {
                if (owned.first && !seen.contains(owned.first.get()) && !isCommand(*owned.first))
                    layers.append(layerReport(*owned.first, i, {}, 0, false, false));
            }
        }
    }
    QVariantMap result{{u"plan"_s, plan}, {u"current"_s, current}, {u"now"_s, now},
        {u"duration"_s, duration}, {u"local"_s, local}, {u"waiting"_s, waiting},
        {u"finalExit"_s, finalExit}, {u"layers"_s, layers}, {u"unmodelled"_s, cues.unmodelled},
        {u"lightingCues"_s, cues.lightingCues}, {u"scenes"_s, cues.scenes.keys()}};
    if (cues.hasPlayer) {
        result[u"player"_s] = QVariantMap{{u"playing"_s, cues.playing}, {u"source"_s, cues.source}, {u"section"_s, cues.section},
            {u"known"_s, cues.positionKnown}, {u"position"_s, cues.positionAt(now)}, {u"speed"_s, cues.speed}};
    }
    if (entry) {
        // A scene explicitly set on the incoming slide must not race a restore
        // request for that scene. Keep unrelated lighting outside the show alone.
        Cues target;
        for (const auto &layer : slides[beforeSlide]->getLayers()) {
            if (layer.first && isCommand(*layer.first) && layer.first->maximumAlpha() > 0)
                readCue(target, *layer.first, now);
        }
        // Jumping back must also turn off scenes first introduced later in
        // this show. Never take ownership of another show's light settings.
        Cues future;
        for (int i = beforeSlide + 1; i < slides.size(); ++i) {
            if (!slides[i] || slides[i]->slideSkipped())
                continue;
            for (const auto &owned : slides[i]->getLayers()) {
                if (owned.first && owned.first->type() == BaseLayer::REST && owned.first->maximumAlpha() > 0)
                    readCue(future, *owned.first, 0);
            }
        }
        cues.sceneNames.unite(future.sceneNames);
        cues.servers.unite(future.servers);
        if (target.replacedScenes)
            cues.sceneNames.clear();
        else
            cues.sceneNames.subtract(target.sceneNames);
        result[u"sceneNames"_s] = cues.sceneNames.values();
        result[u"servers"_s] = cues.servers.values();
        result[u"previous"_s] = current < 0 ? -1 : clocks[current].slide;
        return result;
    }
#ifdef CLUX_SUPPORT
    if (!cues.scenes.isEmpty() && Application::isCreated()) {
        if (const auto *client = Application::instance().cluxClient(); client && client->nLights() > 0)
            result[u"lights"_s] = CLuxPreviewRenderer::sceneSnapshot(client->scenes(), cues.scenes, now, client->nLights());
    }
#endif
    return result;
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

bool PresentationTimelineModel::keepStep(bool edited) {
    if (edited) {
        Q_EMIT undoStepAdded();
    } else {
        m_undo.removeLast();
        Q_EMIT canUndoChanged();
    }
    return edited;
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
    return keepStep(slide->setFadeRamp(layer.get(), phase, startMs, endMs));
}

bool PresentationTimelineModel::setFadeEasing(int slideIdx, int row, int phase, int easing) {
    LayersModel *slide = slideAt(slideIdx);
    const std::shared_ptr<BaseLayer> layer = slide ? slide->rowLayerShared(row) : nullptr;
    if (!layer)
        return false;
    pushUndo(slide, layer, false);
    return keepStep(slide->setFadeEasing(layer.get(), phase, easing));
}

bool PresentationTimelineModel::setFadeTrigger(int slideIdx, int row, int phase, int trigger) {
    LayersModel *slide = slideAt(slideIdx);
    const std::shared_ptr<BaseLayer> layer = slide ? slide->rowLayerShared(row) : nullptr;
    if (!layer)
        return false;
    pushUndo(slide, layer, false);
    return keepStep(slide->setFadeTrigger(layer.get(), phase, trigger));
}

bool PresentationTimelineModel::resetFade(int slideIdx, int row, int phase) {
    LayersModel *slide = slideAt(slideIdx);
    const std::shared_ptr<BaseLayer> layer = slide ? slide->rowLayerShared(row) : nullptr;
    if (!layer)
        return false;
    pushUndo(slide, layer, false);
    return keepStep(slide->resetFade(layer.get(), phase));
}

bool PresentationTimelineModel::moveKeyframe(int slideIdx, int row, int kfIdx, int localMs, double alpha, bool inOutro) {
    LayersModel *slide = slideAt(slideIdx);
    const std::shared_ptr<BaseLayer> layer = slide ? slide->rowLayerShared(row) : nullptr;
    if (!layer)
        return false;
    pushUndo(slide, layer, false);
    return keepStep(slide->moveKeyframe(layer.get(), kfIdx, localMs, static_cast<float>(alpha), inOutro));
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
    return keepStep(m_slides->visibilityModel()->setKeepVisibility(layer.get(), k));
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
    return keepStep(true);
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
    return keepStep(true);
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
    m_slides->followLayerInUndo(layer, moved);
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
    return keepStep(true);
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
