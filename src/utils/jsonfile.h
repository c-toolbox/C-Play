// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QDebug>
#include <QJsonDocument>
#include <QSaveFile>

namespace JsonFile {
inline bool writeAndCommit(QSaveFile &file, const QJsonDocument &document) {
    const QByteArray bytes = document.toJson();
    if (file.write(bytes) != bytes.size()) {
        qWarning() << QStringLiteral("Incomplete JSON write") << file.fileName() << file.errorString();
        file.cancelWriting();
        return false;
    }
    if (!file.commit()) {
        qWarning() << QStringLiteral("Failed to commit JSON document") << file.fileName() << file.errorString();
        return false;
    }
    return true;
}

inline bool save(const QString &path, const QJsonDocument &document) {
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        qWarning() << QStringLiteral("Failed to open JSON document for writing") << path << file.errorString();
        return false;
    }
    return writeAndCommit(file, document);
}
}
