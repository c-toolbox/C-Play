// SPDX-License-Identifier: GPL-3.0-or-later
#include <utils/showpackage.h>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QThread>
#include <cstdio>
#include <stdexcept>

using namespace Qt::StringLiterals;

static void check(bool ok, const char *why) {
    if (!ok)
        throw std::runtime_error(why);
}

static bool moveFixture(const QString &from, const QString &to) {
#ifdef Q_OS_WIN
    // A transient Windows file lock can prevent renaming a freshly populated directory.
    for (int attempt = 0; attempt < 10; ++attempt) {
        if (QDir().rename(from, to))
            return true;
        QThread::msleep(25);
    }
#endif
    return QDir().rename(from, to);
}

static void checkPackage() {
    QTemporaryDir tmp;
    check(tmp.isValid(), "temp");
    const auto source = tmp.filePath(u"source"_s);
    const auto put = [&](const QString &file, const QByteArray &bytes) {
        QFile f(source + u'/' + file);
        check(QDir().mkpath(QFileInfo(f).path()) && f.open(QFile::WriteOnly) && f.write(bytes) == bytes.size(), "write");
    };
    put(u"slides.cplaypres"_s, R"({"master":{"layers":[
        {"type":"Shader","path":"effect.fs","grid":"dome","stereoscopic":"no","title":"clouds"}]},
        "slides":[{"thumbnailFile":"thumb.jpg","notes":"keep","layers":[
        {"type":"Image","path":"A/pic.jpg","grid":"plane","stereoscopic":"no","title":"a"},
        {"type":"Image","path":"B/pic.jpg","grid":"plane","stereoscopic":"no","title":"b"},
        {"type":"Text","path":"plain text","grid":"plane","stereoscopic":"no","title":"label"},
        {"type":"NDI","path":"camera","grid":"plane","stereoscopic":"no","title":"camera"}]}]})");
    put(u"movies.cplaylist"_s, R"({"playlist":[{"file":"movie.cplayfile","list_audio_file":"sound.wav"},{"file":"movie.mp4"}]})");
    put(u"movie.cplayfile"_s, R"({"video":"movie.mp4","audio":"sound.wav","overlay":"A/pic.jpg","multivideo":"tiles.cplaymulti"})");
    put(u"tiles.cplaymulti"_s, R"({"master":{"file":"movie.mp4"},"videos":[{"pathTemplate":"{nodeId}/tile.mp4",
        "paths":{"left":{"file":"left.mp4","audioFile":"sound.wav"},"other":"other.mp4"}}]})");
    for (const auto &name : {u"effect.fs"_s, u"thumb.jpg"_s, u"A/pic.jpg"_s, u"B/pic.jpg"_s, u"movie.mp4"_s,
                             u"movie_NODE.mp4"_s, u"movie_NODES/left/movie.mp4"_s, u"movie_NODES/default/audio.wav"_s,
                             u"sound.wav"_s, u"left.mp4"_s, u"other.mp4"_s, u"right/tile.mp4"_s})
        put(name, name.toUtf8());
    const auto dest = tmp.filePath(u"package"_s);
    ShowPackage::Request request{{source + u"/slides.cplaypres"_s, source + u"/movies.cplaylist"_s}, dest,
                                 {}, {}, {}, {u"left"_s, u"right"_s}};
    check(ShowPackage::collect(request, [](const auto &, qint64 done, qint64) { return !done; }).cancelled
          && !QFileInfo::exists(dest), "cancel");
    const auto result = ShowPackage::collect(request);
    check(result.error.isEmpty(), qPrintable(result.error));
    check(result.fileCount == 16 && result.warnings.size() == 3, "deduplication, node and live sources");
    check(!ShowPackage::collect(request).error.isEmpty(), "overwrite");
    const QDir moved(tmp.filePath(u"moved"_s));
    check(moveFixture(dest, moved.path()), "move package");
    check(moveFixture(source, tmp.filePath(u"original"_s)), "move sources");
    const auto read = [&](const QString &path) {
        QFile f(moved.filePath(path));
        check(f.open(QFile::ReadOnly), qPrintable(path));
        return f.readAll();
    };
    const auto slides = QJsonDocument::fromJson(read(u"slides.cplaypres"_s)).object();
    check(read(slides[u"master"_s][u"layers"_s].toArray().first()[u"path"_s].toString()) == "effect.fs", "shader");
    const auto slide = slides[u"slides"_s].toArray().first().toObject();
    const auto layers = slide[u"layers"_s].toArray();
    check(read(layers.at(0)[u"path"_s].toString()) == "A/pic.jpg" && read(layers.at(1)[u"path"_s].toString()) == "B/pic.jpg",
          "same base name");
    check(slide[u"notes"_s] == u"keep"_s && layers.at(2)[u"path"_s] == u"plain text"_s, "preserve non-files");
    check(read(slide[u"thumbnailFile"_s].toString()) == "thumb.jpg", "thumbnail");
    const auto row = QJsonDocument::fromJson(read(u"movies.cplaylist"_s)).object()[u"playlist"_s].toArray().first().toObject();
    const auto movie = QJsonDocument::fromJson(read(row[u"file"_s].toString())).object();
    check(read(row[u"list_audio_file"_s].toString()) == "sound.wav" && read(movie[u"overlay"_s].toString()) == "A/pic.jpg",
          "playlist audio and overlay");
    const auto folder = QFileInfo(movie[u"video"_s].toString()).path();
    check(read(folder + u"/movie_NODE.mp4"_s) == "movie_NODE.mp4"
        && read(folder + u"/movie_NODES/default/audio.wav"_s) == "movie_NODES/default/audio.wav", "node files");
    const auto multi = movie[u"multivideo"_s].toString();
    const auto resolved = ShowPackage::compositionForPlayback(read(multi), moved.filePath(multi));
    const auto paths = QJsonDocument::fromJson(resolved).object()[u"videos"_s].toArray().first()[u"paths"_s].toObject();
    check(QFileInfo(paths[u"left"_s][u"audioFile"_s].toString()).isFile()
        && QFileInfo(paths[u"right"_s].toString()).isFile() && QFileInfo(paths[u"other"_s].toString()).isFile(), "node paths");
    put(u"missing.cplayfile"_s, R"({"video":"gone.mov"})");
    request.documents = {source + u"/missing.cplayfile"_s};
    check(ShowPackage::collect(request).error.contains(u"gone.mov"_s) && !QFileInfo::exists(dest), "missing file");

    // A bad later cue must not leave a partial show or silently renumber the playlist.
    put(u"clip.mp4"_s, "clip");
    put(u"bad.cplaylist"_s, R"({"playlist":[{"file":"clip.mp4"},{"file":"clip.mp4","list_grid_mode":5}]})");
    request.documents = {source + u"/bad.cplaylist"_s};
    check(!ShowPackage::collect(request).error.isEmpty() && !QFileInfo::exists(dest), "invalid second cue");
    put(u"bad.cplaypres"_s, R"({"master":{"layers":[{"type":"Text"}]},"slides":[{}]})");
    request.documents = {source + u"/bad.cplaypres"_s};
    check(!ShowPackage::collect(request).error.isEmpty() && !QFileInfo::exists(dest), "invalid master layer");
}

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    try {
        checkPackage();
    } catch (const std::exception &error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
}
