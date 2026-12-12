/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef PRESENTATIONTIMELINEMODEL_H
#define PRESENTATIONTIMELINEMODEL_H

#include "layersmodel.h"

#include <QAbstractListModel>
#include <QMetaObject>
#include <QPointer>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>
#include <memory>

class QTimer;
class SlidesModel;

// The whole presentation as a multi-layer timeline: one lane per layer, the master layers
// first, then the layers of each slide in slide order. A lane holds one segment per slide
// showing the layer (its owner and the slides it is kept visible in), each with the
// layer's visibility over that slide's intro and, in the last slide, its outro
// (see LayersModel::timelineViewOfLayer). Rebuilt while active.
// Edits take a slide index and the layer's row in that slide (a segment's "row"); each one
// is a single undo step.
class PresentationTimelineModel : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Owned by SlidesModel")

public:
    explicit PresentationTimelineModel(SlidesModel *slides, QObject *parent = nullptr);

    enum Roles {
        TitleRole = Qt::UserRole,
        TypeRole,
        // Slide owning the layer, -1 for the master.
        OwnerSlideRole,
        // Row of the layer in its owner slide.
        OwnerRowRole,
        // First and last slide showing the layer (the whole presentation for master layers).
        FirstSlideRole,
        LastSlideRole,
        MasterRole,
        // One map per slide in FirstSlide..LastSlide: timelineViewOfLayer() plus "slide".
        SegmentsRole
    };

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;

    // Rebuilds on changes only while active (the timeline window is shown).
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY activeChanged)
    bool active() const { return m_active; }
    void setActive(bool value);

    // One map per slide: name, introMs, outroMs, hasTimeline, animated, skipped,
    // steps (on-click step starts within the intro, ms).
    Q_PROPERTY(QVariantList slides READ slides NOTIFY slidesChanged)
    QVariantList slides() const { return m_slideInfo; }

    Q_PROPERTY(int masterLaneCount READ masterLaneCount NOTIFY slidesChanged)
    int masterLaneCount() const { return m_masterLaneCount; }

    Q_INVOKABLE void rebuild();

    // ---- Editing ---------------------------------------------------------------
    // phase 0: fade-in in the slide's intro, 1: fade-out in its outro (ms in that part).
    Q_INVOKABLE bool setFade(int slideIdx, int row, int phase, int startMs, int endMs);
    Q_INVOKABLE bool setFadeEasing(int slideIdx, int row, int phase, int easing);
    Q_INVOKABLE bool setFadeTrigger(int slideIdx, int row, int phase, int trigger);
    // Back to the slide fade (removes the effect shaping the fade).
    Q_INVOKABLE bool resetFade(int slideIdx, int row, int phase);
    Q_INVOKABLE bool moveKeyframe(int slideIdx, int row, int kfIdx, int localMs, double alpha, bool inOutro);
    // Keeps the layer in ownerRow of ownerSlide visible up to and including lastSlide.
    Q_INVOKABLE bool setSpan(int ownerSlide, int ownerRow, int lastSlide);
    Q_INVOKABLE QStringList easingNames() const;

    Q_PROPERTY(bool canUndo READ canUndo NOTIFY canUndoChanged)
    bool canUndo() const { return !m_undo.isEmpty(); }
    Q_INVOKABLE bool undo();

public Q_SLOTS:
    // Coalesces bursts of changes into one rebuild.
    void scheduleRebuild();

Q_SIGNALS:
    void activeChanged();
    void slidesChanged();
    void canUndoChanged();

private:
    struct Lane {
        QString title;
        QString type;
        int ownerSlide = -1;
        int ownerRow = -1;
        int firstSlide = 0;
        int lastSlide = 0;
        bool master = false;
        QVariantList segments;
    };

    void reconnectSlides();
    LayersModel *slideAt(int slideIdx) const;
    // Stores how the layer is in the slide before an edit, as one undo step.
    void pushUndo(LayersModel *slide, const std::shared_ptr<BaseLayer> &layer, bool span);
    void clearUndo();

    struct UndoStep {
        QPointer<LayersModel> slide;
        std::weak_ptr<BaseLayer> layer;
        // A keep-visibility change instead of a track edit.
        bool span = false;
        int keepVisibility = 0;
        LayersModel::TrackSnapshot track;
    };
    QList<UndoStep> m_undo;

    SlidesModel *m_slides;
    QTimer *m_rebuildTimer;
    bool m_active = false;
    QVector<Lane> m_lanes;
    QVariantList m_slideInfo;
    int m_masterLaneCount = 0;
    QList<QMetaObject::Connection> m_slideConnections;
};

#endif // PRESENTATIONTIMELINEMODEL_H
