// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QObject>
#include <QPointer>
#include <QVariant>
#include <QtQml/qqmlregistration.h>
#include <memory>
#include "utils/layerarrangement.h"

class BaseLayer;
class LayersModel;
class SlidesModel;
Q_MOC_INCLUDE("slidesmodel.h")

// A dialog session. Only apply() writes to layers or the undo stack.
class LayerArranger : public QObject {
    Q_OBJECT
    QML_ELEMENT
public:
    using QObject::QObject;

    Q_INVOKABLE QVariantMap begin(SlidesModel *slides, QList<int> rows);
    Q_INVOKABLE QVariantList preview(const QVariantMap &settings);
    Q_INVOKABLE bool apply();
    Q_INVOKABLE void clear();

private:
    struct Target {
        std::weak_ptr<BaseLayer> owner;
        std::weak_ptr<BaseLayer> layer;
        int row;
        int sub;
    };
    QPointer<SlidesModel> m_slides;
    QPointer<LayersModel> m_slide;
    std::vector<Target> m_targets;
    std::vector<double> m_aspects;
    std::vector<cplay::arrangement::Plane> m_planes;
    double m_distance = 0;
};
