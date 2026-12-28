/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "utils/gpuplayerslots.h"

#include <sgct/opengl.h>

#include <string_view>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <format>
#include <string>
#else
#include <atomic>
#endif

namespace {

bool rendersOnNvidia() {
    const auto *vendor = reinterpret_cast<const char *>(glGetString(GL_VENDOR));
    return vendor && std::string_view(vendor).find("NVIDIA") != std::string_view::npos;
}

#ifndef _WIN32
// Only the players of this process are counted here.
std::atomic_int playersInProcess = 0;
#endif

} // namespace

bool GpuPlayerSlot::acquire(bool mainVideo) {
    if (m_held || !rendersOnNvidia())
        return true;
    const int limit = mainVideo ? Total : ForLayers;
#ifdef _WIN32
    // A slot is taken while its named object exists. Windows removes the object with the last
    // handle, so the slots of a process that crashed or was ended are free at once.
    // The main video starts from the end, to keep the slots of the layers for them.
    for (int i = 0; i < limit; ++i) {
        const std::wstring name = std::format(L"Global\\C-Play-gpu-player-{}", mainVideo ? limit - 1 - i : i);
        const HANDLE handle = CreateMutexW(nullptr, FALSE, name.c_str());
        if (handle && GetLastError() != ERROR_ALREADY_EXISTS) {
            m_handle = handle;
            m_held = true;
            return true;
        }
        if (handle)
            CloseHandle(handle);
    }
    return false;
#else
    if (playersInProcess.fetch_add(1) >= limit) {
        --playersInProcess;
        return false;
    }
    m_held = true;
    return true;
#endif
}

void GpuPlayerSlot::release() {
    if (!m_held)
        return;
    m_held = false;
#ifdef _WIN32
    CloseHandle(static_cast<HANDLE>(m_handle));
    m_handle = nullptr;
#else
    --playersInProcess;
#endif
}
