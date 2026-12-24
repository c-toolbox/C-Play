/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef PRESHOWCHECK_H
#define PRESHOWCHECK_H

#include <QHash>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QVariantList>
#include <QVector>

#include <layers/baselayer.h>

#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

class LayersModel;
class QTimer;

// Is everything ready for the show? Lists the files that are missing, the layers that could not
// be loaded or have not loaded yet, on the master and on each node, and the nodes that do not
// answer.
//
// Runs while active (the check panel is open), about every other second. The master looks at its
// own layers and asks the nodes over the SGCT DataTransfer channel ("kind":"precheck-req"). A node
// answers with a complete report of its layers ("kind":"precheck"), unlike NodeLoaderVerifier,
// which reports each failure once: a node that says nothing is shown as a problem, not as ready.
// Files are looked up on worker threads, since a missing network drive can take long to answer.
class PreShowCheck : public QObject {
    Q_OBJECT
    // The checks run while this is true.
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY activeChanged)
    // "problems", "checking" (no complete answer yet), "waiting" (no problems, but layers that are
    // not loaded yet) or "ready".
    Q_PROPERTY(QString state READ state NOTIFY changed)
    Q_PROPERTY(int problemCount READ problemCount NOTIFY changed)
    // Layers that are not loaded yet somewhere.
    Q_PROPERTY(int waitingCount READ waitingCount NOTIFY changed)
    // One entry per computer: name, status, loaded, total and ok.
    Q_PROPERTY(QVariantList computers READ computers NOTIFY changed)
    // The problems first, then the layers not loaded yet: kind ("node", "missing", "failed" or
    // "waiting"), where, slide, slideIdx (-1 is the master slide, -2 none), row, layer, problem, path.
    Q_PROPERTY(QVariantList rows READ rows NOTIFY changed)

public:
    // Construct on the main thread only, see NodeLoaderVerifier.
    static PreShowCheck &instance();
    static bool isReady() noexcept;

    PreShowCheck(const PreShowCheck &) = delete;
    PreShowCheck(PreShowCheck &&) = delete;
    PreShowCheck &operator=(const PreShowCheck &) = delete;
    PreShowCheck &operator=(PreShowCheck &&) = delete;

    bool active() const { return m_active; }
    void setActive(bool active);
    QString state() const { return m_state; }
    int problemCount() const { return m_problemCount; }
    int waitingCount() const { return m_waitingCount; }
    QVariantList computers() const { return m_computers; }
    QVariantList rows() const { return m_rows; }

    // Checks now, without waiting for the next round.
    Q_INVOKABLE void check();

    // Master: call before the network is closed.
    void shutdown();

    // Both sides, network threads.
    void handleData(const void *data, int length);

    // Node, main thread, every frame: answers the master's request with the state of the layers of
    // the slides. images are the images shown outside the slides (background, overlay and
    // foreground), of which only failures are reported. mediaId returns the id of this node in
    // per-node media folders (see NodeMediaFolder).
    void nodeTick(const std::vector<std::shared_ptr<BaseLayer>> &layers, const std::vector<std::shared_ptr<BaseLayer>> &images,
                  const std::function<std::string()> &mediaId);

Q_SIGNALS:
    void activeChanged();
    void changed();

private:
    explicit PreShowCheck(QObject *parent = nullptr);
    ~PreShowCheck() override = default;

    // A layer as seen on one computer. The sublayers of a multi-video layer have an entry each,
    // with the id of the layer.
    struct LayerInfo {
        quint32 id = 0;
        QString title;
        QString type;
        QString path; // empty when the layer does not show a file
        QString error;
        bool loaded = false;
        bool missing = false;
        bool inSlide = true; // false for an image shown outside the slides
    };
    // A file the show uses outside the slides.
    struct ShowFile {
        QString label;
        QString path;
        bool onNodes = false;
        bool mainVideo = false; // the nodes may have files of their own
        // Not empty for a C-Play file: where the files named in it are searched for. Those that
        // are not found are left out when the playlist is loaded.
        QStringList searchPaths;
        bool missing = false;
        // What the nodes open: the file, or the files of each node (see NodeMediaFolder).
        QString nodePath;
        QString nodeMap;
    };
    struct MasterLayer {
        LayerInfo info;
        QString slide;
        int slideIdx = -2;
        int row = -1;
    };
    struct NodeAnswer {
        qint64 receivedMs = 0;
        int total = 0;
        QVector<quint32> waiting;
        QVector<LayerInfo> problems;
        int more = 0; // problems that did not fit
        QStringList missingFiles;
    };

    static void collect(const std::shared_ptr<BaseLayer> &layer, quint32 id, QVector<LayerInfo> &out);

    // Master, GUI thread.
    void tick();
    void requestNodes();
    void applyMasterResult(QVector<MasterLayer> layers, QVector<ShowFile> files);
    void applyAnswer(int nodeId, NodeAnswer answer);
    void rebuild();

    const bool m_isMaster;
    std::atomic_int m_packageCounter = 0;

    bool m_active = false;
    bool m_networkGone = false;
    QTimer *m_timer = nullptr;
    bool m_masterRunning = false; // the files are being looked up
    bool m_masterDone = false;
    QVector<MasterLayer> m_layers;
    QVector<ShowFile> m_files;
    QHash<int, NodeAnswer> m_answers;    // by node id
    QHash<int, qint64> m_connectedSince; // by node id, or since the check was started
    QString m_state = QStringLiteral("checking");
    int m_problemCount = 0;
    int m_waitingCount = 0;
    QVariantList m_computers;
    QVariantList m_rows;

    // Node: the request that waits for an answer, and the answer when it is ready. Shared with the
    // worker thread that looks up the files.
    struct NodeWork {
        std::mutex mutex;
        bool requested = false;
        bool running = false;
        std::string files; // JSON array from the request
        std::optional<std::string> answer;
    };
    std::shared_ptr<NodeWork> m_nodeWork = std::make_shared<NodeWork>();
};

#endif // PRESHOWCHECK_H
