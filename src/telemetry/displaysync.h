/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef DISPLAYSYNC_H
#define DISPLAYSYNC_H

#include <QHash>
#include <QString>
#include <QVariantList>
#include <QVariantMap>

#include <condition_variable>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

// Display and GPU sync state of this computer, for the master's "Display and sync" check in
// Log and Measurements (sent with the node telemetry):
//  - the active displays from Windows: resolution, exact refresh rate, monitor and GPU, and
//    which of them the C-Play windows are on,
//  - the GPUs with their driver versions,
//  - NVIDIA Quadro Sync (frame lock / house sync) through NVAPI,
//  - AMD GL-Sync / FirePro S400 (frame lock / genlock) through ADL.
// The vendor libraries come with the drivers and are loaded at runtime; a computer without
// one reports it as unavailable. Windows only: elsewhere the snapshot says so.
//
// The driver queries can take milliseconds, so a worker thread polls them every two seconds
// while the probe is active; snapshot() returns the latest result from any thread.
class DisplaySyncProbe {
public:
    DisplaySyncProbe();
    ~DisplaySyncProbe();

    DisplaySyncProbe(const DisplaySyncProbe &) = delete;
    DisplaySyncProbe &operator=(const DisplaySyncProbe &) = delete;

    // Polls while active (telemetry on); idle otherwise.
    void setActive(bool active);

    // Native handles (HWND) of this process's output windows, to mark the displays they are on.
    void setWindows(const std::vector<void *> &windows);

    // { gpus: [ {name, vendor, driver, driverUser} ],
    //   displays: [ {device, monitor, gpu, width, height, signalWidth, signalHeight, hz,
    //                primary, used, covers, nvSync?, amdGenlock?, amdTimingServer?, amdLocked?} ],
    //   nv: {api, error, boards: [ {boardId, firmware, refreshHz, refreshRaw, source, interval,
    //        houseSync, houseSyncHz, rj45: [..], rj45Ethernet, gpus: [ {name, synced,
    //        stereoSynced, signal} ]} ]},
    //   amd: {api, error, modules: [ {gpu, connector, moduleId, firmware, framelock, source,
    //         sampleRate, ports: [ {type, state, hz, signal} ]} ]},
    //   platform }
    QVariantMap snapshot() const;

private:
    void run();
    QVariantMap collect();

    struct Vendor; // NVAPI/ADL state, worker thread only
    std::unique_ptr<Vendor> m_vendor;

    mutable std::mutex m_mutex;
    std::condition_variable m_cv;
    bool m_active = false;
    bool m_stop = false;
    std::vector<void *> m_windows;
    QVariantMap m_snapshot;
    std::thread m_thread;
};

// Master side: the "Display and sync" check of the cluster.
namespace DisplaySyncCheck {

// One computer as the check sees it.
struct Input {
    int nodeId = -1;       // -1: the master
    QString name;
    bool online = false;
    bool isMaster = false;
    QVariantMap display;   // DisplaySyncProbe::snapshot() + "swap" from the node; empty: none
    // Master: how many consecutive checks this node's frame offset differed (kept by the caller).
    int offsetStreak = 0;
};

// { rows: [ {nodeId, name, isMaster, online, gpu, driver, displays, swap, frame, syncBoard,
//            severity, issues: [ {severity, text} ], tip} ],
//   issues: [ {nodeId, node, severity, text} ], errors, warnings,
//   offsetDiffers: {nodeId: bool} }  severity: "ok", "warn", "error", "info"
QVariantMap evaluate(const QList<Input> &inputs);

} // namespace DisplaySyncCheck

#endif // DISPLAYSYNC_H
