// SPDX-License-Identifier: GPL-3.0-or-later

#include "utils/documenttypes.h"
#include "utils/windowsfileassociations.h"
#include "utils/windowsfileopen.h"

#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QMap>
#include <QProcess>
#include <QSettings>
#include <QTemporaryDir>
#include <QTimer>
#include <iostream>
#include <shellapi.h>
#include <stdexcept>

namespace {
using namespace WindowsFileOpen;

void check(bool ok, const char *message) {
    if (!ok)
        throw std::runtime_error(message);
}

void testRegistration() {
    // Both stores are files. No system registry or shell notifications in this test.
    QTemporaryDir dir;
    check(dir.isValid(), "temporary directory failed");
    QSettings test(dir.filePath(QStringLiteral("user.ini")), QSettings::IniFormat);
    QSettings machine(dir.filePath(QStringLiteral("machine.ini")), QSettings::IniFormat);
    const QString exe = QStringLiteral("C:\\Program Files\\C-Play\\C-Play.exe");
    test.setValue(QStringLiteral("Classes/.cplaypres/."), QStringLiteral("OtherApp"));
    machine.setValue(QStringLiteral("Classes/.cplay_list/."), QStringLiteral("SystemApp"));
    registerFileTypes(test, machine, exe, documentSuffixes());
    check(test.value(QStringLiteral("RegisteredApplications/C-Play")).toString()
          == QStringLiteral("Software\\C-Play\\Capabilities"), "Default apps entry missing");
    check(test.value(QStringLiteral("C-Play/Capabilities/FileAssociations/.cplaypres")).toString()
          == QStringLiteral("CPlay.cplaypres"), "presentation missing in Default apps");
    check(test.value(QStringLiteral("Classes/.cplaypres/.")).toString() == QStringLiteral("OtherApp"),
          "existing class overridden");
    check(!test.contains(QStringLiteral("Classes/.cplay_list/.")), "machine class overridden");
    check(test.contains(QStringLiteral("Classes/.cplaypres/OpenWithProgids/CPlay.cplaypres")), "Open with missing");
    check(test.value(QStringLiteral("Classes/.cplaylist/.")).toString() == QStringLiteral("CPlay.cplaylist"),
          "unclaimed extension missing its handler");
    check(test.value(QStringLiteral("Classes/CPlay.cplayfile/shell/open/command/.")).toString()
          == QStringLiteral("\"") + exe + QStringLiteral("\" \"%1\""), "incorrect quoting");
    test.setValue(QStringLiteral("Classes/CPlay.cplaymulti/shell/open/command/."), QStringLiteral("new version"));
    test.setValue(QStringLiteral("Classes/.cplaylist/."), QStringLiteral("NewDefault"));
    unregisterFileTypes(test, exe);
    check(test.value(QStringLiteral("Classes/.cplaylist/.")).toString() == QStringLiteral("NewDefault"),
          "removed another default");
    check(test.contains(QStringLiteral("Classes/CPlay.cplaymulti/shell/open/command/.")), "removed newer version");
    check(!test.contains(QStringLiteral("Classes/.cplayfile/.")) &&
          !test.contains(QStringLiteral("Classes/.cplaypres/OpenWithProgids/CPlay.cplaypres")), "stale associations");
    registerFileTypes(test, machine, exe, documentSuffixes());
    // Re-register from a portable folder, then uninstall the first copy.
    const QString portable = QStringLiteral("D:\\Shows åäö #2\\C-Play.exe");
    registerFileTypes(test, machine, portable, registeredSuffixes(test));
    unregisterFileTypes(test, exe);
    test.beginGroup(QStringLiteral("C-Play/Capabilities/FileAssociations"));
    const QStringList extensions = test.childKeys();
    test.endGroup();
    const QMap<QString, int> iconIds = {
        {QStringLiteral(".cplayfile"), 101}, {QStringLiteral(".cplay_file"), 101},
        {QStringLiteral(".cplaylist"), 102}, {QStringLiteral(".cplay_list"), 102},
        {QStringLiteral(".cplay_playlist"), 102}, {QStringLiteral(".cplaypres"), 103},
        {QStringLiteral(".cplaymulti"), 104}
    };
    check(extensions == iconIds.keys(), "lost file types when switching installations");
    const QString iconPrefix = QStringLiteral("\"") + portable + QStringLiteral("\",");
    check(test.value(QStringLiteral("C-Play/Capabilities/ApplicationIcon")).toString()
          == iconPrefix + QStringLiteral("0"), "application icon changed");
    const auto resources = QCoreApplication::applicationFilePath().toStdWString();
    check(!DocumentTypes::fromSuffix(QStringLiteral("mp4")), "overrode a normal media icon");
    for (const QString &ext : extensions) {
        const QString key = QStringLiteral("Classes/CPlay") + ext;
        check(test.value(key + QStringLiteral("/shell/open/command/.")).toString()
              == QStringLiteral("\"") + portable + QStringLiteral("\" \"%1\""), "wrong portable player");
        const int index = -iconIds.value(ext);
        const auto *type = DocumentTypes::fromSuffix(ext.mid(1).toUpper());
        check(type && type->iconId == -index && QFile::exists(QString::fromLatin1(type->iconPath)),
              "missing or mismatched in-app icon");
        check(test.value(key + QStringLiteral("/DefaultIcon/.")).toString()
              == iconPrefix + QString::number(index), "wrong document icon");
        HICON large = nullptr, small = nullptr;
        const UINT count = ExtractIconExW(resources.c_str(), index, &large, &small, 1);
        check(count && large && small, "Windows cannot extract the registered icon");
        DestroyIcon(large);
        DestroyIcon(small);
    }
    unregisterFileTypes(test, portable);
    check(!test.contains(QStringLiteral("RegisteredApplications/C-Play")), "stale Default apps entry");
}

// Videos are only registered when the user chooses them.
void testVideoSelection() {
    QTemporaryDir dir;
    check(dir.isValid(), "temporary directory failed");
    QSettings test(dir.filePath(QStringLiteral("user.ini")), QSettings::IniFormat);
    QSettings machine(dir.filePath(QStringLiteral("machine.ini")), QSettings::IniFormat);
    const QString exe = QStringLiteral("C:\\C-Play\\C-Play.exe");
    const QString otherOpenWith = QStringLiteral("Classes/.mp4/OpenWithProgids/Other.mp4");
    machine.setValue(QStringLiteral("Classes/.mp4/."), QStringLiteral("Other.mp4"));
    test.setValue(otherOpenWith, QString());
    registerFileTypes(test, machine, exe, documentSuffixes());
    check(registeredSuffixes(test) == documentSuffixes() &&
          !test.contains(QStringLiteral("Classes/.mkv/OpenWithProgids/CPlay.mkv")), "registered a video by default");

    registerFileTypes(test, machine, exe, documentSuffixes() + QStringList{QStringLiteral("mp4"), QStringLiteral("mxf")});
    check(test.value(QStringLiteral("C-Play/Capabilities/FileAssociations/.mp4")).toString()
          == QStringLiteral("CPlay.mp4"), "video missing in Default apps");
    check(test.contains(QStringLiteral("Classes/.mp4/OpenWithProgids/CPlay.mp4")), "video missing in Open with");
    check(!test.contains(QStringLiteral("Classes/.mp4/.")), "overrode the video's app");
    check(test.value(QStringLiteral("Classes/.mxf/.")).toString() == QStringLiteral("CPlay.mxf"),
          "unclaimed video missing its handler");
    check(test.value(QStringLiteral("Classes/CPlay.mp4/DefaultIcon/.")).toString()
          == QStringLiteral("\"") + exe + QStringLiteral("\",0"), "video does not use the application icon");

    // An update to another folder keeps the chosen videos, and clearing one removes only that.
    const QString updated = QStringLiteral("D:\\C-Play\\C-Play.exe");
    registerFileTypes(test, machine, updated, registeredSuffixes(test));
    check(test.value(QStringLiteral("Classes/CPlay.mp4/shell/open/command/.")).toString()
          == QStringLiteral("\"") + updated + QStringLiteral("\" \"%1\""), "video left with the old player");
    registerFileTypes(test, machine, updated, {QStringLiteral("mxf")});
    check(registeredSuffixes(test) == QStringList{QStringLiteral("mxf")}, "wrong types after changing the selection");
    check(test.contains(otherOpenWith) &&
          !test.contains(QStringLiteral("Classes/.mp4/OpenWithProgids/CPlay.mp4")), "wrong apps in Open with");
    registerFileTypes(test, machine, updated, {});
    check(!test.contains(QStringLiteral("RegisteredApplications/C-Play")) && test.contains(otherOpenWith),
          "wrong cleanup after clearing the selection");
}

void testVideoFiles() {
    QTemporaryDir dir;
    check(dir.isValid(), "temporary directory failed");
    const auto isVideo = [&dir](const char *name, const QByteArray &content) {
        const QString path = dir.filePath(QString::fromLatin1(name));
        QFile file(path);
        check(file.open(QIODevice::WriteOnly) && file.write(content) == content.size(), "temporary file failed");
        file.close();
        return DocumentTypes::isVideoFile(QFileInfo(path));
    };
    const QByteArray binary = QByteArray::fromHex("47400010000001b00d00").repeated(100);
    for (const auto &format : DocumentTypes::VideoFormats) {
        const QByteArray name = QByteArray("clip.") + format.suffix;
        check(isVideo(name.constData(), binary) && isVideo(name.toUpper().constData(), binary), name.constData());
        check(supports(QString::fromLatin1(name.toUpper())), "video refused from Explorer");
    }
    check(!isVideo("strings.ts", "<?xml version=\"1.0\"?>\n<!DOCTYPE TS>\n<TS version=\"2.1\"></TS>\n") &&
          !isVideo("script.ts", "export const answer: number = 42;\n") &&
          !isVideo("notes.txt", "text") && !isVideo("sound.wav", "RIFF") && !isVideo("data.bin", binary),
          "other file taken for a video");
}

void sendDocument(QCoreApplication &app, const QString &exe, const wchar_t *name,
                  const QString &path, Receiver *starting = nullptr) {
    QProcess sender;
    QObject::connect(&sender, &QProcess::finished, &app, &QCoreApplication::quit);
    sender.start(exe, {QString::fromWCharArray(name), path});
    check(sender.waitForStarted(), "could not start second process");
    QStringList opened;
    if (starting) {
        check(!sender.waitForFinished(200), "sender did not wait for the starting master");
        check(starting->listen([&](const QString &file) { opened << file; }), "cannot listen");
    }
    QTimer::singleShot(10000, &sender, &QCoreApplication::quit);
    app.exec();
    app.processEvents(); // The receiver dispatches outside WM_COPYDATA.
    check(sender.state() == QProcess::NotRunning && sender.exitCode() == 0, "sender failed");
    if (starting) {
        starting->close();
        check(opened == QStringList{path}, "document did not arrive exactly once");
    }
}

void testForward(QCoreApplication &app, const wchar_t *name) {
    QTemporaryDir dir;
    check(dir.isValid(), "temporary directory failed");
    const QString path = dir.filePath(QStringLiteral("A #100% åäö 漢字.CPlayPres"));
    check(QFile(path).open(QIODevice::WriteOnly), "temporary file failed");
    check(supports(path) && supports(QStringLiteral("old.cplay_playlist")) &&
          !supports(QStringLiteral("other.json")) && !supports(QStringLiteral("web.cplaycue")),
          "file type detection failed");
    const QString exe = dir.filePath(QStringLiteral("Other installation.exe"));
    check(QFile::copy(QCoreApplication::applicationFilePath(), exe), "cannot copy sender");
    Receiver first(name), second(name);
    check(first.forward(path) == Result::Start, "cold launch failed");
    sendDocument(app, exe, name, path, &first);
    const QString video = dir.filePath(QStringLiteral("Vidéo #2.MP4"));
    check(QFile(video).open(QIODevice::WriteOnly), "temporary file failed");
    first.beginMasterStartup();
    sendDocument(app, exe, name, video, &first);
    first.beginMasterStartup(); // Ordinary launch without a document.
    sendDocument(app, exe, name, path, &first);

    QList<int> recipients;
    check(first.listen([&](const QString &) { recipients << 1; }), "first listen failed");
    check(second.listen([&](const QString &) { recipients << 2; }), "second listen failed");
    first.markActive();
    sendDocument(app, exe, name, path);
    second.markActive();
    sendDocument(app, exe, name, path);
    first.markActive();
    sendDocument(app, exe, name, path);
    first.close();
    sendDocument(app, exe, name, path);
    check(recipients == QList<int>{1, 2, 1, 2}, "wrong master received document");
    Receiver invalid(name);
    check(invalid.forward(dir.filePath(QStringLiteral("missing.cplayfile"))) == Result::Failed,
          "accepted missing file");
}
} // namespace

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    if (argc == 3) {
        const auto name = app.arguments()[1].toStdWString();
        return Receiver(name.c_str()).forward(app.arguments()[2]) == Result::Forwarded ? 0 : 1;
    }
    try {
        const auto name = L"org.ctoolbox.cplay.Test-" + std::to_wstring(GetCurrentProcessId());
        testForward(app, name.c_str());
        testRegistration();
        testVideoSelection();
        testVideoFiles();
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
