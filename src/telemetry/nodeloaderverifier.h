/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef NODELOADERVERIFIER_H
#define NODELOADERVERIFIER_H

#include <QObject>
#include <QHash>
#include <QJsonObject>
#include <QString>
#include <QVariantList>

#include <atomic>
#include <chrono>
#include <memory>
#include <mutex>
#include <vector>

#include <layers/baselayer.h>
#include <layers/mpvlayer.h>

class QTimer;

// One load failure reported by a cluster node (master-side storage + QML row).
struct NodeLoadFailure {
    int nodeId = -1;
    QString name;        // resolved from the cluster config on the master
    QString path;        // source path (or DirectShow capture key) that failed to load
    QString layerTitle;
    QString layerType;
    QString error;       // short human-readable reason
    qint64 ts = 0;       // master-side: first-report time (system_clock ms)
};

// Verifies that files the master synced to the cluster nodes actually loaded on each node.
// Mirrors NodeTelemetryManager and reuses the same SGCT DataTransfer channel, but is always-on
// and event-driven: a node sends a packet only when its set of failed loads changes (new,
// changed or recovered), so steady-state traffic is zero. Packets carry "kind":"loadfail" to
// discriminate them from telemetry packets on the shared channel.
//
// It also tracks the main video loads: every load the master syncs carries an id, each node
// reports ("kind":"mainload") when the file for that id is loading, ready or failed, and the
// master holds playback (mainVideoReady()) until every node connected over DataTransfer has
// answered for the current id. Nodes that are not connected cannot be asked and do not count.
//
// Seeks the master waits for (fade to here) work the same way: each carries an id, and each
// node reports ("kind":"seekdone") once its main video shows the time of that id.
//
// Constructed on the main thread in both the master and the node processes; SGCT's network
// callbacks run on network threads, so all shared state is mutex/atomic protected and QML
// notifications are delivered through queued invocations.
class NodeLoaderVerifier : public QObject {
    Q_OBJECT

public:
    // Must only be called from the main thread once QApplication/QCoreApplication exists
    // (Application's constructor on the master, main()'s node branch on nodes). Non-main-thread
    // entry points must check isReady() first so they can never trigger construction off the
    // main thread.
    static NodeLoaderVerifier &instance();

    // True once the singleton has been constructed on the main thread. Safe to call from any
    // thread; never triggers construction. SGCT's network callbacks and the render loop must
    // check this before calling instance().
    static bool isReady() noexcept;

    NodeLoaderVerifier(const NodeLoaderVerifier &) = delete;
    NodeLoaderVerifier(NodeLoaderVerifier &&) = delete;
    NodeLoaderVerifier &operator=(const NodeLoaderVerifier &) = delete;
    NodeLoaderVerifier &operator=(NodeLoaderVerifier &&) = delete;

    // Master-side decode of node load-failure packets (runs on SGCT's network thread).
    void handleNodeData(const void *data, int length, int packageId, int clientIndex);

    // DataTransfer connection status changes (runs on SGCT's network thread). On the master a
    // disconnect drops that node's failures immediately; on a node a reconnect resets the dedupe
    // snapshot so still-failing paths are re-reported to the fresh session.
    void handleNodeStatus(bool connected, int clientIndex);

    // Rows for QML: one entry per (node, path) failure, nodes ordered by id.
    QVariantList loadFailuresList() const;

    // Node-side collection, called from postDraw(); self-throttled and event-driven - walks the
    // layers recursively (descending into sub-layers), refreshes each layer's load status via
    // collectLoadStatus(), and sends a packet only for failures that are new/changed or
    // recovered since the last send.
    void collectAndSend(const std::vector<std::shared_ptr<BaseLayer>> &primary,
                        const std::vector<std::shared_ptr<BaseLayer>> &secondary);

    // Master, GUI thread: a main video load starts. Returns its id, to sync to the nodes with
    // the file. A load the nodes do not get (tracked = false, e.g. multi-video or sync off) is
    // ready at once.
    int beginMainVideoLoad(bool tracked = true);
    void setMasterVideoTiming(cplay::sync::VideoTiming timing);

    // Master: true when every node connected over DataTransfer has the current main video
    // loaded (or failed to load it), when no node is connected, or after the wait timed out.
    bool mainVideoReady() const;

    // Master: load state for QML and the control event feed. timingWarnings is advisory,
    // independent of failed, waiting and the nodes the current load waits for.
    QJsonObject mainVideoLoadState() const;

    // Node, render thread (postDraw, every frame): the progress of main video load loadId.
    // Sends a packet only when it changed, or after a DataTransfer reconnect.
    void reportMainVideo(int loadId, MpvLayer::LoadProgress progress, bool standby = false,
                         const MpvLayer *video = nullptr);
    MpvLayer::LoadProgress standbyProgress(int id);

    // Master, GUI thread: a seek the master waits for starts. Returns its id, to sync to the
    // nodes with the time. The nodes connected over DataTransfer now are waited for; none when
    // tracked is false (the nodes do not follow the time, e.g. sync off).
    int beginSeek(bool tracked = true);
    // Master: the nodes that have not reported the current seek yet; empty when all have (or
    // none is waited for). A node whose DataTransfer connection drops is not waited for.
    QStringList seekWaiting() const;

    // Node, render thread: the main video shows the time of seek seekId. Returns true once the
    // report for seekId was sent (now or before); false when it could not be sent yet.
    bool reportSeek(int seekId);

    // Master: call before the network is closed.
    void shutdown();

Q_SIGNALS:
    void loadFailuresChanged();
    // Master: mainVideoReady() or the per-node progress of the current load changed.
    void mainVideoLoadChanged();
    // Master: a node reported a seek, or a node waited for disconnected.
    void seekReportsChanged();

private:
    explicit NodeLoaderVerifier(QObject *parent = nullptr);
    ~NodeLoaderVerifier() override = default;

    // Master-side timer tick: drops the failures of nodes that are gone. A connected node is
    // silent while nothing changes, so its failures stay.
    void sweepAndExpire();
    void handleMainLoadPacket(int nodeId, int clientIndex, int loadId, const std::string &state,
                              cplay::sync::VideoTiming timing);
    void handleSeekPacket(int nodeId, int clientIndex, int seekId);
    void updateMainVideoReady(); // master, GUI thread: re-evaluates mainVideoReady()

    const bool m_isMaster;

    mutable std::mutex m_mutex;

    // Master side.
    QHash<int, QVector<NodeLoadFailure>> m_failures; // keyed by cluster node id
    QHash<int, int> m_clientToNode;                  // DataTransfer client index -> node id
    QHash<int, qint64> m_nodeLastSeenMs;             // nodeId -> last packet time (TTL)
    QTimer *m_sweepTimer = nullptr;                  // master-side only

    // Master side: main video load tracking. m_mainLoad and m_mainLoadExpected are guarded by
    // m_mutex (network threads update them); the rest is GUI-thread only.
    struct MainLoadReport {
        int nodeId = -1;
        int loadId = 0;
        MpvLayer::LoadProgress progress = MpvLayer::LoadProgress::Loading;
        cplay::sync::VideoTiming timing;
    };
    QHash<int, MainLoadReport> m_standbyLoad;
    int m_sentStandbyId = 0;
    MpvLayer::LoadProgress m_sentStandbyProgress = MpvLayer::LoadProgress::Loading;
    QHash<int, MainLoadReport> m_mainLoad;           // DataTransfer client index -> last report
    QList<int> m_mainLoadExpected;                   // clients connected when the load began
    int m_mainLoadId = 0;
    cplay::sync::VideoTiming m_masterTiming;
    bool m_mainLoadTracked = false;
    bool m_mainLoadTimedOut = false;
    qint64 m_mainLoadStartMs = 0;
    std::atomic_bool m_mainReady = true;
    QJsonObject m_mainLoadState;

    // Master side: waited-for seeks, guarded by m_mutex.
    QHash<int, int> m_seekDone;                      // DataTransfer client index -> last seek id
    QList<int> m_seekExpected;                       // clients connected when the seek began
    int m_seekId = 0;

    // Node side: what has already been reported to the master, keyed by "path\0layerTitle".
    struct SentState {
        QString path;
        QString title;
        QString type;
        QString error;
    };
    QHash<QString, SentState> m_lastSent;
    bool m_nodeConnected = false;
    int m_nodeConnections = 0; // times the connection came up
    // Node side: the main video progress last sent; reset on reconnect so it is sent again.
    int m_mainSentLoadId = 0;
    MpvLayer::LoadProgress m_mainSentProgress = MpvLayer::LoadProgress::Loading;
    int m_seekSentId = 0; // node side: the last seek reported
    std::mutex m_nodeMutex; // guards m_lastSent, m_mainSent* + m_nodeConnect* (network vs render thread)

    std::chrono::steady_clock::time_point m_lastCollect{};

    std::atomic_int m_packageCounter = 0;
};

#endif // NODELOADERVERIFIER_H
