/*
 * SPDX-FileCopyrightText: 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "utils/seekpreview.h"

#include <sgct/log.h>

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QProcess>
#include <QThread>
#include <QTimer>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <memory>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace {

constexpr int kMinWidth = 32;
constexpr int kMaxWidth = 1280;
// A picture that takes longer than this is given up on (a very heavy file or a stuck ffmpeg).
constexpr int kTimeoutMs = 8000;
// The cache holds at most this many pictures and bytes, the least recently used go first.
constexpr int kCacheMaxPictures = 600;
constexpr qsizetype kCacheMaxBytes = 32 * 1024 * 1024;
// After this many failures in a row a file gets no more pictures (not a video ffmpeg can read).
constexpr int kMaxFailuresPerFile = 3;

QString ffmpegProgram() {
    const QString bundled = QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("ffmpeg.exe"));
    return QFileInfo::exists(bundled) ? bundled : QStringLiteral("ffmpeg");
}

bool isUrl(const QString &file) {
    return file.contains(QStringLiteral("://"));
}

} // namespace

SeekPreview *SeekPreview::instance() {
    static std::once_flag once;
    static SeekPreview *service = nullptr;
    std::call_once(once, []() {
        service = new SeekPreview(); // lives until the process exits, see shutdown()
    });
    return service;
}

SeekPreview::SeekPreview() {
    m_thread = new QThread();
    m_thread->setObjectName(QStringLiteral("SeekPreview"));
    moveToThread(m_thread);
    m_thread->start(QThread::LowPriority);

    if (QCoreApplication *app = QCoreApplication::instance()) {
        connect(app, &QCoreApplication::aboutToQuit, app, [this]() { shutdown(); });
    }
}

QString SeekPreview::key(const Request &request) {
    return QStringLiteral("%1|%2|%3")
        .arg(qint64(std::llround(request.seconds * 1000.0)))
        .arg(request.width)
        .arg(request.file);
}

SeekPreview::Request SeekPreview::normalized(Request request) {
    request.width = std::clamp(request.width, kMinWidth, kMaxWidth) & ~1;
    request.seconds = std::isfinite(request.seconds) ? std::max(0.0, std::round(request.seconds * 1000.0) / 1000.0) : 0.0;
    if (!request.file.isEmpty() && !isUrl(request.file))
        request.file = QFileInfo(request.file).absoluteFilePath();
    return request;
}

QByteArray SeekPreview::cached(const QString &key) const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_cache.value(key);
}

bool SeekPreview::fileRefused(const QString &file) const {
    // Only local files: streams and URLs would make ffmpeg connect somewhere for every picture.
    if (file.isEmpty() || isUrl(file))
        return true;
    const QFileInfo info(file);
    if (!info.isFile())
        return true;
    // Files C-Play loads that are not media (multi video, playlists, presentations).
    const QString suffix = info.suffix().toLower();
    return suffix == QStringLiteral("json") || suffix.startsWith(QStringLiteral("cplay"));
}

void SeekPreview::request(const Request &original) {
    const Request request = normalized(original);
    const QString requestKey = key(request);
    const bool refused = fileRefused(request.file);

    QByteArray answer;
    bool answerNow = false;
    QString superseded;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_shutdown || m_ffmpegMissing || refused || m_failures.value(request.file) >= kMaxFailuresPerFile) {
            answerNow = true;
        } else if (const auto it = m_cache.constFind(requestKey); it != m_cache.constEnd()) {
            answer = *it;
            answerNow = true;
            m_cacheOrder.removeOne(requestKey);
            m_cacheOrder.append(requestKey);
        } else if (requestKey == m_runningKey || (m_waiting && m_waiting->key == requestKey)) {
            return; // answered when that one is done
        } else {
            if (m_waiting)
                superseded = m_waiting->key;
            m_waiting = Job{request, requestKey};
        }
    }

    if (answerNow) {
        Q_EMIT frameReady(requestKey, answer);
        return;
    }
    if (!superseded.isEmpty())
        Q_EMIT frameReady(superseded, {});
    QMetaObject::invokeMethod(this, &SeekPreview::schedule, Qt::QueuedConnection);
}

QByteArray SeekPreview::frameBlocking(const Request &original, int timeoutMs) {
    const Request request = normalized(original);
    const QString requestKey = key(request);
    if (QByteArray jpeg = cached(requestKey); !jpeg.isEmpty())
        return jpeg;

    struct State {
        std::mutex mutex;
        std::condition_variable answered;
        bool done = false;
        QByteArray jpeg;
    };
    auto state = std::make_shared<State>();
    // No context object: called right where frameReady is emitted, on any thread.
    const QMetaObject::Connection connection = connect(this, &SeekPreview::frameReady,
        [state, requestKey](const QString &readyKey, const QByteArray &jpeg) {
            if (readyKey != requestKey)
                return;
            {
                std::lock_guard<std::mutex> lock(state->mutex);
                if (state->done)
                    return;
                state->done = true;
                state->jpeg = jpeg;
            }
            state->answered.notify_all();
        });
    this->request(request);

    QByteArray jpeg;
    {
        std::unique_lock<std::mutex> lock(state->mutex);
        state->answered.wait_for(lock, std::chrono::milliseconds(timeoutMs), [&state]() { return state->done; });
        jpeg = state->jpeg;
    }
    disconnect(connection);
    return jpeg;
}

void SeekPreview::schedule() {
    if (m_running)
        return; // the next one starts when this one is done
    Job job;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_shutdown || !m_waiting)
            return;
        job = *m_waiting;
        m_waiting.reset();
        m_runningKey = job.key;
    }
    start(job);
}

void SeekPreview::start(const Job &job) {
    m_running = job;
    const Request &request = job.request;

    // The whole frame as it is, also for 3D files (C-Play may not show them as 3D).
    const QString filter = QStringLiteral("scale=w=%1:h=-2:flags=area").arg(request.width);

    // Decodes only keyframes and does not decode on to the exact time: the picture is the
    // keyframe at or before the time (every frame in intra-only files such as APV or ProRes).
    // -copyts keeps that keyframe's own timestamp: shifted by -ss it would be before zero, and
    // ffmpeg would drop it (no picture between the last keyframe and the end of the file).
    const QStringList arguments{QStringLiteral("-hide_banner"), QStringLiteral("-loglevel"), QStringLiteral("error"),
        QStringLiteral("-nostdin"), QStringLiteral("-skip_frame"), QStringLiteral("nokey"), QStringLiteral("-noaccurate_seek"),
        QStringLiteral("-copyts"), QStringLiteral("-ss"), QString::number(request.seconds, 'f', 3), QStringLiteral("-i"), request.file,
        QStringLiteral("-map"), QStringLiteral("0:v:0"), QStringLiteral("-an"), QStringLiteral("-sn"), QStringLiteral("-dn"),
        QStringLiteral("-frames:v"), QStringLiteral("1"), QStringLiteral("-vf"), filter, QStringLiteral("-q:v"), QStringLiteral("5"),
        QStringLiteral("-f"), QStringLiteral("image2pipe"), QStringLiteral("-c:v"), QStringLiteral("mjpeg"), QStringLiteral("pipe:1")};

    auto *process = new QProcess(this);
#ifdef Q_OS_WIN
    // Below the master's own priority, and without a console window.
    process->setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments *args) {
        args->flags |= BELOW_NORMAL_PRIORITY_CLASS | CREATE_NO_WINDOW;
    });
#endif
    process->setProgram(ffmpegProgram());
    process->setArguments(arguments);
    m_process = process;

    connect(process, &QProcess::finished, this, [this, process](int exitCode, QProcess::ExitStatus status) {
        if (process != m_process)
            return;
        const QByteArray jpeg = process->readAllStandardOutput();
        const bool failed = status != QProcess::NormalExit || exitCode != 0;
        if (failed) {
            const QByteArray errors = process->readAllStandardError().trimmed();
            sgct::Log::Warning("SeekPreview: no picture of " + m_running->request.file.toStdString() + " at "
                + std::to_string(m_running->request.seconds) + " s" + (errors.isEmpty() ? std::string() : ": " + errors.toStdString()) + "\n");
        }
        finish(jpeg, failed);
    });
    connect(process, &QProcess::errorOccurred, this, [this, process](QProcess::ProcessError error) {
        if (process != m_process || error != QProcess::FailedToStart)
            return; // the other errors end in finished()
        sgct::Log::Warning("SeekPreview: could not start ffmpeg (" + process->program().toStdString()
            + "), there will be no seek previews\n");
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_ffmpegMissing = true;
        }
        finish({}, true);
    });

    if (!m_timeout) {
        m_timeout = new QTimer(this);
        m_timeout->setSingleShot(true);
        m_timeout->setInterval(kTimeoutMs);
        connect(m_timeout, &QTimer::timeout, this, [this]() {
            if (m_process)
                m_process->kill(); // ends in finished() as a failure
        });
    }
    m_timeout->start();
    process->start(QIODevice::ReadOnly);
}

void SeekPreview::finish(const QByteArray &jpeg, bool failed) {
    if (!m_running)
        return;
    const Job job = *m_running;
    m_running.reset();
    if (m_timeout)
        m_timeout->stop();
    if (m_process) {
        m_process->disconnect(this);
        m_process->deleteLater();
        m_process = nullptr;
    }

    // A JPEG starts with the SOI marker.
    const bool valid = !failed && jpeg.size() > 2 && uchar(jpeg[0]) == 0xFF && uchar(jpeg[1]) == 0xD8;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_runningKey.clear();
        if (valid) {
            storeInCache(job.key, jpeg);
            m_failures.remove(job.request.file);
        } else {
            ++m_failures[job.request.file];
        }
    }
    Q_EMIT frameReady(job.key, valid ? jpeg : QByteArray());
    schedule();
}

void SeekPreview::storeInCache(const QString &key, const QByteArray &jpeg) {
    if (const auto it = m_cache.constFind(key); it != m_cache.constEnd()) {
        m_cacheBytes -= it->size();
        m_cacheOrder.removeOne(key);
    }
    m_cache.insert(key, jpeg);
    m_cacheOrder.append(key);
    m_cacheBytes += jpeg.size();
    while (!m_cacheOrder.isEmpty() && (m_cacheOrder.size() > kCacheMaxPictures || m_cacheBytes > kCacheMaxBytes)) {
        const QString oldest = m_cacheOrder.takeFirst();
        m_cacheBytes -= m_cache.value(oldest).size();
        m_cache.remove(oldest);
    }
}

void SeekPreview::shutdown() {
    QString waiting;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_shutdown)
            return;
        m_shutdown = true;
        if (m_waiting)
            waiting = m_waiting->key;
        m_waiting.reset();
    }
    if (!waiting.isEmpty())
        Q_EMIT frameReady(waiting, {});
    // Stops a running ffmpeg on the worker thread, then the thread.
    if (QThread::currentThread() != m_thread) {
        QMetaObject::invokeMethod(this, [this]() {
            if (m_process) {
                m_process->disconnect(this);
                m_process->kill();
                m_process->waitForFinished(1000);
            }
        }, Qt::BlockingQueuedConnection);
        m_thread->quit();
        m_thread->wait(2000);
    }
}
