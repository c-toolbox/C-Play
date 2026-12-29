// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QStringList>
#include <functional>

namespace ShowPackage {
struct Request {
    QStringList documents;
    QString destination; // new directory, never overwritten
    QString mediaLocation, fileLocation, univiewLocation;
    QStringList nodeIds;
};
struct Result {
    QString error;
    QStringList warnings;
    int fileCount = 0;
    bool cancelled = false;
};

// Called on the copying thread. Return false to cancel the export.
using Progress = std::function<bool(const QString &name, qint64 done, qint64 total)>;
Result collect(const Request &request, const Progress &progress = {});

// The nodes receive JSON without a composition filename. Resolve the packaged
// relative media paths on the master after moving the show.
QByteArray compositionForPlayback(const QByteArray &json, const QString &path);
} // namespace ShowPackage
