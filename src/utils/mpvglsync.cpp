/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "mpvglsync.h"

#include <algorithm>
#include <atomic>
#include <cstring>

#if defined(_WIN32) && !defined(_WIN64)
#define MPVGLSYNC_APIENTRY __stdcall
#else
#define MPVGLSYNC_APIENTRY
#endif

namespace MpvGlSync {
namespace {

// The newest vsync fences kept alive, as mpv's default swapchain depth.
constexpr std::size_t kKeptFences = 3;

using FenceSyncFn = void *(MPVGLSYNC_APIENTRY *)(unsigned int condition, unsigned int flags);
using DeleteSyncFn = void(MPVGLSYNC_APIENTRY *)(void *sync);

// Same driver for all contexts of a process, so one set of pointers is enough.
std::atomic<FenceSyncFn> s_fenceSync{nullptr};
std::atomic<DeleteSyncFn> s_deleteSync{nullptr};

thread_local FenceTracker *t_tracker = nullptr;
thread_local void *t_lastCreated = nullptr;

void *MPVGLSYNC_APIENTRY fenceSyncWrapper(unsigned int condition, unsigned int flags) {
    const FenceSyncFn real = s_fenceSync.load(std::memory_order_acquire);
    void *sync = real ? real(condition, flags) : nullptr;
    if (sync && t_tracker)
        t_lastCreated = sync;
    return sync;
}

void MPVGLSYNC_APIENTRY deleteSyncWrapper(void *sync) {
    trackDeletedSync(sync);
    if (const DeleteSyncFn real = s_deleteSync.load(std::memory_order_acquire))
        real(sync);
}

void deleteSync(void *sync) {
    if (const DeleteSyncFn real = s_deleteSync.load(std::memory_order_acquire))
        real(sync);
}

} // namespace

void trackDeletedSync(void *sync) {
    if (!sync)
        return;
    if (t_lastCreated == sync)
        t_lastCreated = nullptr;
    if (FenceTracker *tracker = t_tracker) {
        auto &fences = tracker->m_fences;
        fences.erase(std::remove(fences.begin(), fences.end(), sync), fences.end());
    }
}

void *getProcAddress(void *initContext, const char *name) {
    const auto *init = static_cast<const InitContext *>(initContext);
    if (!init || !init->getProcAddress || !name)
        return nullptr;
    void *real = init->getProcAddress(init->ctx, name);
    if (!real)
        return nullptr;
    if (std::strcmp(name, "glFenceSync") == 0) {
        s_fenceSync.store(reinterpret_cast<FenceSyncFn>(real), std::memory_order_release);
        return reinterpret_cast<void *>(&fenceSyncWrapper);
    }
    if (std::strcmp(name, "glDeleteSync") == 0) {
        s_deleteSync.store(reinterpret_cast<DeleteSyncFn>(real), std::memory_order_release);
        return reinterpret_cast<void *>(&deleteSyncWrapper);
    }
    return real;
}

void FenceTracker::deleteAll() {
    for (void *sync : m_fences)
        deleteSync(sync);
    m_fences.clear();
}

RenderScope::RenderScope(FenceTracker &tracker)
    : m_tracker(tracker),
      m_previousTracker(t_tracker),
      m_previousLast(t_lastCreated) {
    t_tracker = &tracker;
    t_lastCreated = nullptr;
}

RenderScope::~RenderScope() {
    if (t_lastCreated) {
        m_tracker.m_fences.push_back(t_lastCreated);
        while (m_tracker.m_fences.size() > kKeptFences) {
            deleteSync(m_tracker.m_fences.front());
            m_tracker.m_fences.pop_front();
        }
    }
    t_tracker = m_previousTracker;
    t_lastCreated = m_previousLast;
}

FreeScope::FreeScope(FenceTracker &tracker)
    : m_tracker(tracker),
      m_previousTracker(t_tracker) {
    t_tracker = &tracker;
}

FreeScope::~FreeScope() {
    t_tracker = m_previousTracker;
    m_tracker.deleteAll();
}

} // namespace MpvGlSync
