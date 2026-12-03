/*
 * SPDX-FileCopyrightText: 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <QByteArray>
#include <QHash>
#include <QList>
#include <QObject>
#include <QString>

#include <mutex>
#include <optional>

class QProcess;
class QThread;
class QTimer;

/// Small pictures of a media file at a time, for the seek previews shown when hovering over a
/// timeline: the progress bar of the master UI (SeekPreviewImageProvider) and the timelines of the
/// movie view (GET /movie_preview/thumbnail).
///
/// Each picture is one ffmpeg run (ffmpeg next to C-Play.exe, otherwise on the PATH) that seeks to
/// the keyframe at or before the time and decodes only that frame, scaled down and written as a
/// JPEG. It never touches the master's player and runs below the master's priority, so it is safe
/// during a show. Only master UIs ask for pictures; the nodes never do.
///
/// Only the newest request matters while hovering: one ffmpeg runs at a time and one request waits
/// for it; a newer request replaces the waiting one, which is answered with an empty picture.
/// Pictures are kept in a small cache, so moving back and forth over the timeline is instant.
///
/// Threading: request(), cached() and frameBlocking() may be called from any thread. The ffmpeg
/// processes live on the service's own worker thread; frameReady is emitted from there (or from
/// the requesting thread for cached pictures and requests that cannot be served).
class SeekPreview : public QObject {
    Q_OBJECT

public:
    struct Request {
        QString file;
        double seconds = 0;
        /// Width of the picture in pixels; the height follows the aspect ratio of the file.
        int width = 320;
    };

    /// The service, created on first use (needs the QCoreApplication).
    static SeekPreview *instance();

    /// Identifies a request: the cache key and the key of frameReady.
    static QString key(const Request &request);
    /// The request with its values in range (width, time rounded to milliseconds, absolute path).
    static Request normalized(Request request);

    /// The JPEG of \p key when it is cached, otherwise empty.
    QByteArray cached(const QString &key) const;

    /// Asks for a picture; frameReady(key(request), jpeg) follows, with an empty JPEG when there is
    /// no picture (not a video file, no ffmpeg, or a newer request took its place).
    /// Connect to frameReady before calling it.
    void request(const Request &request);

    /// Waits for the picture of \p request, for threads without an event loop (the HTTP server).
    /// Empty when there is none or it took longer than \p timeoutMs.
    QByteArray frameBlocking(const Request &request, int timeoutMs);

Q_SIGNALS:
    void frameReady(const QString &key, const QByteArray &jpeg);

private:
    SeekPreview();

    struct Job {
        Request request;
        QString key;
    };

    void schedule();
    void start(const Job &job);
    void finish(const QByteArray &jpeg, bool failed);
    void shutdown();
    void storeInCache(const QString &key, const QByteArray &jpeg);
    bool fileRefused(const QString &file) const;

    QThread *m_thread = nullptr;

    // Worker thread only.
    QProcess *m_process = nullptr;
    QTimer *m_timeout = nullptr;
    std::optional<Job> m_running;

    mutable std::mutex m_mutex; // guards everything below
    std::optional<Job> m_waiting;
    QString m_runningKey;
    QHash<QString, QByteArray> m_cache;
    QList<QString> m_cacheOrder; // oldest first
    qsizetype m_cacheBytes = 0;
    QHash<QString, int> m_failures; // consecutive failures per file
    bool m_ffmpegMissing = false;
    bool m_shutdown = false;
};
