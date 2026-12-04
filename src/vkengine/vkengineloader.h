/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef VKENGINELOADER_H
#define VKENGINELOADER_H

// Runtime access to the secondary playback engine (cplay_vkengine.dll, Vulkan + libplacebo).
//
// C-Play never links the engine or its FFmpeg: the DLL is loaded on first use from
// <exe dir>/vkengine/, where its own FFmpeg DLLs are resolved first. Without the DLL, or with
// the engine disabled in data/vulkan-engine-conf.json, every video plays on mpv as before.

#include "cplay_vkengine.h"

#include <string>
#include <vector>

namespace cplay::vkengine {

// Function table of the loaded DLL.
struct Api {
    decltype(&cpvk_abi_version) abi_version = nullptr;
    decltype(&cpvk_version_string) version_string = nullptr;
    decltype(&cpvk_set_log_callback) set_log_callback = nullptr;
    decltype(&cpvk_probe) probe = nullptr;
    decltype(&cpvk_create) create = nullptr;
    decltype(&cpvk_destroy) destroy = nullptr;
    decltype(&cpvk_open) open = nullptr;
    decltype(&cpvk_close) close = nullptr;
    decltype(&cpvk_set_output_buffers) set_output_buffers = nullptr;
    decltype(&cpvk_set_paused) set_paused = nullptr;
    decltype(&cpvk_seek) seek = nullptr;
    decltype(&cpvk_adjust_clock) adjust_clock = nullptr;
    decltype(&cpvk_set_speed) set_speed = nullptr;
    decltype(&cpvk_set_eof_mode) set_eof_mode = nullptr;
    decltype(&cpvk_set_loop_range) set_loop_range = nullptr;
    decltype(&cpvk_acquire_frame) acquire_frame = nullptr;
    decltype(&cpvk_release_frame) release_frame = nullptr;
    decltype(&cpvk_get_status) get_status = nullptr;
    decltype(&cpvk_get_interop_images) get_interop_images = nullptr;
};

// data/vulkan-engine-conf.json
struct Config {
    bool enabled = true;
    // "codec": files with a listed video codec (or extension) play on the Vulkan engine.
    // "all": every file the engine can open. "off": never (mpv only).
    std::string routing = "codec";
    std::vector<std::string> codecs{"prores", "prores_raw", "apv"};
    std::vector<std::string> extensions;  // lower case, without dot
    bool fallbackToMpv = true;            // engine failed to open/decode: play the file on mpv
    std::string vulkanDevice;
    bool hwDecode = true;
    // Frames stay in video memory: Vulkan images imported by OpenGL (falls back to host memory).
    bool gpuInterop = true;
    // mpv plays the embedded audio of files on the engine (reads the file a second time, with
    // vid=no). Separate audio files and audio from the video folder play regardless.
    bool embeddedAudio = false;
    int pixelFormat = CPVK_FMT_AUTO;
    int maxWidth = 0;
    int maxHeight = 0;
    std::string placeboOptions;
    std::string preFilters;
    int queueFrames = 4;
    int readAheadMb = 256;                // packets read ahead of decoding, 0 = off
    std::string shaderCache;             // relative to the working directory, "" = none
    int logLevel = CPVK_LOG_INFO;
    double syncDriftThreshold = 0.08;     // nodes: clock nudge above this drift (s)
    double syncSeekThreshold = 1.0;       // nodes: seek above this drift (s)
    // Playing, but no new frame for this long (s): seek to restart the engine. 0 = off.
    double stallTimeout = 1.0;
};

// The loaded engine, or nullptr (not installed, wrong ABI, or disabled). Loads the DLL and its
// FFmpeg on first call, which takes a while: call it first off the render thread.
const Api *api();
// Reads data/vulkan-engine-conf.json on first call; does not load the engine.
const Config &config();
// The engine is enabled in the configuration (it may still fail to load).
bool enabled();
// Why api() is null, for logs and the UI.
std::string unavailableReason();

// Which engine should play path. MP4/MOV files are decided by the codec in their headers,
// without loading the engine when they play on mpv; other files are probed by the engine's
// FFmpeg, which also knows codecs the mpv FFmpeg does not (APV). Decisions are kept per file
// (size and modification time). Can block on slow storage and loads the engine when needed:
// call it off the render thread. codec receives the codec name (may be empty).
bool shouldUseVulkanEngine(const std::string &path, std::string &codec);

// cpvk_config from config(); the strings point into config() and stay valid.
cpvk_config playerConfig();

} // namespace cplay::vkengine

#endif // VKENGINELOADER_H
