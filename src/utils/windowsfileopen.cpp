/*
 * SPDX-FileCopyrightText: 2026 Erik Sunden <eriksunden85@gmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "windowsfileopen.h"
#include "windowsfileassociations.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QTimer>

namespace WindowsFileOpen {
namespace {

constexpr ULONG_PTR OpenDocument = 0x43504C59;
constexpr DWORD MaxPathChars = 32768;
constexpr wchar_t LastActive[] = L"org.ctoolbox.cplay.LastActive";

} // namespace

// Also needed before QApplication exists, when Explorer starts us in the document folder.
QString executablePath() {
    wchar_t path[MaxPathChars];
    const DWORD size = GetModuleFileNameW(nullptr, path, MaxPathChars);
    return size < MaxPathChars ? QString::fromWCharArray(path, size) : QString();
}

bool hasLegacyMaster() {
    // Older versions have no OpenDocument receiver. A visible Qt window identifies
    // the player UI even when its title is a media name. Nodes render with GLFW.
    bool found = false;
    EnumWindows([](HWND window, LPARAM result) -> BOOL {
        if (!IsWindowVisible(window) || GetWindow(window, GW_OWNER))
            return TRUE;
        wchar_t name[128];
        const int length = GetClassNameW(window, name, 128);
        const QString cls = QString::fromWCharArray(name, length);
        if (!cls.startsWith(QStringLiteral("Qt")) || !cls.contains(QStringLiteral("QWindow")))
            return TRUE;

        DWORD pid = 0;
        GetWindowThreadProcessId(window, &pid);
        HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
        if (!process)
            return TRUE;
        wchar_t path[MaxPathChars];
        DWORD size = MaxPathChars;
        const bool match = QueryFullProcessImageNameW(process, 0, path, &size) &&
            QString::fromWCharArray(path, size).endsWith(QStringLiteral("\\C-Play.exe"), Qt::CaseInsensitive);
        CloseHandle(process);
        if (match)
            *reinterpret_cast<bool *>(result) = true;
        return !match;
    }, reinterpret_cast<LPARAM>(&found));
    return found;
}

Receiver::~Receiver() {
    close();
}

void Receiver::releaseStartupLock() {
    if (m_startupLock) {
        ReleaseMutex(m_startupLock);
        CloseHandle(m_startupLock);
        m_startupLock = nullptr;
    }
}

bool Receiver::acquireStartupLock(DWORD timeout) {
    if (m_startupLock)
        return true;
    HANDLE lock = CreateMutexW(nullptr, FALSE, m_name.c_str());
    if (!lock)
        return false;
    const DWORD wait = WaitForSingleObject(lock, timeout);
    if (wait != WAIT_OBJECT_0 && wait != WAIT_ABANDONED) {
        CloseHandle(lock);
        return false;
    }
    m_startupLock = lock;
    return true;
}

void Receiver::beginMasterStartup() {
    // An ordinary launch can also be the first master. Let Explorer wait for
    // its UI, without ever making an explicit cluster launch wait for a peer.
    acquireStartupLock(0);
}

void Receiver::markActive() {
    if (m_window) {
        LARGE_INTEGER now;
        QueryPerformanceCounter(&now);
        SetPropW(m_window, LastActive, reinterpret_cast<HANDLE>(now.QuadPart));
    }
}

HWND Receiver::currentMaster() const {
    // Explorer has foreground focus by the time we run. Compare the masters'
    // last activation times, which share the same clock across processes.
    // Keep receivers from versions without the property eligible too.
    HWND best = nullptr;
    ULONG_PTR latest = 0;
    HWND window = nullptr;
    while ((window = FindWindowExW(HWND_MESSAGE, window, m_name.c_str(), nullptr))) {
        const auto active = reinterpret_cast<ULONG_PTR>(GetPropW(window, LastActive));
        if (!best || active > latest) {
            best = window;
            latest = active;
        }
    }
    return best;
}

Result Receiver::forward(const QString &absolutePath) {
    HWND target = currentMaster();
    if (!target) {
        // Several Explorer processes can start before the first UI appears.
        // Recheck after waiting and hold the lock through listen() on cold start.
        if (!acquireStartupLock(30000))
            return Result::Failed;
        target = currentMaster();
        if (!target)
            return Result::Start;
    }
    releaseStartupLock();

    DWORD pid = 0;
    GetWindowThreadProcessId(target, &pid);
    AllowSetForegroundWindow(pid);
    COPYDATASTRUCT data{OpenDocument, static_cast<DWORD>(absolutePath.size() * sizeof(wchar_t)),
                        const_cast<ushort *>(absolutePath.utf16())};
    DWORD_PTR accepted = 0;
    const auto sent = SendMessageTimeoutW(target, WM_COPYDATA, 0, reinterpret_cast<LPARAM>(&data),
                                          SMTO_ABORTIFHUNG | SMTO_BLOCK, 5000, &accepted);
    return sent && accepted ? Result::Forwarded : Result::Failed;
}

bool Receiver::listen(std::function<void(const QString &)> open) {
    // A message-only window belongs to this desktop and runs on the GUI thread.
    WNDCLASSW cls{};
    cls.hInstance = GetModuleHandleW(nullptr);
    cls.lpszClassName = m_name.c_str();
    cls.lpfnWndProc = windowProc;
    if (RegisterClassW(&cls) || GetLastError() == ERROR_CLASS_ALREADY_EXISTS) {
        m_open = std::move(open);
        m_window = CreateWindowExW(0, m_name.c_str(), L"", 0, 0, 0, 0, 0, HWND_MESSAGE,
                                   nullptr, cls.hInstance, nullptr);
        if (m_window) {
            SetWindowLongPtrW(m_window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
            // Explorer starts the forwarding copy unelevated. Without this, UIPI drops its
            // WM_COPYDATA to a master that runs as administrator. windowProc checks the path.
            ChangeWindowMessageFilterEx(m_window, WM_COPYDATA, MSGFLT_ALLOW, nullptr);
        }
    }
    releaseStartupLock();
    return m_window != nullptr;
}

void Receiver::close() {
    if (m_window) {
        RemovePropW(m_window, LastActive);
        DestroyWindow(m_window);
        m_window = nullptr;
    }
    releaseStartupLock();
}

LRESULT CALLBACK Receiver::windowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message != WM_COPYDATA)
        return DefWindowProcW(window, message, wParam, lParam);

    const auto self = reinterpret_cast<Receiver *>(GetWindowLongPtrW(window, GWLP_USERDATA));
    const auto data = reinterpret_cast<const COPYDATASTRUCT *>(lParam);
    if (!self || !data || data->dwData != OpenDocument || !data->lpData || !data->cbData ||
        data->cbData > MaxPathChars * sizeof(wchar_t) || data->cbData % sizeof(wchar_t))
        return FALSE;
    const QString path = QString::fromWCharArray(static_cast<const wchar_t *>(data->lpData),
                                                data->cbData / sizeof(wchar_t));
    if (path.contains(QChar::Null) || !QDir::isAbsolutePath(path) || !supports(path) || !QFileInfo(path).isFile())
        return FALSE;

    // Acknowledge the copied path immediately. Loading a show can take time and
    // must not run reentrantly inside the sender's synchronous Windows message.
    QTimer::singleShot(0, QCoreApplication::instance(), [open = self->m_open, path] { open(path); });
    return TRUE;
}

} // namespace WindowsFileOpen
