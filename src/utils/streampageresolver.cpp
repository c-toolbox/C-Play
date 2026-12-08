/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "streampageresolver.h"
#include "ytdlpresolver.h"
#include <sgct/log.h>
#include <format>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QSet>
#include <QTimer>
#include <QUrl>

namespace {

constexpr int kPageTimeoutMs = 8000;
constexpr int kCandidateTimeoutMs = 5000;
constexpr qint64 kMaxPageBytes = 2 * 1024 * 1024;
constexpr qint64 kMaxManifestBytes = 256 * 1024;
constexpr int kMaxScripts = 5;
constexpr int kMaxCandidates = 10;
// Whole resolution, so a dead server cannot hold the load (and mpv's thread) for long.
constexpr qint64 kTotalBudgetMs = 20000;

struct FetchResult {
    QByteArray body;
    QUrl finalUrl;
    QString error;
    QString contentType; // lower case, without parameters
    int httpStatus = 0;
    qint64 contentLength = -1; // -1: not announced
    bool notHtml = false; // htmlOnly fetch of something else (stopped after the headers)
};

// Blocking GET on the calling thread, in a local event loop. Stops after maxBytes (the
// part read so far is kept) and, with htmlOnly, as soon as the headers name a content
// type other than HTML - so an endless HTTP video stream is not downloaded.
FetchResult fetch(const QUrl& url, qint64 maxBytes, bool htmlOnly, int timeoutMs, const std::atomic_bool* cancel) {
    FetchResult result;
    QNetworkAccessManager nam;
    QNetworkRequest request(url);
    request.setHeader(QNetworkRequest::UserAgentHeader,
        QStringLiteral("Mozilla/5.0 (Windows NT 10.0; Win64; x64) C-Play"));
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setTransferTimeout(timeoutMs);

    QNetworkReply* reply = nam.get(request);
    QEventLoop loop;
    bool truncated = false;
    QObject::connect(reply, &QNetworkReply::metaDataChanged, &loop, [&]() {
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (status >= 300 && status < 400)
            return; // a redirect being followed: judge the final response
        const QString type = reply->header(QNetworkRequest::ContentTypeHeader).toString().toLower();
        result.contentType = type.section(QLatin1Char(';'), 0, 0).trimmed();
        result.httpStatus = status;
        const QVariant length = reply->header(QNetworkRequest::ContentLengthHeader);
        result.contentLength = length.isValid() ? length.toLongLong() : -1;
        // An error answer is judged by its status, not by what its body is.
        if (htmlOnly && status < 400 && !type.isEmpty() && !type.contains(QStringLiteral("html"))) {
            result.notHtml = true;
            reply->abort();
        }
    });
    QObject::connect(reply, &QNetworkReply::readyRead, &loop, [&]() {
        if (truncated || result.notHtml)
            return;
        result.body += reply->readAll();
        if (result.body.size() > maxBytes) {
            result.body.truncate(maxBytes);
            truncated = true;
            reply->abort();
        }
    });
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    QTimer cancelPoll;
    if (cancel) {
        QObject::connect(&cancelPoll, &QTimer::timeout, &loop, [&]() {
            if (cancel->load())
                reply->abort();
        });
        cancelPoll.start(100);
    }
    if (!reply->isFinished())
        loop.exec();
    cancelPoll.stop();

    if (!truncated && !result.notHtml) {
        result.body += reply->readAll();
        if (reply->error() != QNetworkReply::NoError)
            result.error = reply->errorString();
    }
    result.finalUrl = reply->url();
    delete reply;
    return result;
}

bool isHttp(const QUrl& url) {
    const QString scheme = url.scheme().toLower();
    return url.isValid() && (scheme == QStringLiteral("http") || scheme == QStringLiteral("https"));
}

void addCandidate(const QUrl& url, QList<QUrl>& out) {
    if (isHttp(url) && !out.contains(url))
        out.append(url);
}

// Manifest addresses in page or script text, resolved against the page URL.
void collectCandidates(QString text, const QUrl& page, QList<QUrl>& out) {
    text.replace(QStringLiteral("\\/"), QStringLiteral("/"));
    text.replace(QStringLiteral("\\u002F"), QStringLiteral("/"), Qt::CaseInsensitive);
    text.replace(QStringLiteral("&amp;"), QStringLiteral("&"));

    // A path (no quotes, brackets, '=', '+', '$', '{', '}' ...) ending in .m3u8/.mpd,
    // optionally followed by a query. At least one path character must precede the dot,
    // so a bare '.m3u8' string from a concatenation is not taken for an address.
    static const QRegularExpression re(
        QStringLiteral(R"([^\s"'`<>()\[\]\\{}$=+?,;*|^]+\.(?:m3u8|mpd)(?:\?[^\s"'`<>()\[\]\\{}$]*)?)"),
        QRegularExpression::CaseInsensitiveOption);

    for (auto it = re.globalMatch(text); it.hasNext();) {
        const QRegularExpressionMatch match = it.next();
        const QString path = match.captured(0);
        // `${basePath}/x.m3u8`: a script joined the page's own folder with this path.
        const bool afterTemplate = match.capturedStart(0) > 0 && text.at(match.capturedStart(0) - 1) == QLatin1Char('}');

        const QUrl asUrl(path);
        if (!asUrl.scheme().isEmpty() || path.startsWith(QStringLiteral("//"))) {
            addCandidate(page.resolved(asUrl), out);
        } else if (path.startsWith(QLatin1Char('/'))) {
            // Either root-relative, or (pasted after a folder variable) relative to the
            // page's folder. Try the likelier one first; candidates are verified anyway.
            const QUrl rootRelative = page.resolved(asUrl);
            const QUrl folderRelative = page.resolved(QUrl(path.mid(1)));
            addCandidate(afterTemplate ? folderRelative : rootRelative, out);
            addCandidate(afterTemplate ? rootRelative : folderRelative, out);
        } else {
            addCandidate(page.resolved(asUrl), out);
        }
    }
}

// Same-host scripts the page loads (a player script may build the manifest address).
QList<QUrl> sameHostScripts(const QString& html, const QUrl& page) {
    static const QRegularExpression re(
        QStringLiteral(R"(<script\b[^>]*\bsrc\s*=\s*["']([^"']+)["'])"),
        QRegularExpression::CaseInsensitiveOption);
    QList<QUrl> scripts;
    for (auto it = re.globalMatch(html); it.hasNext() && scripts.size() < kMaxScripts;) {
        const QUrl url = page.resolved(QUrl(it.next().captured(1)));
        if (isHttp(url) && url.host().compare(page.host(), Qt::CaseInsensitive) == 0 && !scripts.contains(url))
            scripts.append(url);
    }
    return scripts;
}

bool isManifest(const QUrl& url, const QByteArray& body) {
    QByteArray start = body.left(4096);
    if (start.startsWith("\xEF\xBB\xBF"))
        start.remove(0, 3);
    start = start.trimmed();
    if (url.path().endsWith(QStringLiteral(".mpd"), Qt::CaseInsensitive))
        return start.contains("<MPD");
    return start.startsWith("#EXTM3U");
}

} // namespace

namespace StreamPageResolver {

bool mayBeWebPage(const std::string& url) {
    const QUrl qurl(QString::fromStdString(url));
    if (!isHttp(qurl) || YtdlpResolver::isYouTubeUrl(url))
        return false;
    const QString path = qurl.path();
    const QString name = path.mid(path.lastIndexOf(QLatin1Char('/')) + 1);
    const qsizetype dot = name.lastIndexOf(QLatin1Char('.'));
    if (dot < 0)
        return true; // "/live/", "/mystream": a page or a stream, the content type decides
    static const QSet<QString> pageExtensions = {
        QStringLiteral("html"), QStringLiteral("htm"), QStringLiteral("xhtml"), QStringLiteral("shtml"),
        QStringLiteral("php"), QStringLiteral("asp"), QStringLiteral("aspx"), QStringLiteral("jsp")};
    return pageExtensions.contains(name.mid(dot + 1).toLower());
}

PageCheck checkPage(const std::string& pageUrl, const std::atomic_bool* cancel) {
    PageCheck check;
    QElapsedTimer budget;
    budget.start();

    const FetchResult page = fetch(QUrl(QString::fromStdString(pageUrl)), kMaxPageBytes, true, kPageTimeoutMs, cancel);
    check.contentType = page.contentType.toStdString();
    if (page.httpStatus >= 400 && page.error.isEmpty()) {
        check.downloadFailed = true;
        check.error = std::format("Could not download the web page: HTTP status {}", page.httpStatus);
        return check;
    }
    if (page.contentLength == 0 && page.error.isEmpty()) {
        check.downloadFailed = true;
        check.error = "The server sent no content";
        return check;
    }
    if (page.notHtml)
        return check; // not a web page: mpv opens the URL itself
    if (!page.error.isEmpty()) {
        check.downloadFailed = true;
        check.error = std::format("Could not download the web page: {}", page.error.toStdString());
        return check;
    }
    check.isPage = true;

    const QUrl base = page.finalUrl.isValid() ? page.finalUrl : QUrl(QString::fromStdString(pageUrl));
    const QString html = QString::fromUtf8(page.body);
    QList<QUrl> candidates;
    collectCandidates(html, base, candidates);
    if (candidates.isEmpty()) {
        for (const QUrl& script : sameHostScripts(html, base)) {
            if (budget.elapsed() > kTotalBudgetMs || (cancel && cancel->load()))
                break;
            const FetchResult js = fetch(script, kMaxPageBytes, false, kCandidateTimeoutMs, cancel);
            if (js.error.isEmpty())
                collectCandidates(QString::fromUtf8(js.body), base, candidates);
        }
    }
    if (candidates.isEmpty()) {
        check.error = "The web page contains no HLS (.m3u8) or DASH (.mpd) stream address";
        return check;
    }

    int tried = 0;
    for (const QUrl& candidate : candidates) {
        if (tried == kMaxCandidates || budget.elapsed() > kTotalBudgetMs || (cancel && cancel->load()))
            break;
        ++tried;
        const FetchResult manifest = fetch(candidate, kMaxManifestBytes, false, kCandidateTimeoutMs, cancel);
        if (manifest.error.isEmpty() && isManifest(candidate, manifest.body)) {
            check.streamUrl = candidate.toString(QUrl::FullyEncoded).toStdString();
            return check;
        }
        sgct::Log::Info(std::format("Stream page: '{}' is no playlist ({}).",
            candidate.toString().toStdString(),
            manifest.error.isEmpty() ? std::string("not a manifest") : manifest.error.toStdString()));
    }
    check.error = std::format("The web page refers to {} stream address(es), but none answered with a playlist",
        candidates.size());
    return check;
}

std::string findStreamUrl(const std::string& pageUrl, std::string& error, const std::atomic_bool* cancel) {
    PageCheck check = checkPage(pageUrl, cancel);
    error = check.error;
    return check.streamUrl;
}

} // namespace StreamPageResolver
