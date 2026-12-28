/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "preshowcheck.h"
#include "utils/guardedthread.h"

#include "application.h"
#include "layersmodel.h"
#include "mpvobject.h"
#include "nodeloaderverifier.h"
#include "playercontroller.h"
#include "playlist/playlistitem.h"
#include "playlist/playlistmodel.h"
#include "slidesmodel.h"
#include "utils/nodemediafolder.h"
#include "utils/syncversion.h"

#include <nlohmann/json.hpp>
#include <sgct/sgct.h>

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QMetaObject>
#include <QTimer>
#include <QVariantMap>

#include <algorithm>
#include <chrono>
#include <thread>

using nlohmann::json;

namespace {

constexpr const char *kKindRequest = "precheck-req";
constexpr const char *kKindAnswer = "precheck";
constexpr int kTickMs = 2000;
// A connected node that has not answered for this long counts as a problem.
constexpr qint64 kAnswerTimeoutMs = 10000;
// Problems listed in one answer. The rest are only counted.
constexpr int kMaxProblems = 200;

qint64 nowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

QString nodeName(int nodeId) {
    const QString address = QString::fromStdString(sgct::ClusterManager::instance().node(nodeId).address());
    return address.isEmpty() ? QStringLiteral("node %1").arg(nodeId) : address;
}

// The node has a DataTransfer connection to the master (each node has its own port).
bool nodeConnected(int nodeId) {
    const int port = sgct::ClusterManager::instance().node(nodeId).dataTransferPort();
    const auto &nm = sgct::NetworkManager::instance();
    for (int i = 0; i < nm.connectionsCount(); ++i) {
        const sgct::Network &connection = nm.connection(i);
        if (connection.type() == sgct::Network::ConnectionType::DataTransfer && connection.port() == port)
            return connection.isConnected();
    }
    return false;
}

// Layers that show a file. The others get their picture from somewhere else, or draw it.
bool showsFile(int type) {
    switch (type) {
#ifdef IMAGE_LAYER
    case BaseLayer::IMAGE:
#endif
#ifdef VIDEO_LAYER
    case BaseLayer::VIDEO:
#endif
#ifdef AUDIO_LAYER
    case BaseLayer::AUDIO:
#endif
#ifdef PDF_SUPPORT
    case BaseLayer::PDF:
#endif
#ifdef MULTI_VIDEO_LAYER
    case BaseLayer::MULTIVIDEO:
#endif
        return true;
    default:
        return false;
    }
}

// Layers with nothing to load.
bool alwaysLoaded(int type) {
    switch (type) {
    case BaseLayer::BASE:
#ifdef TEXT_LAYER
    case BaseLayer::TEXT:
#endif
#ifdef CONTROL_LAYER
    case BaseLayer::CONTROL:
#endif
#ifdef REST_LAYER
    case BaseLayer::REST:
#endif
    case BaseLayer::TCP:
    case BaseLayer::INVALID:
        return true;
    default:
        return false;
    }
}

bool fileMissing(const QString &path) {
    return !path.isEmpty() && !path.contains(QStringLiteral("://")) && !QFileInfo::exists(path);
}

std::string dump(const json &value) {
    return value.dump(-1, ' ', false, json::error_handler_t::replace);
}

} // namespace

static std::atomic<bool> s_preShowCheckReady{false};

PreShowCheck &PreShowCheck::instance() {
    static PreShowCheck s_instance;
    s_preShowCheckReady.store(true, std::memory_order_release);
    return s_instance;
}

bool PreShowCheck::isReady() noexcept {
    return s_preShowCheckReady.load(std::memory_order_acquire);
}

PreShowCheck::PreShowCheck(QObject *parent)
    : QObject(parent)
    , m_isMaster(sgct::Engine::instance().isServer()) {
    if (m_isMaster) {
        m_timer = new QTimer(this);
        m_timer->setInterval(kTickMs);
        connect(m_timer, &QTimer::timeout, this, &PreShowCheck::tick);
    }
}

void PreShowCheck::collect(const std::shared_ptr<BaseLayer> &layer, quint32 id, QVector<LayerInfo> &out) {
    if (!layer || !layer->isEnabled())
        return;
#ifdef MULTI_VIDEO_LAYER
    if (layer->type() == BaseLayer::MULTIVIDEO && layer->hasSubLayers()) {
        const auto subLayers = layer->getSubLayers();
        for (const auto &subLayer : subLayers)
            collect(subLayer, id, out);
        return;
    }
#endif
    LayerInfo info;
    info.id = id;
    info.title = QString::fromStdString(layer->title());
    info.type = QString::fromStdString(layer->typeName());
    if (showsFile(layer->type()))
        info.path = QString::fromStdString(layer->filepath());
    // An input that another computer captures is loaded there.
    if (alwaysLoaded(layer->type()) || !layer->captureTargetIsLocal()) {
        info.loaded = true;
    } else {
        layer->collectLoadStatus();
        info.error = QString::fromStdString(layer->loadError());
        info.loaded = info.error.isEmpty() && layer->ready();
    }
    out.append(info);
}

// ---------------------------------------------------------------------------
// Network threads
// ---------------------------------------------------------------------------

void PreShowCheck::handleData(const void *data, int length) {
    if (!data || length <= 0)
        return;
    try {
        const json root = json::parse(static_cast<const char *>(data), static_cast<const char *>(data) + length);
        if (!root.is_object() || root.value("v", 0) != 1 || !root.contains("kind") || !root["kind"].is_string())
            return;
        const std::string kind = root["kind"].get<std::string>();
        if (!m_isMaster) {
            if (kind != kKindRequest)
                return;
            const std::lock_guard<std::mutex> lock(m_nodeWork->mutex);
            m_nodeWork->files = root.contains("files") ? dump(root["files"]) : std::string("[]");
            m_nodeWork->requested = true;
            return;
        }
        if (kind != kKindAnswer)
            return;
        const int nodeId = root.at("node").get<int>();
        NodeAnswer answer;
        answer.total = root.at("total").get<int>();
        answer.more = root.value("more", 0);
        for (const json &id : root.at("waiting"))
            answer.waiting.append(id.get<quint32>());
        for (const json &problem : root.at("problems")) {
            LayerInfo info;
            info.id = problem.at("id").get<quint32>();
            info.title = QString::fromStdString(problem.value("title", std::string()));
            info.type = QString::fromStdString(problem.value("type", std::string()));
            info.path = QString::fromStdString(problem.value("path", std::string()));
            info.error = QString::fromStdString(problem.value("error", std::string()));
            info.missing = problem.value("missing", false);
            info.inSlide = problem.value("inSlide", true);
            answer.problems.append(info);
        }
        for (const json &file : root.at("files"))
            answer.missingFiles.append(QString::fromStdString(file.get<std::string>()));
        QMetaObject::invokeMethod(
            this, [this, nodeId, answer]() { applyAnswer(nodeId, answer); }, Qt::QueuedConnection);
    } catch (const json::exception &) {
        return; // not JSON (or malformed) - another consumer's packet
    }
}

// ---------------------------------------------------------------------------
// Node side
// ---------------------------------------------------------------------------

void PreShowCheck::nodeTick(const std::vector<std::shared_ptr<BaseLayer>> &layers, const std::vector<std::shared_ptr<BaseLayer>> &images,
                            const std::function<std::string()> &mediaId) {
    if (m_isMaster)
        return;
    std::optional<std::string> answer;
    std::string filesJson;
    {
        const std::lock_guard<std::mutex> lock(m_nodeWork->mutex);
        answer.swap(m_nodeWork->answer);
        if (!answer && (!m_nodeWork->requested || m_nodeWork->running))
            return;
        if (!answer) {
            m_nodeWork->requested = false;
            m_nodeWork->running = true;
            filesJson = m_nodeWork->files;
        }
    }
    if (answer) {
        try {
            sgct::NetworkManager::instance().transferData(std::as_bytes(std::span(*answer)), m_packageCounter.fetch_add(1));
        } catch (...) {
            // No connection: the master asks again.
        }
        return;
    }

    QVector<LayerInfo> infos;
    for (const auto &layer : layers) {
        if (layer)
            collect(layer, layer->identifier(), infos);
    }
    const int total = static_cast<int>(infos.size());
    for (const auto &image : images) {
        QVector<LayerInfo> found;
        collect(image, 0, found);
        for (LayerInfo &info : found) {
            info.inSlide = false;
            if (!info.error.isEmpty())
                infos.append(info);
        }
    }
    const json files = json::parse(filesJson, nullptr, false);
    const bool ownFiles = files.is_array() && std::any_of(files.begin(), files.end(), [](const json &file) { return file.contains("map"); });
    const std::string ownId = ownFiles ? mediaId() : std::string();
    const int nodeId = sgct::ClusterManager::instance().thisNodeId();

    std::thread(guardedThread("pre-show check", [work = m_nodeWork, infos, total, files, ownId, nodeId]() {
        json root;
        root["v"] = 1;
        root["kind"] = kKindAnswer;
        root["node"] = nodeId;
        root["total"] = total;
        root["waiting"] = json::array();
        root["problems"] = json::array();
        root["files"] = json::array();
        int more = 0;
        for (const LayerInfo &info : infos) {
            const bool missing = !info.loaded && fileMissing(info.path);
            if (!missing && info.error.isEmpty()) {
                if (!info.loaded)
                    root["waiting"].push_back(info.id);
                continue;
            }
            if (root["problems"].size() >= kMaxProblems) {
                ++more;
                continue;
            }
            root["problems"].push_back({{"id", info.id},
                                        {"inSlide", info.inSlide},
                                        {"title", info.title.toStdString()},
                                        {"type", info.type.toStdString()},
                                        {"path", info.path.toStdString()},
                                        {"error", info.error.toStdString()},
                                        {"missing", missing}});
        }
        root["more"] = more;
        if (files.is_array()) {
            for (const json &file : files) {
                if (!file.is_object())
                    continue;
                const std::string path = file.value("path", std::string());
                std::vector<std::string> opened{path};
                if (const std::string map = file.value("map", std::string()); !map.empty()) {
                    if (const auto entry = NodeMediaFolder::entryForNode(map, ownId)) {
                        opened = entry->audio;
                        if (!entry->video.empty())
                            opened.push_back(entry->video);
                    }
                }
                if (std::any_of(opened.begin(), opened.end(), [](const std::string &p) { return fileMissing(QString::fromStdString(p)); }))
                    root["files"].push_back(path);
            }
        }
        const std::lock_guard<std::mutex> lock(work->mutex);
        work->answer = dump(root);
        work->running = false;
    })).detach();
}

// ---------------------------------------------------------------------------
// Master side (GUI thread)
// ---------------------------------------------------------------------------

void PreShowCheck::setActive(bool active) {
    if (!m_isMaster || m_active == active)
        return;
    m_active = active;
    if (active) {
        // Nothing known from the last time counts now.
        m_masterDone = false;
        m_layers.clear();
        m_files.clear();
        m_answers.clear();
        m_connectedSince.clear();
        rebuild();
        check();
    } else {
        m_timer->stop();
    }
    Q_EMIT activeChanged();
}

void PreShowCheck::shutdown() {
    m_networkGone = true;
    if (m_timer)
        m_timer->stop();
}

void PreShowCheck::check() {
    if (!m_active || m_networkGone)
        return;
    m_timer->start();
    tick();
}

void PreShowCheck::tick() {
    if (m_networkGone)
        return;
    requestNodes();
    // Also when the look up takes long: the nodes may have answered, or stopped answering.
    rebuild();
    if (m_masterRunning)
        return;

    QVector<MasterLayer> layers;
    const auto addSlide = [&layers](LayersModel *slide, int slideIdx, const QString &name) {
        if (!slide)
            return;
        // Only the layers of the slide, not those that stay visible from an earlier one.
        const Layers own = slide->getLayers();
        for (const auto &layer : own) {
            QVector<LayerInfo> infos;
            if (layer.first)
                collect(layer.first, layer.first->identifier(), infos);
            for (const LayerInfo &info : std::as_const(infos))
                layers.append({info, name, slideIdx, slide->rowOfLayer(layer.first.get())});
        }
    };
    SlidesModel *slides = Application::instance().slidesModel();
    addSlide(slides->masterSlide(), -1, slides->masterSlide() ? slides->masterSlide()->getLayersName() : QString());
    const QList<QSharedPointer<LayersModel>> snapshot = slides->snapshotSlides();
    for (int i = 0; i < snapshot.size(); ++i) {
        if (snapshot[i])
            addSlide(snapshot[i].get(), i, QStringLiteral("%1. %2").arg(i + 1).arg(snapshot[i]->getLayersName()));
    }

    QVector<ShowFile> files;
    const auto addFile = [&files](const QString &label, const QString &path, bool onNodes, bool mainVideo) {
        if (path.isEmpty() || path.contains(QStringLiteral("://")))
            return;
        for (const ShowFile &file : std::as_const(files)) {
            if (file.path == path)
                return;
        }
        ShowFile file;
        file.label = label;
        file.path = path;
        file.onNodes = onNodes;
        file.mainVideo = mainVideo;
        files.append(file);
    };
    auto &variables = SyncHelper::instance().variables;
    // The nodes show the NDI output of the master instead of files of their own.
    const bool nodesPlayFiles = variables.masterNdiOnNodes == 0;
    addFile(tr("Background image"), QString::fromStdString(variables.bgImageFile), true, false);
    addFile(tr("Foreground image"), QString::fromStdString(variables.fgImageFile), true, false);
    MpvObject *mpv = Application::instance().player()->mpv();
    if (PlayListModel *playlist = mpv ? mpv->playlistModel() : nullptr) {
        for (int i = 0; i < playlist->getPlayListSize(); ++i) {
            const QString item = tr("Playlist item %1").arg(i + 1);
            const QString playFile = playlist->filePath(i);
            const bool isPlayFile = QFileInfo(playFile).suffix().compare(QStringLiteral("cplayfile"), Qt::CaseInsensitive) == 0;
            if (isPlayFile) {
                addFile(item, playFile, false, false);
                if (!files.isEmpty() && files.last().path == playFile)
                    files.last().searchPaths = PlayListItem::searchPathsFor(playFile);
            }
            if (playlist->mediaFile(i) != playFile || !isPlayFile)
                addFile(item, playlist->mediaFile(i), nodesPlayFiles, true);
            addFile(tr("%1, audio").arg(item), playlist->separateAudioFile(i), false, false);
            addFile(tr("%1, overlay image").arg(item), playlist->separateOverlayFile(i), nodesPlayFiles, false);
        }
    }

    m_masterRunning = true;
    std::thread(guardedThread("pre-show check", [this, layers, files]() mutable {
        for (MasterLayer &layer : layers)
            layer.info.missing = !layer.info.loaded && fileMissing(layer.info.path);
        QVector<ShowFile> notFound; // in C-Play files
        for (ShowFile &file : files) {
            file.missing = fileMissing(file.path);
            if (!file.searchPaths.isEmpty()) {
                const QStringList missing = PlayListItem::missingFilesIn(file.path, file.searchPaths);
                for (const QString &path : missing) {
                    ShowFile other;
                    other.label = file.label;
                    other.path = path;
                    other.missing = true;
                    notFound.append(other);
                }
            }
            file.nodePath = file.path;
            if (file.mainVideo && file.onNodes && !file.missing) {
                std::string nodeFile, nodeMap;
                NodeMediaFolder::filesForNodes(file.path, nodeFile, nodeMap);
                file.nodePath = QString::fromStdString(nodeFile);
                file.nodeMap = QString::fromStdString(nodeMap);
            }
        }
        files += notFound;
        if (QCoreApplication *app = QCoreApplication::instance()) {
            QMetaObject::invokeMethod(
                app, [this, layers = std::move(layers), files = std::move(files)]() { applyMasterResult(layers, files); },
                Qt::QueuedConnection);
        }
    })).detach();
}

void PreShowCheck::requestNodes() {
    if (m_networkGone || sgct::ClusterManager::instance().numberOfNodes() < 2)
        return;
    json root;
    root["v"] = 1;
    root["kind"] = kKindRequest;
    root["files"] = json::array();
    for (const ShowFile &file : std::as_const(m_files)) {
        if (!file.onNodes)
            continue;
        json entry{{"path", file.nodePath.toStdString()}};
        if (!file.nodeMap.isEmpty())
            entry["map"] = file.nodeMap.toStdString();
        root["files"].push_back(entry);
    }
    const std::string s = dump(root);
    try {
        sgct::NetworkManager::instance().transferData(std::as_bytes(std::span(s)), m_packageCounter.fetch_add(1));
    } catch (...) {
        // A connection that drops while sending: asked again in the next round.
    }
}

void PreShowCheck::applyMasterResult(QVector<MasterLayer> layers, QVector<ShowFile> files) {
    m_masterRunning = false;
    if (!m_active || m_networkGone)
        return;
    const auto sameForNodes = [](const ShowFile &a, const ShowFile &b) {
        return a.onNodes == b.onNodes && a.nodePath == b.nodePath && a.nodeMap == b.nodeMap;
    };
    const bool ask = !std::equal(files.cbegin(), files.cend(), m_files.cbegin(), m_files.cend(), sameForNodes);
    m_layers = std::move(layers);
    m_files = std::move(files);
    m_masterDone = true;
    if (ask) {
        // The nodes have not looked for these files yet.
        m_answers.clear();
        requestNodes();
    }
    rebuild();
}

void PreShowCheck::applyAnswer(int nodeId, NodeAnswer answer) {
    if (!m_active)
        return;
    answer.receivedMs = nowMs();
    m_answers.insert(nodeId, answer);
    rebuild();
}

void PreShowCheck::rebuild() {
    if (m_networkGone)
        return;

    // The same problem of the same layer on several computers is one row.
    struct Row {
        QVariantMap values;
        QStringList where;
    };
    QVector<Row> problems;
    QVector<Row> waiting;
    QHash<QString, int> rowOf; // place in problems or waiting
    const auto add = [&rowOf](QVector<Row> &rows, const QVariantMap &values, const QString &where) {
        QString key;
        for (const QVariant &value : values)
            key += value.toString() + QLatin1Char('\n');
        const auto known = rowOf.constFind(key);
        if (known == rowOf.constEnd()) {
            rowOf.insert(key, static_cast<int>(rows.size()));
            rows.append({values, {where}});
        } else if (Row &row = rows[known.value()]; !row.where.contains(where)) {
            row.where.append(where);
        }
    };
    QMultiHash<quint32, const MasterLayer *> layersById;
    for (const MasterLayer &layer : std::as_const(m_layers))
        layersById.insert(layer.info.id, &layer);
    // The nodes do not know the titles of the layers. The sublayers of a multi-video layer, which
    // have the same id, are told apart by their file.
    const auto masterLayer = [&layersById](quint32 id, const QString &path) -> const MasterLayer * {
        const MasterLayer *found = nullptr;
        for (auto it = layersById.constFind(id); it != layersById.constEnd() && it.key() == id; ++it) {
            if (!found || it.value()->info.path == path)
                found = it.value();
        }
        return found;
    };
    const auto rowFor = [](const QString &kind, const QString &problem, const LayerInfo &info, const MasterLayer *master) {
        return QVariantMap{{QStringLiteral("kind"), kind},
                           {QStringLiteral("problem"), problem},
                           {QStringLiteral("layer"), info.title},
                           {QStringLiteral("path"), QDir::toNativeSeparators(info.path)},
                           {QStringLiteral("slide"), master ? master->slide : QString()},
                           {QStringLiteral("slideIdx"), master ? master->slideIdx : -2},
                           {QStringLiteral("row"), master ? master->row : -1}};
    };
    const auto problemRow = [&rowFor](const LayerInfo &info, const MasterLayer *master) {
        if (info.missing)
            return rowFor(QStringLiteral("missing"), tr("File not found"), info, master);
        // The errors come from the log, where they are the end of a sentence.
        return rowFor(QStringLiteral("failed"), info.error.left(1).toUpper() + info.error.mid(1), info, master);
    };
    const auto waitingRow = [&rowFor](const LayerInfo &info, const MasterLayer *master) {
        return rowFor(QStringLiteral("waiting"), info.path.isEmpty() ? tr("No picture yet") : tr("Not loaded yet"), info, master);
    };
    const auto fileRow = [&rowFor](const ShowFile &file, const QString &path) {
        LayerInfo info;
        info.title = file.label;
        info.path = path;
        return rowFor(QStringLiteral("missing"), tr("File not found"), info, nullptr);
    };
    const auto nodeRow = [&rowFor](const QString &problem) {
        return rowFor(QStringLiteral("node"), problem, LayerInfo(), nullptr);
    };

    QVariantList computers;
    const auto addComputer = [&computers](const QString &name, const QString &status, int loaded, int total, bool ok) {
        computers.append(QVariantMap{{QStringLiteral("name"), name},
                                     {QStringLiteral("status"), status},
                                     {QStringLiteral("loaded"), loaded},
                                     {QStringLiteral("total"), total},
                                     {QStringLiteral("ok"), ok}});
    };
    const auto loadedText = [](int loaded, int total) {
        return total == 0 ? tr("No layers") : tr("%1 of %2 layers loaded").arg(loaded).arg(total);
    };

    bool checking = !m_masterDone;
    const QString here = tr("This computer");
    if (m_masterDone) {
        int loaded = 0;
        bool ok = true;
        for (const ShowFile &file : std::as_const(m_files)) {
            if (file.missing) {
                add(problems, fileRow(file, file.path), here);
                ok = false;
            }
        }
        for (const MasterLayer &layer : std::as_const(m_layers)) {
            if (layer.info.loaded) {
                ++loaded;
            } else if (layer.info.missing || !layer.info.error.isEmpty()) {
                add(problems, problemRow(layer.info, &layer), here);
                ok = false;
            } else {
                add(waiting, waitingRow(layer.info, &layer), here);
            }
        }
        addComputer(here, loadedText(loaded, static_cast<int>(m_layers.size())), loaded, static_cast<int>(m_layers.size()), ok);
    } else {
        addComputer(here, tr("Checking..."), 0, 0, true);
    }

    const auto &cluster = sgct::ClusterManager::instance();
    const qint64 now = nowMs();
    for (int nodeId = 0; nodeId < cluster.numberOfNodes(); ++nodeId) {
        if (nodeId == cluster.thisNodeId())
            continue;
        const QString name = nodeName(nodeId);
        const auto nodeProblem = [&](const QString &problem) {
            add(problems, nodeRow(problem), name);
            addComputer(name, problem, 0, 0, false);
        };
        if (cluster.node(nodeId).dataTransferPort() <= 0) {
            nodeProblem(tr("Can not be checked: it has no data transfer port in the cluster configuration"));
            continue;
        }
        if (!nodeConnected(nodeId)) {
            m_connectedSince.remove(nodeId);
            m_answers.remove(nodeId);
            cplay::sync::NodeVersions::instance().forget(nodeId);
            nodeProblem(tr("Not connected"));
            continue;
        }
        if (!m_connectedSince.contains(nodeId))
            m_connectedSince.insert(nodeId, now);
        if (const auto version = cplay::sync::NodeVersions::instance().get(nodeId);
            version && version->format != cplay::sync::SyncFormat) {
            nodeProblem(tr("Shows nothing: it runs C-Play %1 and the master %2")
                            .arg(QString::fromStdString(version->version), Application::version()));
            continue;
        }
        const auto answer = m_answers.constFind(nodeId);
        const bool answered = answer != m_answers.constEnd();
        if (now - (answered ? answer->receivedMs : m_connectedSince.value(nodeId)) > kAnswerTimeoutMs) {
            nodeProblem(tr("Does not answer (all computers need the same version of C-Play)"));
            continue;
        }
        if (!answered) {
            checking = true;
            addComputer(name, tr("Checking..."), 0, 0, true);
            continue;
        }

        for (const QString &path : answer->missingFiles) {
            for (const ShowFile &file : std::as_const(m_files)) {
                if (file.onNodes && file.nodePath == path)
                    add(problems, fileRow(file, path), name);
            }
        }
        int bad = answer->more;
        for (LayerInfo info : answer->problems) {
            const MasterLayer *layer = nullptr;
            if (info.inSlide) {
                ++bad;
                layer = masterLayer(info.id, info.path);
                if (layer)
                    info.title = layer->info.title;
            } else {
                info.title = tr("Image");
                for (const ShowFile &file : std::as_const(m_files)) {
                    if (file.nodePath == info.path)
                        info.title = file.label;
                }
            }
            add(problems, problemRow(info, layer), name);
        }
        if (answer->more > 0)
            add(problems, nodeRow(tr("%1 more problems").arg(answer->more)), name);
        for (const quint32 id : answer->waiting) {
            // A layer that the master no longer has is on its way out on the node too.
            if (const MasterLayer *layer = masterLayer(id, QString()))
                add(waiting, waitingRow(layer->info, layer), name);
        }
        const int loaded = std::max(0, answer->total - static_cast<int>(answer->waiting.size()) - bad);
        addComputer(name, loadedText(loaded, answer->total), loaded, answer->total,
                    answer->problems.isEmpty() && answer->more == 0 && answer->missingFiles.isEmpty());
    }

    if (cluster.numberOfNodes() > 1 && !SyncHelper::instance().variables.syncOn)
        add(problems, nodeRow(tr("Sync is turned off, so the nodes do not follow the master")), tr("All nodes"));
    const QJsonArray failedMain = NodeLoaderVerifier::instance().mainVideoLoadState().value(QStringLiteral("failed")).toArray();
    for (const QJsonValue &name : failedMain) {
        LayerInfo info;
        info.title = tr("Main video");
        info.path = QString::fromStdString(SyncHelper::instance().variables.loadedFile);
        info.error = tr("Could not be loaded");
        add(problems, problemRow(info, nullptr), name.toString());
    }

    QVariantList rows;
    // Nodes that can not be checked come first, then by slide.
    const auto slideOf = [](const Row &row) { return row.values.value(QStringLiteral("slideIdx")).toInt(); };
    const auto isNode = [](const Row &row) { return row.values.value(QStringLiteral("kind")).toString() == QStringLiteral("node"); };
    std::stable_sort(problems.begin(), problems.end(), [&](const Row &a, const Row &b) {
        return isNode(a) != isNode(b) ? isNode(a) : slideOf(a) < slideOf(b);
    });
    std::stable_sort(waiting.begin(), waiting.end(), [&](const Row &a, const Row &b) { return slideOf(a) < slideOf(b); });
    for (const auto *list : {&problems, &waiting}) {
        for (const Row &row : *list) {
            QVariantMap values = row.values;
            values.insert(QStringLiteral("where"), row.where.join(QStringLiteral(", ")));
            rows.append(values);
        }
    }

    const QString state = !problems.isEmpty() ? QStringLiteral("problems")
                          : checking          ? QStringLiteral("checking")
                          : !waiting.isEmpty() ? QStringLiteral("waiting")
                                               : QStringLiteral("ready");
    if (state == m_state && m_problemCount == problems.size() && m_waitingCount == waiting.size()
        && m_computers == computers && m_rows == rows)
        return;
    m_state = state;
    m_problemCount = static_cast<int>(problems.size());
    m_waitingCount = static_cast<int>(waiting.size());
    m_computers = computers;
    m_rows = rows;
    Q_EMIT changed();
}
