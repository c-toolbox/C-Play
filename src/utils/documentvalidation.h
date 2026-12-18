// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

namespace DocumentValidation {
inline bool validSlide(const QJsonValue &slide) {
    if (!slide.isObject())
        return false;
    const auto layers = slide.toObject().value(QStringLiteral("layers"));
    if (layers.isUndefined())
        return true;
    if (!layers.isArray())
        return false;
    for (const auto &layer : layers.toArray()) {
        const auto object = layer.toObject();
        if (!object.value(QStringLiteral("type")).isString()
            || !object.value(QStringLiteral("title")).isString()
            || !object.value(QStringLiteral("path")).isString()
            || !object.value(QStringLiteral("grid")).isString()
            || !object.value(QStringLiteral("stereoscopic")).isString())
            return false;
    }
    return true;
}

inline bool validPresentation(const QJsonDocument &document) {
    const auto root = document.object();
    const auto master = root.value(QStringLiteral("master"));
    const auto slides = root.value(QStringLiteral("slides"));
    if ((!master.isUndefined() && !validSlide(master)) || !slides.isArray())
        return false;
    for (const auto &slide : slides.toArray()) {
        if (!validSlide(slide))
            return false;
    }
    return true;
}

inline bool validPlaylistEntry(const QJsonValue &entry) {
    const auto row = entry.toObject();
    const auto path = row.value(QStringLiteral("file")).toString();
    const auto mode = row.value(QStringLiteral("on_file_end"));
    if (path.trimmed().isEmpty() || (!mode.isUndefined() && mode != QStringLiteral("pause")
        && mode != QStringLiteral("continue") && mode != QStringLiteral("loop")))
        return false;
    for (const auto &key : {QStringLiteral("list_title"), QStringLiteral("list_audio_file")}) {
        if (row.contains(key) && !row.value(key).isString())
            return false;
    }
    for (const auto &key : {QStringLiteral("list_file_start"), QStringLiteral("list_file_end")}) {
        if (row.contains(key) && row.value(key).toDouble(-1) < 0)
            return false;
    }
    const auto stereo = row.value(QStringLiteral("list_stereo_mode"));
    const auto grid = row.value(QStringLiteral("list_grid_mode"));
    if ((!stereo.isUndefined() && (stereo.toInt(-1) < 0 || stereo.toInt() > 3))
        || (!grid.isUndefined() && (grid.toInt(-1) < 0 || grid.toInt() > 4)))
        return false;
    return true;
}
}
