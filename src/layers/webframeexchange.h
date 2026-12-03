/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef WEBFRAMEEXCHANGE_H
#define WEBFRAMEEXCHANGE_H

#include <atomic>
#include <chrono>
#include <cstdint>
#include <mutex>
#include <string>

// Hands rendered web page frames from the WebPageRenderer (GUI thread, its own OpenGL context)
// to the WebLayer (render thread, the shared layer context). Both contexts share objects with
// Qt's global share context, so the textures and fences below are valid in both.
//
// Triple buffered: the renderer writes into a buffer that is neither the newest finished one
// (ready) nor the one the layer copies from (reading). Each finished frame carries a fence the
// layer waits on before copying, and each copy leaves a fence the renderer waits on before it
// draws into that buffer again. GL types are kept opaque so that this header can be included
// both next to Qt's OpenGL headers and next to SGCT's.
struct WebFrameExchange {
    static constexpr int kBuffers = 3;

    std::mutex mutex;

    // Created by the renderer, all of size width x height (RGBA8). Read-only for the layer.
    unsigned int textures[kBuffers] = {0, 0, 0};
    int width = 0;
    int height = 0;

    int ready = -1;     // newest finished buffer, -1 when none
    int reading = -1;   // buffer the layer copies from, -1 when none
    bool fresh = false; // ready holds a frame the layer has not taken yet
    uint64_t frameCounter = 0;

    // GLsync objects, owned by whoever takes them out of the exchange.
    void *readyFence[kBuffers] = {nullptr, nullptr, nullptr};
    void *releaseFence[kBuffers] = {nullptr, nullptr, nullptr};

    // Set (under the mutex) when the renderer deleted its textures: the layer stops reading.
    bool rendererGone = false;

    // Written by the layer each time it wants frames: the renderer pauses after a while
    // without anyone asking (layer hidden, slide not shown).
    std::atomic<int64_t> lastDemandMs{0};

    // Page state for the UI and the log: 0 = loading, 1 = loaded, -1 = failed.
    std::atomic_int loadState{0};
    std::atomic_int loadProgress{0};

    static int64_t nowMs() {
        return std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count();
    }
};

#endif // WEBFRAMEEXCHANGE_H
