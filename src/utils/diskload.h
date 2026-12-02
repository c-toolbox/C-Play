/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef DISKLOAD_H
#define DISKLOAD_H

#include <QString>

#include <string>

// Read activity of the volume one file is on. Numbers are -1.0 when unavailable.
//
// These are volume counters: they include every process reading that disk or share, and
// they count physical reads only. A file served from the Windows file cache (played
// before, or small enough to stay in RAM) reads close to 0 here while playback still
// pulls the full bitrate; compare with the players' own input rate.
struct DiskReadSample {
    // "D:", "Z: (\\server\share)", "\\server\share", "\\dfs\path via \\fs02\share"; empty = none
    QString volume;
    bool network = false;        // SMB share: no busy %
    double readMBps = -1.0;      // MB/s (10^6 bytes)
    double busy = -1.0;          // % of the time the disk was busy (100 - % Idle Time)
    double readLatencyMs = -1.0; // average time per read

    bool valid() const { return readMBps >= 0.0; }
};

// Samples the Windows PDH counters "LogicalDisk" (local volumes) and "SMB Client Shares"
// (network shares, also behind mapped drive letters) for the volume of a file. Like
// GpuLoadProbe, the query is created lazily on the first sample() and rate counters need
// two collections, so the first sample is invalid. All instances are collected every
// time, so switching to a file on another volume reports right away. On non-Windows
// platforms sample() is always invalid.
class DiskReadProbe {
public:
    DiskReadProbe();
    ~DiskReadProbe();

    DiskReadProbe(const DiskReadProbe &) = delete;
    DiskReadProbe(DiskReadProbe &&) = delete;
    DiskReadProbe &operator=(const DiskReadProbe &) = delete;
    DiskReadProbe &operator=(DiskReadProbe &&) = delete;

    // filePath: local, UNC or mapped-drive path (relative paths resolve against the current
    // directory, like mpv does). Empty or a URL: no volume, nothing sampled.
    DiskReadSample sample(const QString &filePath);

private:
#ifdef Q_OS_WIN
    struct Target {
        std::wstring instance; // PDH instance name: "D:", "HarddiskVolume5", "\\server\share"
        QString display;
        bool network = false;
        bool valid = false;
    };
    static Target resolve(const QString &filePath);
    static void setShareTarget(Target &t, const std::wstring &share, const std::wstring &uncFile,
                               const QString &driveLetter);

    void *m_query = nullptr;       // PDH_HQUERY
    void *m_diskRead = nullptr;    // PDH_HCOUNTERs, nullptr when the counter is missing
    void *m_diskIdle = nullptr;
    void *m_diskLatency = nullptr;
    void *m_smbRead = nullptr;
    void *m_smbLatency = nullptr;
    bool m_failed = false;
    bool m_primed = false;

    QString m_lastPath; // cache of resolve(): resolved once per file
    Target m_target;
#endif
};

#endif // DISKLOAD_H
