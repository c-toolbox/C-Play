/*
 * SPDX-FileCopyrightText: 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "utils/seekpreviewimageprovider.h"

#include "utils/seekpreview.h"

#include <QImage>
#include <QQuickTextureFactory>
#include <QUrl>

namespace {

class SeekPreviewResponse : public QQuickImageResponse {
public:
    explicit SeekPreviewResponse(const SeekPreview::Request &request) {
        SeekPreview *service = SeekPreview::instance();
        const SeekPreview::Request normalized = SeekPreview::normalized(request);
        m_key = SeekPreview::key(normalized);
        // Queued to the thread of this response (the image reader's), which has an event loop; also
        // a cached picture, answered inside request(), so finished() follows requestImageResponse().
        connect(service, &SeekPreview::frameReady, this, [this](const QString &key, const QByteArray &jpeg) {
            if (key != m_key || m_done)
                return;
            done(jpeg);
        }, Qt::QueuedConnection);
        service->request(normalized);
    }

    QQuickTextureFactory *textureFactory() const override {
        return QQuickTextureFactory::textureFactoryForImage(m_image);
    }

    QString errorString() const override {
        return m_image.isNull() ? QStringLiteral("No seek preview") : QString();
    }

    void cancel() override {
        if (m_done)
            return;
        m_done = true;
        disconnect(SeekPreview::instance(), nullptr, this, nullptr);
        Q_EMIT finished();
    }

private:
    void done(const QByteArray &jpeg) {
        m_done = true;
        disconnect(SeekPreview::instance(), nullptr, this, nullptr);
        if (!jpeg.isEmpty())
            m_image.loadFromData(jpeg, "JPG");
        Q_EMIT finished();
    }

    QString m_key;
    QImage m_image;
    bool m_done = false;
};

} // namespace

QQuickImageResponse *SeekPreviewImageProvider::requestImageResponse(const QString &id, const QSize &requestedSize) {
    // <width>/<seconds>/<file>; the file may contain slashes, so it is the rest.
    SeekPreview::Request request;
    const QStringList parts = id.split(QLatin1Char('/'));
    if (parts.size() >= 3) {
        request.width = parts.at(0).toInt();
        request.seconds = parts.at(1).toDouble();
        request.file = QUrl::fromPercentEncoding(parts.mid(2).join(QLatin1Char('/')).toUtf8());
    }
    if (requestedSize.width() > 0)
        request.width = requestedSize.width();
    return new SeekPreviewResponse(request);
}
