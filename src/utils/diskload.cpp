/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "diskload.h"

#ifdef Q_OS_WIN

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <pdh.h>
#include <pdhmsg.h>
// The DFS parts of the LAN Manager API only: <lm.h> also pulls in lmerrlog.h, whose HLOG
// clashes with pdh.h's.
#include <lmcons.h>
#include <lmapibuf.h>
#include <lmdfs.h>
#include <lmerr.h>
#include <winnetwk.h>

#include <algorithm>
#include <cstddef>
#include <cwctype>
#include <iterator>
#include <vector>

namespace {

std::wstring lowerNoLeadingSlashes(const std::wstring &s) {
    // SMB instances are "\\server\share"; compare them without the leading backslashes
    // and without case, as share names are not case sensitive.
    size_t start = 0;
    while (start < s.size() && s[start] == L'\\')
        ++start;
    std::wstring out = s.substr(start);
    std::transform(out.begin(), out.end(), out.begin(),
                   [](wchar_t c) { return static_cast<wchar_t>(towlower(c)); });
    return out;
}

void stripTrailingSlashes(std::wstring &s) {
    while (s.size() > 1 && s.back() == L'\\')
        s.pop_back();
}

// "server\share[\folder...]" -> "share" (input lower-cased without leading backslashes).
std::wstring shareOf(const std::wstring &s) {
    const size_t slash = s.find(L'\\');
    if (slash == std::wstring::npos)
        return {};
    const size_t end = s.find(L'\\', slash + 1);
    return s.substr(slash + 1, end == std::wstring::npos ? std::wstring::npos : end - slash - 1);
}

// Reads one instance of a wildcard counter. False when the counter or instance is missing
// or has no valid value (e.g. the first collection of a rate counter).
//
// matchShare (SMB): DFS namespaces list the server the share resolved to, e.g. the path
// \\company.com\data is the instance \fs02.company.com\data. Without an exact match, the
// one instance with the same share name is used (none when several have it).
bool readInstance(void *counter, const std::wstring &instance, double &out, bool matchShare = false) {
    if (!counter || instance.empty())
        return false;
    const auto handle = static_cast<PDH_HCOUNTER>(counter);
    const DWORD format = PDH_FMT_DOUBLE | PDH_FMT_NOCAP100;
    DWORD bufSize = 0;
    DWORD itemCount = 0;
    LONG status = PdhGetFormattedCounterArrayW(handle, format, &bufSize, &itemCount, nullptr);
    if ((status != PDH_MORE_DATA && status != ERROR_SUCCESS) || bufSize == 0 || itemCount == 0)
        return false;
    std::vector<std::byte> buffer(bufSize);
    auto *items = reinterpret_cast<PDH_FMT_COUNTERVALUE_ITEM_W *>(buffer.data());
    status = PdhGetFormattedCounterArrayW(handle, format, &bufSize, &itemCount, items);
    if (status != ERROR_SUCCESS)
        return false;

    const std::wstring wanted = lowerNoLeadingSlashes(instance);
    const std::wstring wantedShare = matchShare ? shareOf(wanted) : std::wstring();
    const PDH_FMT_COUNTERVALUE_ITEM_W *found = nullptr;
    const PDH_FMT_COUNTERVALUE_ITEM_W *sameShare = nullptr;
    int sameShareCount = 0;
    for (DWORD i = 0; i < itemCount && !found; ++i) {
        const PDH_FMT_COUNTERVALUE_ITEM_W &item = items[i];
        if (!item.szName)
            continue;
        const std::wstring name = lowerNoLeadingSlashes(item.szName);
        if (name == wanted) {
            found = &item;
        } else if (!wantedShare.empty() && shareOf(name) == wantedShare) {
            sameShare = &item;
            ++sameShareCount;
        }
    }
    if (!found && sameShareCount == 1)
        found = sameShare;
    if (!found ||
        (found->FmtValue.CStatus != PDH_CSTATUS_VALID_DATA &&
         found->FmtValue.CStatus != PDH_CSTATUS_NEW_DATA))
        return false;
    out = found->FmtValue.doubleValue;
    return true;
}

// The server and share a DFS path is served from: "\\server\share", or empty when uncPath
// is not in a DFS namespace. SMB Client Shares lists that target, not the namespace path,
// and its share name can differ (\\company.com\home\user -> \\fs03.company.com\staff).
std::wstring dfsTarget(const std::wstring &uncPath) {
    DFS_INFO_3 *info = nullptr;
    if (NetDfsGetClientInfo(const_cast<LPWSTR>(uncPath.c_str()), nullptr, nullptr, 3,
                            reinterpret_cast<LPBYTE *>(&info)) != NERR_Success || !info)
        return {};
    std::wstring target;
    for (DWORD i = 0; i < info->NumberOfStorages; ++i) {
        const DFS_STORAGE_INFO &storage = info->Storage[i];
        if ((storage.State & DFS_STORAGE_STATE_ACTIVE) && storage.ServerName && storage.ShareName) {
            target = std::wstring(L"\\\\") + storage.ServerName + L"\\" + storage.ShareName;
            break;
        }
    }
    NetApiBufferFree(info);
    return target;
}

} // namespace

DiskReadProbe::DiskReadProbe() = default;

// An SMB share: the instance is the DFS target when the path is in a DFS namespace.
void DiskReadProbe::setShareTarget(Target &t, const std::wstring &share, const std::wstring &uncFile,
                                   const QString &driveLetter) {
    const std::wstring dfs = dfsTarget(uncFile);
    t.instance = dfs.empty() ? share : dfs;
    QString shown = QString::fromStdWString(share);
    if (!dfs.empty())
        shown += QStringLiteral(" via ") + QString::fromStdWString(dfs);
    t.display = driveLetter.isEmpty() ? shown : QStringLiteral("%1 (%2)").arg(driveLetter, shown);
    t.network = true;
    t.valid = true;
}

DiskReadProbe::~DiskReadProbe() {
    if (m_query)
        PdhCloseQuery(static_cast<PDH_HQUERY>(m_query));
}

DiskReadProbe::Target DiskReadProbe::resolve(const QString &filePath) {
    Target t;
    if (filePath.isEmpty() || filePath.contains(QStringLiteral("://")))
        return t; // nothing loaded, or a stream / URL: no disk

    std::wstring path = filePath.toStdWString();
    std::replace(path.begin(), path.end(), L'/', L'\\');
    // Extended-length prefixes: "\\?\UNC\server\share\..." and "\\?\D:\...".
    if (path.rfind(L"\\\\?\\UNC\\", 0) == 0)
        path = L"\\\\" + path.substr(8);
    else if (path.rfind(L"\\\\?\\", 0) == 0)
        path = path.substr(4);

    std::vector<wchar_t> full(32768);
    if (GetFullPathNameW(path.c_str(), static_cast<DWORD>(full.size()), full.data(), nullptr) == 0)
        return t;
    std::vector<wchar_t> volumeBuf(32768);
    if (!GetVolumePathNameW(full.data(), volumeBuf.data(), static_cast<DWORD>(volumeBuf.size())))
        return t;
    std::wstring volume(volumeBuf.data());
    stripTrailingSlashes(volume);

    if (volume.rfind(L"\\\\", 0) == 0) {
        // UNC path: "\\server\share" is the SMB Client Shares instance.
        setShareTarget(t, volume, full.data(), QString());
        return t;
    }

    if (volume.size() == 2 && volume[1] == L':') {
        if (GetDriveTypeW((volume + L"\\").c_str()) == DRIVE_REMOTE) {
            // Mapped network drive: the share behind the letter.
            wchar_t remote[1024];
            DWORD len = static_cast<DWORD>(std::size(remote));
            if (WNetGetConnectionW(volume.c_str(), remote, &len) != NO_ERROR)
                return t;
            std::wstring share(remote);
            stripTrailingSlashes(share);
            // The file's UNC path: the share, then the path after "Z:".
            const std::wstring uncFile = share + std::wstring(full.data()).substr(2);
            setShareTarget(t, share, uncFile, QString::fromStdWString(volume));
            return t;
        }
        t.instance = volume; // LogicalDisk instance "D:"
        t.display = QString::fromStdWString(volume);
        t.valid = true;
        return t;
    }

    // A volume mounted in a folder: LogicalDisk names it after its device,
    // "HarddiskVolumeN". "\\?\Volume{guid}\" -> QueryDosDevice("Volume{guid}") ->
    // "\Device\HarddiskVolumeN".
    wchar_t guid[64];
    if (!GetVolumeNameForVolumeMountPointW((volume + L"\\").c_str(), guid, static_cast<DWORD>(std::size(guid))))
        return t;
    std::wstring name(guid);
    if (name.rfind(L"\\\\?\\", 0) == 0)
        name = name.substr(4);
    stripTrailingSlashes(name);
    wchar_t device[MAX_PATH];
    if (QueryDosDeviceW(name.c_str(), device, static_cast<DWORD>(std::size(device))) == 0)
        return t;
    const std::wstring dev(device);
    const size_t slash = dev.find_last_of(L'\\');
    t.instance = slash == std::wstring::npos ? dev : dev.substr(slash + 1);
    t.display = QString::fromStdWString(volume);
    t.valid = !t.instance.empty();
    return t;
}

DiskReadSample DiskReadProbe::sample(const QString &filePath) {
    if (filePath != m_lastPath) {
        m_lastPath = filePath;
        m_target = resolve(filePath);
    }

    DiskReadSample result;
    if (m_target.valid) {
        result.volume = m_target.display;
        result.network = m_target.network;
    }
    if (m_failed)
        return result;

    // Created lazily: building the query enumerates all counter instances. Each counter is
    // optional (e.g. "SMB Client Shares" is missing without the SMB client), and all are
    // collected on every call, whichever volume the current file is on, so the rates are
    // primed for any volume.
    if (!m_query) {
        PDH_HQUERY query = nullptr;
        if (PdhOpenQueryW(nullptr, 0, &query) != ERROR_SUCCESS || !query) {
            m_failed = true;
            return result;
        }
        const auto add = [query](const wchar_t *path) -> void * {
            PDH_HCOUNTER counter = nullptr;
            return PdhAddEnglishCounterW(query, path, 0, &counter) == ERROR_SUCCESS ? counter : nullptr;
        };
        m_diskRead = add(L"\\LogicalDisk(*)\\Disk Read Bytes/sec");
        m_diskIdle = add(L"\\LogicalDisk(*)\\% Idle Time");
        m_diskLatency = add(L"\\LogicalDisk(*)\\Avg. Disk sec/Read");
        m_smbRead = add(L"\\SMB Client Shares(*)\\Read Bytes/sec");
        m_smbLatency = add(L"\\SMB Client Shares(*)\\Avg. sec/Read");
        if (!m_diskRead && !m_smbRead) {
            PdhCloseQuery(query);
            m_failed = true;
            return result;
        }
        m_query = query;
    }

    if (PdhCollectQueryData(static_cast<PDH_HQUERY>(m_query)) != ERROR_SUCCESS)
        return result;
    if (!m_primed) {
        m_primed = true; // rates need a second collection
        return result;
    }
    if (!m_target.valid)
        return result;

    double value = 0.0;
    if (m_target.network) {
        if (readInstance(m_smbRead, m_target.instance, value, true))
            result.readMBps = (std::max)(0.0, value) / 1.0e6;
        if (readInstance(m_smbLatency, m_target.instance, value, true))
            result.readLatencyMs = (std::max)(0.0, value) * 1000.0;
    } else {
        if (readInstance(m_diskRead, m_target.instance, value))
            result.readMBps = (std::max)(0.0, value) / 1.0e6;
        if (readInstance(m_diskIdle, m_target.instance, value))
            result.busy = std::clamp(100.0 - value, 0.0, 100.0);
        if (readInstance(m_diskLatency, m_target.instance, value))
            result.readLatencyMs = (std::max)(0.0, value) * 1000.0;
    }
    return result;
}

#else // !Q_OS_WIN

DiskReadProbe::DiskReadProbe() = default;
DiskReadProbe::~DiskReadProbe() = default;

DiskReadSample DiskReadProbe::sample(const QString &) {
    return {};
}

#endif // Q_OS_WIN
