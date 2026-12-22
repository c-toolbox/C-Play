/*
 * SPDX-FileCopyrightText: 2026 Erik Sunden <eriksunden85@gmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <QString>
#include <QStringList>

class QSettings;

namespace WindowsFileOpen {

// Whether C-Play opens this file when Explorer passes it: a C-Play document or a video.
bool supports(const QString &path);

// The suffixes of C-Play's own documents, and those registered now by any copy of C-Play.
QStringList documentSuffixes();
QStringList registeredSuffixes(const QSettings &user);
QStringList registeredSuffixes();

// Registers the documents, the given video formats and those chosen earlier, or removes
// everything registered for this player.
bool setFileAssociations(bool enabled, const QString &playerPath, const QStringList &videoSuffixes = {});
// Registers exactly these suffixes for this player and removes the others.
bool selectFileAssociations(const QString &playerPath, const QStringList &suffixes);

void registerFileTypes(QSettings &user, const QSettings &machine, const QString &exe, const QStringList &suffixes);
void unregisterFileTypes(QSettings &user, const QString &exe);

} // namespace WindowsFileOpen
