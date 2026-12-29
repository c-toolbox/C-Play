/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "nodemediafolder.h"
#include "pathutils.h"

#include <QFileInfo>
#include <QSet>
#include <QDir>

/*static*/ const QString NodeMediaFolder::kFolderSuffix = QStringLiteral("_NODES");

/*static*/
bool NodeMediaFolder::isAudioFile(const QString& filePath) {
    static const QSet<QString> audioExtensions = {
        QStringLiteral("wav"), QStringLiteral("w64"), QStringLiteral("mp3"), QStringLiteral("flac"),
        QStringLiteral("aac"), QStringLiteral("ac3"), QStringLiteral("eac3"), QStringLiteral("dts"),
        QStringLiteral("thd"), QStringLiteral("ogg"), QStringLiteral("oga"), QStringLiteral("opus"),
        QStringLiteral("m4a"), QStringLiteral("wma"), QStringLiteral("aif"), QStringLiteral("aiff"),
        QStringLiteral("caf"), QStringLiteral("mka"), QStringLiteral("mp2"), QStringLiteral("ape"),
        QStringLiteral("wv")
    };
    return audioExtensions.contains(QFileInfo(filePath).suffix().toLower());
}

/*static*/
QString NodeMediaFolder::folderFor(const QString& mediaFile) {
    const QString path = PathUtils::toLocalPath(mediaFile);
    if (path.isEmpty() || path.contains(QStringLiteral("://")))
        return {};

    const QFileInfo info(path);
    const QString folder = info.absoluteDir().filePath(info.completeBaseName() + kFolderSuffix);
    if (!QFileInfo(folder).isDir())
        return {};
    return QDir::cleanPath(folder);
}

QString NodeMediaFolder::replacementFor(const QString &mediaFile) {
    const QFileInfo file(mediaFile);
    return file.dir().filePath(file.baseName() + QStringLiteral("_NODE.") + file.completeSuffix());
}
