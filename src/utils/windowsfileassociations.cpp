/*
 * SPDX-FileCopyrightText: 2026 Erik Sunden <eriksunden85@gmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "windowsfileassociations.h"
#include "documenttypes.h"

#include <QDir>
#include <QFileInfo>
#include <QSettings>
#include <qt_windows.h>
#include <shlobj.h>

namespace WindowsFileOpen {
namespace {

const QString Capabilities = QStringLiteral("C-Play/Capabilities");
const QString RegisteredApp = QStringLiteral("RegisteredApplications/C-Play");

QString openCommand(const QString &exe) {
    return QStringLiteral("\"") + exe + QStringLiteral("\" \"%1\"");
}

QString iconLocation(const QString &exe, int resourceId = 0) {
    // A negative index selects the resource by ID regardless of link order.
    return QStringLiteral("\"") + exe + QStringLiteral("\",") + QString::number(-resourceId);
}

} // namespace

bool supports(const QString &path) {
    return DocumentTypes::fromSuffix(QFileInfo(path).suffix()) != nullptr;
}

bool setFileAssociations(bool enabled, const QString &playerPath) {
    const QString exe = QDir::toNativeSeparators(playerPath);
    if (exe.isEmpty() || (enabled && !QFileInfo(exe).isFile()))
        return false;
    QSettings settings(QStringLiteral("HKEY_CURRENT_USER\\Software"), QSettings::NativeFormat);
    if (enabled) {
        const QSettings machine(QStringLiteral("HKEY_LOCAL_MACHINE\\Software"), QSettings::NativeFormat);
        registerFileTypes(settings, machine, exe);
    } else {
        unregisterFileTypes(settings, exe);
    }
    settings.sync();
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
    return settings.status() == QSettings::NoError;
}

void registerFileTypes(QSettings &settings, const QSettings &machine, const QString &exe) {
    settings.setValue(Capabilities + QStringLiteral("/ApplicationName"), QStringLiteral("C-Play"));
    settings.setValue(Capabilities + QStringLiteral("/ApplicationDescription"),
                      QStringLiteral("Open C-Play files, playlists, presentations and multi-video compositions."));
    settings.setValue(Capabilities + QStringLiteral("/ApplicationIcon"), iconLocation(exe));
    for (const auto &entry : DocumentTypes::Extensions) {
        const QString suffix = QString::fromLatin1(entry.suffix);
        const QString extension = QStringLiteral(".") + suffix;
        const QString progId = QStringLiteral("CPlay.") + suffix;
        const QString key = QStringLiteral("Classes/") + progId;
        settings.setValue(key + QStringLiteral("/."), QString::fromLatin1(entry.type.description));
        settings.setValue(key + QStringLiteral("/DefaultIcon/."), iconLocation(exe, entry.type.iconId));
        settings.setValue(key + QStringLiteral("/shell/open/command/."), openCommand(exe));
        settings.setValue(Capabilities + QStringLiteral("/FileAssociations/") + extension, progId);
        const QString extKey = QStringLiteral("Classes/") + extension;
        settings.setValue(extKey + QStringLiteral("/OpenWithProgids/") + progId, QString());
        // Supply a fallback for our own unclaimed formats. Windows keeps the user's
        // chosen default separately and only its Default apps UI can change that.
        const QString defaultKey = extKey + QStringLiteral("/.");
        if (settings.value(defaultKey).toString().isEmpty() && machine.value(defaultKey).toString().isEmpty())
            settings.setValue(defaultKey, progId);
    }
    settings.setValue(RegisteredApp, QDir::toNativeSeparators(QStringLiteral("Software/") + Capabilities));
}

void unregisterFileTypes(QSettings &settings, const QString &exe) {
    for (const auto &entry : DocumentTypes::Extensions) {
        const QString suffix = QString::fromLatin1(entry.suffix);
        const QString progId = QStringLiteral("CPlay.") + suffix;
        const QString key = QStringLiteral("Classes/") + progId;
        // A newer installation or a portable copy may now own the registration.
        if (settings.value(key + QStringLiteral("/shell/open/command/.")).toString() != openCommand(exe))
            continue;
        const QString extKey = QStringLiteral("Classes/.") + suffix;
        if (settings.value(extKey + QStringLiteral("/.")).toString() == progId)
            settings.remove(extKey + QStringLiteral("/."));
        settings.remove(extKey + QStringLiteral("/OpenWithProgids/") + progId);
        settings.remove(key);
        settings.remove(Capabilities + QStringLiteral("/FileAssociations/.") + suffix);
    }
    settings.beginGroup(Capabilities + QStringLiteral("/FileAssociations"));
    const bool empty = settings.childKeys().isEmpty();
    settings.endGroup();
    if (empty) {
        settings.remove(Capabilities);
        settings.remove(RegisteredApp);
    }
}

} // namespace WindowsFileOpen
