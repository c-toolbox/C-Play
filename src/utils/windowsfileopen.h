/*
 * SPDX-FileCopyrightText: 2026 Erik Sunden <eriksunden85@gmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <QString>
#include <functional>
#include <qt_windows.h>
#include <string>

namespace WindowsFileOpen {

QString executablePath();
bool hasLegacyMaster();

// Only a standalone document launch is redirected. A normal launch (including a
// cluster master) can receive documents, and a render node never listens.
enum class Result { Start, Forwarded, Failed };

class Receiver {
public:
    explicit Receiver(const wchar_t *name = L"org.ctoolbox.cplay.OpenDocument") : m_name(name) {}
    ~Receiver();
    Q_DISABLE_COPY(Receiver)

    Result forward(const QString &absolutePath);
    void beginMasterStartup();
    bool listen(std::function<void(const QString &)> open);
    void markActive();
    void close();

private:
    HWND currentMaster() const;
    bool acquireStartupLock(DWORD timeout);
    void releaseStartupLock();
    static LRESULT CALLBACK windowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam);

    const std::wstring m_name;
    HANDLE m_startupLock = nullptr;
    HWND m_window = nullptr;
    std::function<void(const QString &)> m_open;
};

} // namespace WindowsFileOpen
