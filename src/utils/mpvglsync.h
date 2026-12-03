/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef MPVGLSYNC_H
#define MPVGLSYNC_H

#include <deque>
#include <render_gl.h>

// Some libmpv versions' OpenGL backend creates one GLsync ("vsync fence") at the end of every
// rendered frame (ra_gl_ctx_submit_frame) but only deletes them in ra_gl_ctx_swap_buffers, which
// the render API never calls. Every mpv_render_context_render() therefore leaks one sync object.
// On most drivers that is a little memory per frame; on Mesa d3d12 (WSL) each sync object also
// holds an eventfd, so the process runs into thousands of open files and Mesa eventually
// crashes in a frame swap when creating a fence fails.
//
// Affected: mpv after 0.36 up to 0.41 (client API 2.2 - 2.5). mpv 0.35/0.36 (API <= 2.1) skip the
// fence for libmpv (external_swapchain), and mpv 0.42+ (API >= 2.6) only create it when there is
// a swap_buffers callback. For unaffected versions nothing is wrapped: mpv gets the caller's own
// GL lookup and the scopes below cost one branch.
//
// Usage: fill mpv_opengl_init_params with initParams(), put a RenderScope around each
// mpv_render_context_render() and a FreeScope around mpv_render_context_free(). The last sync
// object mpv creates inside a render call is its vsync fence; the newest few are kept and older
// ones deleted. Sync objects mpv deletes itself are dropped from the tracking.
namespace MpvGlSync {

using GetProcAddressFn = void *(*)(void *ctx, const char *name);

// True when the loaded libmpv leaks its vsync fences (checked at runtime, once).
bool isNeeded();

// Must outlive mpv_render_context_create(); mpv resolves its GL functions during that call.
struct InitContext {
    GetProcAddressFn getProcAddress = nullptr;
    void *ctx = nullptr;
};

class FenceTracker {
public:
    bool enabled() const { return m_enabled; }

    // Deletes the remaining vsync fences; needs the render context's GL context current.
    void deleteAll();

private:
    friend mpv_opengl_init_params initParams(FenceTracker &tracker, InitContext &init);
    friend class RenderScope;
    friend class FreeScope;
    friend void trackDeletedSync(void *sync);
    bool m_enabled = false;
    std::deque<void *> m_fences;
};

// The init params for mpv_render_context_create(). If the loaded libmpv leaks its vsync fences,
// mpv gets a wrapped GL lookup (with `init` as its context) and the tracker is enabled;
// otherwise mpv gets init.getProcAddress / init.ctx unchanged and the tracker stays disabled.
mpv_opengl_init_params initParams(FenceTracker &tracker, InitContext &init);

// Internal: called by the glDeleteSync wrapper.
void trackDeletedSync(void *sync);

// While alive, sync objects created and deleted by mpv on this thread are tracked.
class RenderScope {
public:
    explicit RenderScope(FenceTracker &tracker)
        : m_tracker(tracker), m_active(tracker.m_enabled) {
        if (m_active)
            begin();
    }
    ~RenderScope() {
        if (m_active)
            end();
    }
    RenderScope(const RenderScope &) = delete;
    RenderScope &operator=(const RenderScope &) = delete;

private:
    void begin();
    void end();

    FenceTracker &m_tracker;
    const bool m_active;
    FenceTracker *m_previousTracker = nullptr;
    void *m_previousLast = nullptr;
};

// Around mpv_render_context_free(): sync objects mpv deletes there are untracked, the rest
// are deleted when the scope ends.
class FreeScope {
public:
    explicit FreeScope(FenceTracker &tracker)
        : m_tracker(tracker), m_active(tracker.m_enabled) {
        if (m_active)
            begin();
    }
    ~FreeScope() {
        if (m_active)
            end();
    }
    FreeScope(const FreeScope &) = delete;
    FreeScope &operator=(const FreeScope &) = delete;

private:
    void begin();
    void end();

    FenceTracker &m_tracker;
    const bool m_active;
    FenceTracker *m_previousTracker = nullptr;
};

} // namespace MpvGlSync

#endif // MPVGLSYNC_H
