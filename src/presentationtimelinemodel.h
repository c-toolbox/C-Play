/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef PRESENTATIONTIMELINEMODEL_H
#define PRESENTATIONTIMELINEMODEL_H

#include <QAbstractListModel>
#include <QMetaObject>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

class QTimer;
class SlidesModel;

// The whole presentation as a multi-layer timeline: one lane per layer, the master layers
// first, then the layers of each slide in slide order. A lane holds one segment per slide
// showing the layer (its owner and the slides it is kept visible in), each with the
// layer's visibility over that slide's intro and, in the last slide, its outro
// (see LayersModel::timelineViewOfLayer). Read-only; rebuilt while active.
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

public Q_SLOTS:
    // Coalesces bursts of changes into one rebuild.
    void scheduleRebuild();

Q_SIGNALS:
    void activeChanged();
    void slidesChanged();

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

    SlidesModel *m_slides;
    QTimer *m_rebuildTimer;
    bool m_active = false;
    QVector<Lane> m_lanes;
    QVariantList m_slideInfo;
    int m_masterLaneCount = 0;
    QList<QMetaObject::Connection> m_slideConnections;
};

#endif // PRESENTATIONTIMELINEMODEL_H
