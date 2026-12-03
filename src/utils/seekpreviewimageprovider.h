/*
 * SPDX-FileCopyrightText: 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <QQuickAsyncImageProvider>

/// Seek preview pictures for QML (see SeekPreview), registered as "seekpreview":
///
///     image://seekpreview/<width>/<seconds>/<file, percent-encoded>
///
/// for example "image://seekpreview/320/62.5/" + encodeURIComponent(file). An empty file, a file
/// that is not a video and a request a newer one took the place of give an error (no picture).
class SeekPreviewImageProvider : public QQuickAsyncImageProvider {
public:
    QQuickImageResponse *requestImageResponse(const QString &id, const QSize &requestedSize) override;
};
