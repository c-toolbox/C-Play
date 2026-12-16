/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef FISHEYECROP_H
#define FISHEYECROP_H

#include <layers/baselayer.h>

#include <QJsonObject>
#include <QString>
#include <QVariantList>
#include <QVariantMap>

// Conversions of BaseLayer::FisheyeCrop shared by presentation layers, C-Play files, the main
// video and the grid parameters UI.
namespace FisheyeCropUtils {

// The JSON shape of a composition entry's "fisheyeCrop":
// { "enabled", "fov", "orientation": { "yaw", "pitch", "roll" }, "crop": { "left", "right", "bottom", "top" } }
QJsonObject toJson(const BaseLayer::FisheyeCrop &c);
// "enabled" defaults to true: a block without it was written to be used.
BaseLayer::FisheyeCrop fromJson(const QJsonObject &o);

// A flat map with the keys enabled, fov, yaw, pitch, roll, left, right, bottom and top.
QVariantMap toMap(const BaseLayer::FisheyeCrop &c);
// Sets the keys present in m (other keys than these and "name" make it return false).
bool applyMap(const QVariantMap &m, BaseLayer::FisheyeCrop &c);

// Differs from the default, so files without a crop stay unchanged when saved.
bool isSet(const BaseLayer::FisheyeCrop &c);
bool equal(const BaseLayer::FisheyeCrop &a, const BaseLayer::FisheyeCrop &b);

// The FisheyeProjection windows of an SGCT config file, each as a toMap() map plus "name"
// (node, window and viewport). Orientations given as a quaternion are skipped.
QVariantList windowsInSgctConfig(const QString &path);

} // namespace FisheyeCropUtils

#endif // FISHEYECROP_H
