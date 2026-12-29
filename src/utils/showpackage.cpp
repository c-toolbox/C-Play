// SPDX-License-Identifier: GPL-3.0-or-later

#include "showpackage.h"
#include "documenttypes.h"
#include "documentvalidation.h"
#include "jsonfile.h"
#include "nodemediafolder.h"
#include "pathutils.h"
#include "textencoding.h"

#include <QDir>
#include <QMap>
#include <QSet>
#include <QTemporaryDir>

using namespace Qt::StringLiterals;

namespace ShowPackage {
namespace {
using Rewrite = std::function<QString(const QString &)>;
struct Failure { QString message; };

void rewrite(QJsonObject &obj, const QString &key, const Rewrite &map) {
    const auto value = obj.value(key).toString();
    if (!value.isEmpty())
        obj.insert(key, map(value));
}

// Both path forms, including separate audio overrides, have to be handled
// identically on export and when the master sends the composition to nodes.
void composition(QJsonObject &root, const Rewrite &map, const QStringList *nodeIds = nullptr) {
    auto master = root.value(u"master"_s).toObject();
    rewrite(master, u"file"_s, map);
    rewrite(master, u"audioFile"_s, map);
    root.insert(u"master"_s, master);
    auto videos = root.value(u"videos"_s).toArray();
    for (auto v : videos) {
        auto video = v.toObject();
        rewrite(video, u"audioFile"_s, map);
        auto paths = video.value(u"paths"_s).toObject();
        const auto pattern = video.value(u"pathTemplate"_s).toString();
        if (nodeIds && pattern.contains(u"{nodeId}"_s)) {
            if (nodeIds->isEmpty())
                throw Failure{u"Cannot expand {nodeId} without node IDs in data/nodes.json."_s};
            for (const auto &id : *nodeIds) {
                const auto existing = paths.value(id);
                const auto path = QString(pattern).replace(u"{nodeId}"_s, id);
                if (existing.isObject()) {
                    auto entry = existing.toObject();
                    if (entry.value(u"file"_s).toString().isEmpty())
                        entry.insert(u"file"_s, path);
                    paths.insert(id, entry);
                } else if (existing.toString().isEmpty()) {
                    paths.insert(id, path);
                }
            }
            video.remove(u"pathTemplate"_s);
        } else {
            rewrite(video, u"pathTemplate"_s, map);
        }
        for (auto it = paths.begin(); it != paths.end(); ++it) {
            if (it.value().isObject()) {
                auto entry = it.value().toObject();
                rewrite(entry, u"file"_s, map);
                rewrite(entry, u"audioFile"_s, map);
                it.value() = entry;
            } else if (!it.value().toString().isEmpty()) {
                it.value() = map(it.value().toString());
            }
        }
        video.insert(u"paths"_s, paths);
        v = video;
    }
    root.insert(u"videos"_s, videos);
}

struct Cancelled {};
struct Collector {
    const Request &request;
    const Progress &progress;
    Result result;
    QMap<QString, QString> names; // absolute source -> package-relative path
    QMap<QString, QString> folders;
    QSet<QString> used;
    QMap<QString, QJsonObject> documents;
    QMap<QString, QString> copies; // destination -> source
    qint64 total = 0;
    qint64 done = 0;

    void report(const QString &name) const {
        if (progress && !progress(name, done, total))
            throw Cancelled{};
    }

    void queue(const QFileInfo &file, const QString &dest) {
        if (copies.value(dest) == file.absoluteFilePath())
            return;
        if (used.contains(dest.toCaseFolded()))
            throw Failure{u"File name conflict in package: "_s + dest};
        used.insert(dest.toCaseFolded());
        copies.insert(dest, file.absoluteFilePath());
        total += file.size();
    }

    void nodeFiles(const QFileInfo &file, const QString &folder) {
        const QFileInfo replacement(NodeMediaFolder::replacementFor(file.absoluteFilePath()));
        if (replacement.isFile()) {
            queue(replacement, folder + replacement.fileName());
            result.warnings << u"Check that the master has the full node media, including _NODE files."_s;
        }
        const auto root = NodeMediaFolder::folderFor(file.absoluteFilePath());
        if (root.isEmpty())
            return;
        result.warnings << u"Check that _NODES folders on the master contain full files. Placeholders are copied as they are."_s;
        for (const auto &node : QDir(root).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot)) {
            const QString prefix = folder + QDir(root).dirName() + u'/' + node.fileName() + u'/';
            for (const auto &item : QDir(node.absoluteFilePath()).entryInfoList(QDir::Files)) {
                if (NodeMediaFolder::isAudioFile(item.fileName())
                    || (item.completeBaseName().compare(file.completeBaseName(), Qt::CaseInsensitive) == 0
                        && DocumentTypes::isVideoFile(item)))
                    queue(item, prefix + item.fileName());
            }
        }
    }

    QString add(const QString &value, const QStringList &locations, bool mainMedia = false, int depth = 0) {
        const auto local = PathUtils::toLocalPath(value);
        if (local.contains(u"://"_s)) {
            result.warnings << u"Network media still needs its original connection."_s;
            return value;
        }
        const auto resolved = PathUtils::checkAndCorrectPath(local, locations);
        const QFileInfo file(resolved);
        if (resolved.isEmpty() || !file.isFile())
            throw Failure{u"File not found: "_s + value};
        const auto path = file.absoluteFilePath();
        const auto *type = DocumentTypes::fromSuffix(file.suffix());
        if (!type) {
            // Preserve file names (including the names that select node audio)
            // and keep unrelated source directories apart.
            const auto dir = file.absolutePath();
            if (!folders.contains(dir))
                folders.insert(dir, u"Media/%1/"_s.arg(folders.size() + 1, 3, 10, QChar(u'0')));
            const auto folder = folders.value(dir);
            if (mainMedia)
                nodeFiles(file, folder);
            const QString name = folder + file.fileName();
            queue(file, name);
            return name;
        }
        if (names.contains(path))
            return names.value(path);
        if (depth > 32)
            throw Failure{u"Too many nested show documents: "_s + path};
        report(file.fileName());
        QString name = file.fileName();
        for (int i = 2; used.contains(name.toCaseFolded()); ++i)
            name = file.completeBaseName() + u"-%1."_s.arg(i) + file.suffix();
        names.insert(path, name);
        used.insert(name.toCaseFolded());

        QFile source(path);
        if (!source.open(QIODevice::ReadOnly))
            throw Failure{path + u" — "_s + source.errorString()};
        const auto doc = QJsonDocument::fromJson(TextEncoding::toUtf8(source.readAll()));
        auto obj = doc.object();
        if (source.error() != QFileDevice::NoError || obj.isEmpty())
            throw Failure{u"Cannot read show document: "_s + path};
        QStringList search{file.absolutePath(), request.mediaLocation, request.fileLocation, request.univiewLocation};
        if (type == &DocumentTypes::Playlist || type == &DocumentTypes::Multi)
            search.swapItemsAt(1, 2);
        const auto asset = [&](const QString &p) { return add(p, search, false, depth + 1); };
        const auto media = [&](const QString &p) { return add(p, search, true, depth + 1); };

        if (type == &DocumentTypes::Presentation) {
            if (!DocumentValidation::validPresentation(doc))
                throw Failure{u"Invalid presentation: "_s + path};
            const auto slide = [&](QJsonObject s) {
                rewrite(s, u"thumbnailFile"_s, asset);
                auto layers = s.value(u"layers"_s).toArray();
                for (auto item : layers) {
                    auto layer = item.toObject();
                    const auto kind = layer.value(u"type"_s).toString();
                    const auto ref = layer.value(u"path"_s).toString();
                    if (kind == u"Image" || kind == u"Video" || kind == u"Audio" || kind == u"PDF"
                        || kind == u"Shader" || kind == u"MultiVideo"
                        || (kind == u"DirectShow" && !ref.contains(u'|') && !layer.contains(u"directShowPreset"_s))) {
                        rewrite(layer, u"path"_s, asset);
                    } else if (kind != u"Text" && kind != u"Control") {
                        result.warnings << kind + u" layers still need their original sources or connections."_s;
                    }
                    item = layer;
                }
                s.insert(u"layers"_s, layers);
                return s;
            };
            if (obj.contains(u"master"_s))
                obj.insert(u"master"_s, slide(obj.value(u"master"_s).toObject()));
            auto slides = obj.value(u"slides"_s).toArray();
            for (auto s : slides)
                s = slide(s.toObject());
            obj.insert(u"slides"_s, slides);
        } else if (type == &DocumentTypes::Playlist) {
            if (!obj.value(u"playlist"_s).isArray())
                throw Failure{u"Invalid playlist: "_s + path};
            auto entries = obj.value(u"playlist"_s).toArray();
            for (auto entry : entries) {
                if (!DocumentValidation::validPlaylistEntry(entry))
                    throw Failure{u"Invalid playlist entry in "_s + path};
                auto row = entry.toObject();
                rewrite(row, u"file"_s, media);
                rewrite(row, u"list_audio_file"_s, asset);
                entry = row;
            }
            obj.insert(u"playlist"_s, entries);
        } else if (type == &DocumentTypes::File) {
            if (obj.value(u"video"_s).toString().isEmpty() && obj.value(u"stream"_s).toString().isEmpty()
                && obj.value(u"multivideo"_s).toString().isEmpty())
                throw Failure{u"Missing media in "_s + path};
            rewrite(obj, u"video"_s, media);
            for (const auto &key : {u"audio"_s, u"overlay"_s, u"multivideo"_s})
                rewrite(obj, key, asset);
            if (obj.contains(u"stream"_s))
                result.warnings << u"Streams still need their original connection."_s;
        } else {
            if (obj.value(u"master"_s).toObject().value(u"file"_s).toString().isEmpty() || !obj.value(u"videos"_s).isArray())
                throw Failure{u"Invalid MultiVideo composition: "_s + path};
            composition(obj, asset, &request.nodeIds);
        }
        documents.insert(name, obj);
        return name;
    }

    void run() {
        const QFileInfo target(request.destination);
        if (request.documents.isEmpty() || target.fileName().isEmpty() || !target.dir().exists())
            throw Failure{u"Choose a show document and a destination folder."_s};
        if (target.exists())
            throw Failure{u"Destination already exists: "_s + target.absoluteFilePath()};
        for (const auto &file : request.documents) {
            if (!DocumentTypes::fromSuffix(QFileInfo(PathUtils::toLocalPath(file)).suffix()))
                throw Failure{u"Unsupported show document: "_s + file};
            add(file, {});
        }
        // Nothing is published until all references resolve and every copy
        // has succeeded. QTemporaryDir cleans up cancelled and failed attempts.
        QTemporaryDir staging(target.dir().filePath(u".cplay-XXXXXX"_s));
        if (!staging.isValid())
            throw Failure{staging.errorString()};
        for (auto it = documents.cbegin(); it != documents.cend(); ++it) {
            report(it.key());
            if (!JsonFile::save(staging.filePath(it.key()), QJsonDocument(it.value())))
                throw Failure{u"Cannot write "_s + it.key()};
        }
        QByteArray buffer(4 * 1024 * 1024, Qt::Uninitialized);
        for (auto it = copies.cbegin(); it != copies.cend(); ++it) {
            report(it.key());
            QFile in(it.value()), out(staging.filePath(it.key()));
            if (!in.open(QIODevice::ReadOnly))
                throw Failure{it.value() + u" — "_s + in.errorString()};
            if (!QDir().mkpath(QFileInfo(out).absolutePath()) || !out.open(QIODevice::WriteOnly | QIODevice::NewOnly))
                throw Failure{u"Cannot create "_s + it.key() + u" — "_s + out.errorString()};
            while (true) {
                const auto size = in.read(buffer.data(), buffer.size());
                if (size < 0)
                    throw Failure{it.value() + u" — "_s + in.errorString()};
                if (size == 0)
                    break;
                if (out.write(buffer.constData(), size) != size)
                    throw Failure{it.key() + u" — "_s + out.errorString()};
                done += size;
                report(it.key());
            }
            if (!out.flush() || out.size() != in.size())
                throw Failure{u"Incomplete copy: "_s + it.key()};
        }
        report(target.fileName());
        if (!target.dir().rename(staging.path(), target.absoluteFilePath()))
            throw Failure{u"Cannot create package: "_s + target.absoluteFilePath()};
        staging.setAutoRemove(false);
        result.fileCount = int(documents.size() + copies.size());
        result.warnings.removeDuplicates();
    }
};
} // namespace

Result collect(const Request &request, const Progress &progress) {
    Collector collector{request, progress};
    try {
        collector.run();
    } catch (const Cancelled &) {
        collector.result.cancelled = true;
    } catch (const Failure &failure) {
        collector.result.error = failure.message;
    } catch (const std::exception &error) {
        collector.result.error = QString::fromUtf8(error.what());
    }
    return collector.result;
}

QByteArray compositionForPlayback(const QByteArray &json, const QString &path) {
    auto root = QJsonDocument::fromJson(json).object();
    if (!root.value(u"videos"_s).isArray() || !root.value(u"master"_s).isObject())
        return json;
    const auto dir = QFileInfo(path).absoluteDir();
    bool changed = false;
    composition(root, [&](const QString &ref) {
        if (QDir::isRelativePath(ref) && !ref.contains(u"://"_s) && QFileInfo(dir, ref).isFile()) {
            changed = true;
            return dir.absoluteFilePath(ref);
        }
        return ref;
    });
    return changed ? QJsonDocument(root).toJson(QJsonDocument::Compact) : json;
}
} // namespace ShowPackage
