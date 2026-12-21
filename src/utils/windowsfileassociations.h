/*
 * SPDX-FileCopyrightText: 2026 Erik Sunden <eriksunden85@gmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <QString>

class QSettings;

namespace WindowsFileOpen {

bool supports(const QString &path);
bool setFileAssociations(bool enabled, const QString &playerPath);
void registerFileTypes(QSettings &user, const QSettings &machine, const QString &exe);
void unregisterFileTypes(QSettings &user, const QString &exe);

} // namespace WindowsFileOpen
