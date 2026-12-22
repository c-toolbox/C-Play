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

struct FileType {
    QString suffix;
    QString description;
    int iconId; // 0 is the application icon.
};

QList<FileType> fileTypes() {
    QList<FileType> types;
    for (const auto &entry : DocumentTypes::Extensions)
        types.append({QString::fromLatin1(entry.suffix), QString::fromLatin1(entry.type.description), entry.type.iconId});
    for (const auto &format : DocumentTypes::VideoFormats)
        types.append({QString::fromLatin1(format.suffix), QString::fromLatin1(format.description), 0});
    return types;
}

QString classKey(const QString &suffix) {
    return QStringLiteral("Classes/CPlay.") + suffix;
}

void removeFileType(QSettings &settings, const QString &suffix) {
    const QString progId = QStringLiteral("CPlay.") + suffix;
    const QString extKey = QStringLiteral("Classes/.") + suffix;
    if (settings.value(extKey + QStringLiteral("/.")).toString() == progId)
        settings.remove(extKey + QStringLiteral("/."));
    settings.remove(extKey + QStringLiteral("/OpenWithProgids/") + progId);
    settings.remove(classKey(suffix));
    settings.remove(Capabilities + QStringLiteral("/FileAssociations/.") + suffix);
}

void removeAppIfUnused(QSettings &settings) {
    settings.beginGroup(Capabilities + QStringLiteral("/FileAssociations"));
    const bool empty = settings.childKeys().isEmpty();
    settings.endGroup();
    if (empty) {
        settings.remove(Capabilities);
        settings.remove(RegisteredApp);
    }
}

// Writes the change to this user's registry and tells Explorer about it.
template <typename Change>
bool changeRegistry(Change change) {
    QSettings settings(QStringLiteral("HKEY_CURRENT_USER\\Software"), QSettings::NativeFormat);
    const QSettings machine(QStringLiteral("HKEY_LOCAL_MACHINE\\Software"), QSettings::NativeFormat);
    change(settings, machine);
    settings.sync();
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
    return settings.status() == QSettings::NoError;
}

} // namespace

bool supports(const QString &path) {
    const QString suffix = QFileInfo(path).suffix();
    return DocumentTypes::fromSuffix(suffix) || DocumentTypes::isVideoSuffix(suffix);
}

QStringList documentSuffixes() {
    QStringList suffixes;
    for (const auto &entry : DocumentTypes::Extensions)
        suffixes.append(QString::fromLatin1(entry.suffix));
    return suffixes;
}

QStringList registeredSuffixes(const QSettings &settings) {
    QStringList suffixes;
    for (const auto &type : fileTypes()) {
        if (settings.contains(classKey(type.suffix) + QStringLiteral("/shell/open/command/.")))
            suffixes.append(type.suffix);
    }
    return suffixes;
}

QStringList registeredSuffixes() {
    return registeredSuffixes(QSettings(QStringLiteral("HKEY_CURRENT_USER\\Software"), QSettings::NativeFormat));
}

bool setFileAssociations(bool enabled, const QString &playerPath, const QStringList &videoSuffixes) {
    const QString exe = QDir::toNativeSeparators(playerPath);
    if (exe.isEmpty() || (enabled && !QFileInfo(exe).isFile()))
        return false;
    return changeRegistry([&](QSettings &settings, const QSettings &machine) {
        // Videos chosen for another copy follow along, or they would stop opening with it.
        if (enabled)
            registerFileTypes(settings, machine, exe, documentSuffixes() + registeredSuffixes(settings) + videoSuffixes);
        else
            unregisterFileTypes(settings, exe);
    });
}

bool selectFileAssociations(const QString &playerPath, const QStringList &suffixes) {
    const QString exe = QDir::toNativeSeparators(playerPath);
    if (!QFileInfo(exe).isFile())
        return false;
    return changeRegistry([&](QSettings &settings, const QSettings &machine) {
        registerFileTypes(settings, machine, exe, suffixes);
    });
}

void registerFileTypes(QSettings &settings, const QSettings &machine, const QString &exe, const QStringList &suffixes) {
    settings.setValue(Capabilities + QStringLiteral("/ApplicationName"), QStringLiteral("C-Play"));
    settings.setValue(Capabilities + QStringLiteral("/ApplicationDescription"),
                      QStringLiteral("Open C-Play files, playlists, presentations, multi-video compositions and videos."));
    settings.setValue(Capabilities + QStringLiteral("/ApplicationIcon"), iconLocation(exe));
    settings.setValue(RegisteredApp, QDir::toNativeSeparators(QStringLiteral("Software/") + Capabilities));
    for (const auto &type : fileTypes()) {
        if (!suffixes.contains(type.suffix, Qt::CaseInsensitive)) {
            removeFileType(settings, type.suffix);
            continue;
        }
        const QString extension = QStringLiteral(".") + type.suffix;
        const QString progId = QStringLiteral("CPlay.") + type.suffix;
        const QString key = classKey(type.suffix);
        settings.setValue(key + QStringLiteral("/."), type.description);
        settings.setValue(key + QStringLiteral("/DefaultIcon/."), iconLocation(exe, type.iconId));
        // The name in Open with. Without it Windows shows the name of the exe file.
        settings.setValue(key + QStringLiteral("/shell/open/FriendlyAppName"), QStringLiteral("C-Play"));
        settings.setValue(key + QStringLiteral("/shell/open/command/."), openCommand(exe));
        settings.setValue(Capabilities + QStringLiteral("/FileAssociations/") + extension, progId);
        const QString extKey = QStringLiteral("Classes/") + extension;
        settings.setValue(extKey + QStringLiteral("/OpenWithProgids/") + progId, QString());
        // Supply a fallback for formats no other app has claimed. Windows keeps the user's
        // chosen default separately and only its Default apps UI can change that.
        const QString defaultKey = extKey + QStringLiteral("/.");
        if (settings.value(defaultKey).toString().isEmpty() && machine.value(defaultKey).toString().isEmpty())
            settings.setValue(defaultKey, progId);
    }
    removeAppIfUnused(settings);
}

void unregisterFileTypes(QSettings &settings, const QString &exe) {
    for (const auto &type : fileTypes()) {
        // A newer installation or a portable copy may now own the registration.
        if (settings.value(classKey(type.suffix) + QStringLiteral("/shell/open/command/.")).toString() == openCommand(exe))
            removeFileType(settings, type.suffix);
    }
    removeAppIfUnused(settings);
}

} // namespace WindowsFileOpen
