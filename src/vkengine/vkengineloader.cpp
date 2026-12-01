/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "vkengineloader.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <sgct/log.h>

#include <algorithm>
#include <filesystem>
#include <format>
#include <mutex>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace cplay::vkengine {

namespace {

std::once_flag g_loadOnce;
Api g_api;
bool g_loaded = false;
Config g_config;
std::string g_reason = "not loaded";

std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

void CPVK_CALL engineLog(void *, int level, const char *message) {
    const std::string text = std::format("[vkengine] {}", message);
    switch (level) {
    case CPVK_LOG_ERROR:
        sgct::Log::Error(text);
        break;
    case CPVK_LOG_WARNING:
        sgct::Log::Warning(text);
        break;
    case CPVK_LOG_INFO:
        sgct::Log::Info(text);
        break;
    default:
        sgct::Log::Debug(text);
        break;
    }
}

void readConfig() {
    QFile file(QStringLiteral("./data/vulkan-engine-conf.json"));
    if (!file.open(QIODevice::ReadOnly)) {
        sgct::Log::Info("Vulkan engine: no data/vulkan-engine-conf.json, using defaults");
        return;
    }
    const QJsonObject o = QJsonDocument::fromJson(file.readAll()).object();
    Config &c = g_config;
    auto str = [&](const char *key, std::string &value) {
        if (o.contains(QLatin1String(key)))
            value = o.value(QLatin1String(key)).toString().toStdString();
    };
    auto list = [&](const char *key, std::vector<std::string> &values) {
        if (!o.contains(QLatin1String(key)))
            return;
        values.clear();
        for (const QJsonValue &v : o.value(QLatin1String(key)).toArray())
            values.push_back(lower(v.toString().toStdString()));
    };
    if (o.contains(QStringLiteral("enabled")))
        c.enabled = o.value(QStringLiteral("enabled")).toBool(true);
    str("routing", c.routing);
    c.routing = lower(c.routing);
    list("codecs", c.codecs);
    list("extensions", c.extensions);
    for (std::string &e : c.extensions) {
        if (!e.empty() && e.front() == '.')
            e.erase(0, 1);
    }
    if (o.contains(QStringLiteral("fallback_to_mpv")))
        c.fallbackToMpv = o.value(QStringLiteral("fallback_to_mpv")).toBool(true);
    str("vulkan_device", c.vulkanDevice);
    if (o.contains(QStringLiteral("hw_decode")))
        c.hwDecode = o.value(QStringLiteral("hw_decode")).toBool(true);
    if (o.contains(QStringLiteral("gpu_interop")))
        c.gpuInterop = o.value(QStringLiteral("gpu_interop")).toBool(true);
    if (o.contains(QStringLiteral("embedded_audio")))
        c.embeddedAudio = o.value(QStringLiteral("embedded_audio")).toBool(false);
    std::string format = "auto";
    str("pixel_format", format);
    format = lower(format);
    c.pixelFormat = format == "rgba8" ? CPVK_FMT_RGBA8
                    : format == "rgba16" ? CPVK_FMT_RGBA16
                    : format == "rgbaf16" ? CPVK_FMT_RGBAF16
                    : format == "rgb10a2" ? CPVK_FMT_RGB10A2
                                          : CPVK_FMT_AUTO;
    c.maxWidth = std::max(0, o.value(QStringLiteral("max_width")).toInt(0));
    c.maxHeight = std::max(0, o.value(QStringLiteral("max_height")).toInt(0));
    str("libplacebo_options", c.placeboOptions);
    str("pre_filters", c.preFilters);
    c.queueFrames = std::clamp(o.value(QStringLiteral("queue_frames")).toInt(4), 2, 16);
    c.readAheadMb = std::clamp(o.value(QStringLiteral("read_ahead_mb")).toInt(c.readAheadMb), 0, 16384);
    str("shader_cache", c.shaderCache);
    std::string level = "info";
    str("log_level", level);
    level = lower(level);
    c.logLevel = level == "error" ? CPVK_LOG_ERROR
                 : level == "warning" ? CPVK_LOG_WARNING
                 : level == "debug" ? CPVK_LOG_DEBUG
                                    : CPVK_LOG_INFO;
    c.syncDriftThreshold = o.value(QStringLiteral("sync_drift_threshold")).toDouble(c.syncDriftThreshold);
    c.syncSeekThreshold = o.value(QStringLiteral("sync_seek_threshold")).toDouble(c.syncSeekThreshold);
    c.stallTimeout = std::max(0.0, o.value(QStringLiteral("stall_timeout")).toDouble(c.stallTimeout));
}

void load() {
    readConfig();
    if (!g_config.enabled || g_config.routing == "off") {
        g_reason = "disabled in data/vulkan-engine-conf.json";
        sgct::Log::Info("Vulkan engine: disabled in configuration, all videos play on mpv");
        return;
    }
#ifdef _WIN32
    wchar_t exePath[MAX_PATH] = {0};
    GetModuleFileNameW(nullptr, exePath, MAX_PATH);
    const std::filesystem::path dll = std::filesystem::path(exePath).parent_path() / L"vkengine" / L"cplay_vkengine.dll";
    // The engine's FFmpeg DLLs are resolved from its own folder first.
    HMODULE module = LoadLibraryExW(dll.c_str(), nullptr,
                                    LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
    if (!module) {
        g_reason = std::format("could not load {} (error {})", dll.string(), GetLastError());
        sgct::Log::Warning(std::format("Vulkan engine unavailable: {}", g_reason));
        return;
    }
    bool ok = true;
    auto resolve = [&](auto &fn, const char *name) {
        fn = reinterpret_cast<std::remove_reference_t<decltype(fn)>>(reinterpret_cast<void *>(GetProcAddress(module, name)));
        ok = ok && fn != nullptr;
    };
    Api a;
    resolve(a.abi_version, "cpvk_abi_version");
    resolve(a.version_string, "cpvk_version_string");
    resolve(a.set_log_callback, "cpvk_set_log_callback");
    resolve(a.probe, "cpvk_probe");
    resolve(a.create, "cpvk_create");
    resolve(a.destroy, "cpvk_destroy");
    resolve(a.open, "cpvk_open");
    resolve(a.close, "cpvk_close");
    resolve(a.set_output_buffers, "cpvk_set_output_buffers");
    resolve(a.set_paused, "cpvk_set_paused");
    resolve(a.seek, "cpvk_seek");
    resolve(a.adjust_clock, "cpvk_adjust_clock");
    resolve(a.set_speed, "cpvk_set_speed");
    resolve(a.set_eof_mode, "cpvk_set_eof_mode");
    resolve(a.set_loop_range, "cpvk_set_loop_range");
    resolve(a.acquire_frame, "cpvk_acquire_frame");
    resolve(a.release_frame, "cpvk_release_frame");
    resolve(a.get_status, "cpvk_get_status");
    resolve(a.get_interop_images, "cpvk_get_interop_images");
    if (!ok || a.abi_version() != CPVK_ABI_VERSION) {
        g_reason = ok ? std::format("ABI version {} (expected {})", a.abi_version(), CPVK_ABI_VERSION)
                      : std::string("missing exports");
        sgct::Log::Error(std::format("Vulkan engine unusable: {}", g_reason));
        // Kept loaded: other threads may hold no references, but unloading buys nothing here.
        return;
    }
    a.set_log_callback(&engineLog, nullptr, g_config.logLevel);
    g_api = a;
    g_loaded = true;
    g_reason.clear();
    sgct::Log::Info(std::format("Vulkan engine loaded: {} (routing: {})", a.version_string(), g_config.routing));
#else
    g_reason = "only available on Windows";
#endif
}

} // namespace

const Api *api() {
    std::call_once(g_loadOnce, load);
    return g_loaded ? &g_api : nullptr;
}

const Config &config() {
    std::call_once(g_loadOnce, load);
    return g_config;
}

std::string unavailableReason() {
    std::call_once(g_loadOnce, load);
    return g_reason;
}

bool shouldUseVulkanEngine(const std::string &path, std::string &codec) {
    codec.clear();
    const Api *a = api();
    if (!a || path.empty())
        return false;
    const Config &c = config();

    std::error_code ec;
    // C-Play's paths are UTF-8.
    const std::filesystem::path p(std::u8string(reinterpret_cast<const char8_t *>(path.data()), path.size()));
    std::string ext = lower(p.extension().string());
    if (!ext.empty() && ext.front() == '.')
        ext.erase(0, 1);
    if (!ext.empty() && std::find(c.extensions.begin(), c.extensions.end(), ext) != c.extensions.end())
        return true;

    // Local files only: network streams stay on mpv (and probing them could stall).
    if (!std::filesystem::is_regular_file(p, ec))
        return false;

    cpvk_media_info info{};
    info.struct_size = sizeof(info);
    if (a->probe(path.c_str(), &info) != 0)
        return false;
    codec = lower(info.codec);
    if (c.routing == "all")
        return info.width > 0;
    return std::find(c.codecs.begin(), c.codecs.end(), codec) != c.codecs.end();
}

cpvk_config playerConfig() {
    const Config &c = config();
    cpvk_config pc{};
    pc.struct_size = sizeof(pc);
    pc.vulkan_device = c.vulkanDevice.c_str();
    pc.hw_decode = c.hwDecode ? 1 : 0;
    pc.pixel_format = c.pixelFormat;
    pc.max_width = c.maxWidth;
    pc.max_height = c.maxHeight;
    pc.placebo_options = c.placeboOptions.c_str();
    pc.pre_filters = c.preFilters.c_str();
    pc.decode_threads = 0;
    pc.queue_frames = c.queueFrames;
    pc.read_ahead_mb = c.readAheadMb > 0 ? c.readAheadMb : -1;
    pc.shader_cache = c.shaderCache.c_str();
    return pc;
}

} // namespace cplay::vkengine
