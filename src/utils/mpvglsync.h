/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef MPVGLSYNC_H
#define MPVGLSYNC_H

#include <deque>

// libmpv's OpenGL backend creates one GLsync ("vsync fence") at the end of every rendered
// frame (ra_gl_ctx_submit_frame) but only deletes them in ra_gl_ctx_swap_buffers, which the
// render API never calls. Every mpv_render_context_render() therefore leaks one sync object.
// On most drivers that is a little memory per frame; on Mesa d3d12 (WSL) each sync object also
// holds an eventfd, so the process runs into thousands of open files and Mesa eventually
// crashes in a frame swap when creating a fence fails.
//
// Usage: give mpv getProcAddress() (with an InitContext) in mpv_opengl_init_params, put a
// RenderScope around each mpv_render_context_render() and a FreeScope around
// mpv_render_context_free(). The last sync object mpv creates inside a render call is its vsync
// fence; the newest few are kept and older ones deleted. Sync objects mpv deletes itself are
// dropped from the tracking, so builds of mpv that clean up are not affected.
namespace MpvGlSync {

using GetProcAddressFn = void *(*)(void *ctx, const char *name);

// Must outlive mpv_render_context_create(); mpv resolves its GL functions during that call.
struct InitContext {
    GetProcAddressFn getProcAddress = nullptr;
    void *ctx = nullptr;
};

// Pass as mpv_opengl_init_params::get_proc_address with an InitContext as its context.
void *getProcAddress(void *initContext, const char *name);

// Internal: called by the glDeleteSync wrapper.
void trackDeletedSync(void *sync);

class FenceTracker {
public:
    // Deletes the remaining vsync fences; needs the render context's GL context current.
    void deleteAll();

private:
    friend class RenderScope;
    friend class FreeScope;
    friend void trackDeletedSync(void *sync);
    std::deque<void *> m_fences;
};

// While alive, sync objects created and deleted by mpv on this thread are tracked.
class RenderScope {
public:
    explicit RenderScope(FenceTracker &tracker);
    ~RenderScope();
    RenderScope(const RenderScope &) = delete;
    RenderScope &operator=(const RenderScope &) = delete;

private:
    FenceTracker &m_tracker;
    FenceTracker *m_previousTracker;
    void *m_previousLast;
};

// Around mpv_render_context_free(): sync objects mpv deletes there are untracked, the rest
// are deleted when the scope ends.
class FreeScope {
public:
    explicit FreeScope(FenceTracker &tracker);
    ~FreeScope();
    FreeScope(const FreeScope &) = delete;
    FreeScope &operator=(const FreeScope &) = delete;

private:
    FenceTracker &m_tracker;
    FenceTracker *m_previousTracker;
};

} // namespace MpvGlSync

#endif // MPVGLSYNC_H
