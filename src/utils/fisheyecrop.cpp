/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "fisheyecrop.h"

#include <QCoreApplication>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>

#include <algorithm>
#include <cmath>

namespace FisheyeCropUtils {

QJsonObject toJson(const BaseLayer::FisheyeCrop &c) {
    // Rounded so the float values save as typed (0.141, not 0.14100000262260437).
    const auto v = [](float f) { return std::round(double(f) * 1e7) / 1e7; };
    QJsonObject orientation;
    orientation.insert(QStringLiteral("yaw"), v(c.orientation.x));
    orientation.insert(QStringLiteral("pitch"), v(c.orientation.y));
    orientation.insert(QStringLiteral("roll"), v(c.orientation.z));
    QJsonObject crop;
    crop.insert(QStringLiteral("left"), v(c.crop.x));
    crop.insert(QStringLiteral("right"), v(c.crop.y));
    crop.insert(QStringLiteral("bottom"), v(c.crop.z));
    crop.insert(QStringLiteral("top"), v(c.crop.w));
    QJsonObject o;
    o.insert(QStringLiteral("enabled"), c.enabled);
    o.insert(QStringLiteral("fov"), v(c.fov));
    o.insert(QStringLiteral("orientation"), orientation);
    o.insert(QStringLiteral("crop"), crop);
    return o;
}

BaseLayer::FisheyeCrop fromJson(const QJsonObject &o) {
    BaseLayer::FisheyeCrop c;
    c.enabled = o.value(QStringLiteral("enabled")).toBool(true);
    c.fov = static_cast<float>(o.value(QStringLiteral("fov")).toDouble(180.0));
    const QJsonObject r = o.value(QStringLiteral("orientation")).toObject();
    c.orientation = glm::vec3(static_cast<float>(r.value(QStringLiteral("yaw")).toDouble()),
                              static_cast<float>(r.value(QStringLiteral("pitch")).toDouble()),
                              static_cast<float>(r.value(QStringLiteral("roll")).toDouble()));
    const QJsonObject k = o.value(QStringLiteral("crop")).toObject();
    c.crop = glm::vec4(static_cast<float>(k.value(QStringLiteral("left")).toDouble()),
                       static_cast<float>(k.value(QStringLiteral("right")).toDouble()),
                       static_cast<float>(k.value(QStringLiteral("bottom")).toDouble()),
                       static_cast<float>(k.value(QStringLiteral("top")).toDouble()));
    return c;
}

QVariantMap toMap(const BaseLayer::FisheyeCrop &c) {
    return {
        { QStringLiteral("enabled"), c.enabled },
        { QStringLiteral("fov"), double(c.fov) },
        { QStringLiteral("yaw"), double(c.orientation.x) },
        { QStringLiteral("pitch"), double(c.orientation.y) },
        { QStringLiteral("roll"), double(c.orientation.z) },
        { QStringLiteral("left"), double(c.crop.x) },
        { QStringLiteral("right"), double(c.crop.y) },
        { QStringLiteral("bottom"), double(c.crop.z) },
        { QStringLiteral("top"), double(c.crop.w) },
    };
}

bool applyMap(const QVariantMap &m, BaseLayer::FisheyeCrop &c) {
    for (auto it = m.cbegin(); it != m.cend(); ++it) {
        const QString &k = it.key();
        const float v = it.value().toFloat();
        if (k == QStringLiteral("enabled")) c.enabled = it.value().toBool();
        else if (k == QStringLiteral("fov")) c.fov = std::clamp(v, 1.f, 360.f);
        else if (k == QStringLiteral("yaw")) c.orientation.x = v;
        else if (k == QStringLiteral("pitch")) c.orientation.y = v;
        else if (k == QStringLiteral("roll")) c.orientation.z = v;
        else if (k == QStringLiteral("left")) c.crop.x = std::clamp(v, 0.f, 1.f);
        else if (k == QStringLiteral("right")) c.crop.y = std::clamp(v, 0.f, 1.f);
        else if (k == QStringLiteral("bottom")) c.crop.z = std::clamp(v, 0.f, 1.f);
        else if (k == QStringLiteral("top")) c.crop.w = std::clamp(v, 0.f, 1.f);
        else if (k != QStringLiteral("name")) return false;
    }
    return true;
}

bool equal(const BaseLayer::FisheyeCrop &a, const BaseLayer::FisheyeCrop &b) {
    return a.enabled == b.enabled && a.fov == b.fov && a.orientation == b.orientation && a.crop == b.crop;
}

bool isSet(const BaseLayer::FisheyeCrop &c) {
    return !equal(c, BaseLayer::FisheyeCrop());
}

QVariantList windowsInSgctConfig(const QString &path) {
    QVariantList result;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return result;
    const auto tr = [](const char *s) { return QCoreApplication::translate("FisheyeCropUtils", s); };
    const QJsonObject root = QJsonDocument::fromJson(f.readAll()).object();
    const QJsonArray nodes = root.value(QStringLiteral("nodes")).toArray();
    for (qsizetype n = 0; n < nodes.size(); ++n) {
        const QJsonObject node = nodes.at(n).toObject();
        const QJsonArray windows = node.value(QStringLiteral("windows")).toArray();
        for (qsizetype w = 0; w < windows.size(); ++w) {
            const QJsonObject window = windows.at(w).toObject();
            const QJsonArray viewports = window.value(QStringLiteral("viewports")).toArray();
            for (qsizetype v = 0; v < viewports.size(); ++v) {
                const QJsonObject p = viewports.at(v).toObject().value(QStringLiteral("projection")).toObject();
                if (p.value(QStringLiteral("type")).toString() != QStringLiteral("FisheyeProjection"))
                    continue;
                const QJsonObject o = p.value(QStringLiteral("orientation")).toObject();
                if (o.contains(QStringLiteral("w")))
                    continue;
                const QJsonObject c = p.value(QStringLiteral("crop")).toObject();
                QString name = window.value(QStringLiteral("name")).toString();
                if (name.isEmpty())
                    name = tr("Window %1").arg(window.contains(QStringLiteral("id")) ? window.value(QStringLiteral("id")).toInt() : int(w));
                if (nodes.size() > 1)
                    name = tr("Node %1: %2").arg(node.value(QStringLiteral("address")).toString(QString::number(n)), name);
                if (viewports.size() > 1)
                    name += tr(", viewport %1").arg(v);
                QVariantMap m;
                m[QStringLiteral("name")] = name;
                m[QStringLiteral("enabled")] = true;
                m[QStringLiteral("fov")] = p.value(QStringLiteral("fov")).toDouble(180.0);
                m[QStringLiteral("yaw")] = o.value(QStringLiteral("yaw")).toDouble(0.0);
                m[QStringLiteral("pitch")] = o.value(QStringLiteral("pitch")).toDouble(0.0);
                m[QStringLiteral("roll")] = o.value(QStringLiteral("roll")).toDouble(0.0);
                m[QStringLiteral("left")] = c.value(QStringLiteral("left")).toDouble(0.0);
                m[QStringLiteral("right")] = c.value(QStringLiteral("right")).toDouble(0.0);
                m[QStringLiteral("bottom")] = c.value(QStringLiteral("bottom")).toDouble(0.0);
                m[QStringLiteral("top")] = c.value(QStringLiteral("top")).toDouble(0.0);
                result.push_back(m);
            }
        }
    }
    return result;
}

} // namespace FisheyeCropUtils
