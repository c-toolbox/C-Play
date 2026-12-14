/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "vkengineloader.h"
#include "../utils/utf8path.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <sgct/log.h>

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <mutex>
#include <optional>
#include <unordered_map>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace cplay::vkengine {

namespace {

std::once_flag g_configOnce;
std::once_flag g_loadOnce;
Api g_api;
bool g_loaded = false;
Config g_config;
std::string g_reason = "not loaded";

// Routing decisions per file, valid while its size and modification time stay the same.
struct CachedDecision {
    uintmax_t size = 0;
    std::filesystem::file_time_type modified{};
    bool vulkan = false;
    std::string codec;
};
std::mutex g_decisionMutex;
std::unordered_map<std::string, CachedDecision> g_decisions;
constexpr size_t kMaxCachedDecisions = 4096;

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

bool engineEnabled() {
    return g_config.enabled && g_config.routing != "off";
}

void load() {
    std::call_once(g_configOnce, readConfig);
    if (!engineEnabled()) {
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
        g_reason = std::format("could not load {} (error {})", pathToUtf8(dll), GetLastError());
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

// --- MP4/MOV header check -----------------------------------------------------------------
// The codec of an MP4/MOV video track is the type of the first sample entry in its stsd box.
// Only the box headers on the way there are read (moov > trak > mdia > hdlr, minf > stbl >
// stsd): a few small reads, where FFmpeg parses the whole moov box with its sample tables.

constexpr uint32_t fourcc(const char (&s)[5]) {
    return (static_cast<uint32_t>(static_cast<unsigned char>(s[0])) << 24)
           | (static_cast<uint32_t>(static_cast<unsigned char>(s[1])) << 16)
           | (static_cast<uint32_t>(static_cast<unsigned char>(s[2])) << 8)
           | static_cast<uint32_t>(static_cast<unsigned char>(s[3]));
}

uint32_t be32(const unsigned char *p) {
    return (static_cast<uint32_t>(p[0]) << 24) | (static_cast<uint32_t>(p[1]) << 16)
           | (static_cast<uint32_t>(p[2]) << 8) | static_cast<uint32_t>(p[3]);
}

uint64_t be64(const unsigned char *p) {
    return (static_cast<uint64_t>(be32(p)) << 32) | be32(p + 4);
}

class BoxReader {
public:
    explicit BoxReader(const std::filesystem::path &path, uint64_t size)
        : m_file(path, std::ios::binary), m_size(size) {}
    bool ok() const { return m_file.is_open(); }
    uint64_t size() const { return m_size; }
    bool readAt(uint64_t pos, unsigned char *dst, size_t count) {
        if (pos > m_size || count > m_size - pos)
            return false;
        m_file.clear();
        m_file.seekg(static_cast<std::streamoff>(pos));
        m_file.read(reinterpret_cast<char *>(dst), static_cast<std::streamsize>(count));
        return m_file.gcount() == static_cast<std::streamsize>(count);
    }

private:
    std::ifstream m_file;
    uint64_t m_size;
};

struct Box {
    uint32_t type = 0;
    uint64_t payload = 0; // first byte after the header
    uint64_t end = 0;     // first byte after the box
};

// The box starting at pos, which must end by limit.
bool readBox(BoxReader &r, uint64_t pos, uint64_t limit, Box &box) {
    if (pos >= limit || limit - pos < 8)
        return false;
    unsigned char h[16];
    if (!r.readAt(pos, h, 8))
        return false;
    uint64_t size = be32(h);
    uint64_t header = 8;
    if (size == 1) {
        if (limit - pos < 16 || !r.readAt(pos + 8, h + 8, 8))
            return false;
        size = be64(h + 8);
        header = 16;
    } else if (size == 0) {
        size = limit - pos; // to the end of the parent (or file)
    }
    if (size < header || size > limit - pos)
        return false;
    box.type = be32(h + 4);
    box.payload = pos + header;
    box.end = pos + size;
    return true;
}

// The first child box of this type in [begin, end), looking at no more than maxBoxes.
bool findChild(BoxReader &r, uint64_t begin, uint64_t end, uint32_t type, Box &found, int maxBoxes = 64) {
    Box box;
    for (int i = 0; i < maxBoxes && readBox(r, begin, end, box); ++i) {
        if (box.type == type) {
            found = box;
            return true;
        }
        begin = box.end;
    }
    return false;
}

// FFmpeg's codec name for a sample entry type, "" for types not mapped here.
std::string codecForSampleEntry(uint32_t type) {
    switch (type) {
    case fourcc("apch"): case fourcc("apcn"): case fourcc("apcs"):
    case fourcc("apco"): case fourcc("ap4h"): case fourcc("ap4x"):
        return "prores";
    case fourcc("aprn"): case fourcc("aprh"):
        return "prores_raw";
    case fourcc("apv1"):
        return "apv";
    case fourcc("avc1"): case fourcc("avc3"): case fourcc("dva1"): case fourcc("dvav"):
        return "h264";
    case fourcc("hvc1"): case fourcc("hev1"): case fourcc("dvh1"): case fourcc("dvhe"):
        return "hevc";
    case fourcc("av01"): case fourcc("dav1"):
        return "av1";
    case fourcc("vp09"):
        return "vp9";
    case fourcc("vp08"):
        return "vp8";
    case fourcc("mp4v"):
        return "mpeg4";
    default:
        return {};
    }
}

// The video codec of an MP4/MOV file from its headers: "" when it has no video track, nullopt
// when the headers do not tell for certain (another container, video tracks of different
// codecs, an unmapped codec, a compressed or malformed header).
std::optional<std::string> headerVideoCodec(const std::filesystem::path &path, uint64_t fileSize) {
    BoxReader r(path, fileSize);
    if (!r.ok())
        return {};

    // An MP4/MOV file starts with one of these boxes; anything else is another container.
    Box top;
    if (!readBox(r, 0, r.size(), top))
        return {};
    switch (top.type) {
    case fourcc("ftyp"): case fourcc("moov"): case fourcc("mdat"): case fourcc("free"):
    case fourcc("skip"): case fourcc("wide"): case fourcc("pnot"): case fourcc("uuid"):
        break;
    default:
        return {};
    }
    // moov is usually first or right after mdat; fragmented files have it before the fragments.
    Box moov;
    if (!findChild(r, 0, r.size(), fourcc("moov"), moov, 16))
        return {};

    std::string codec;
    Box trak;
    uint64_t pos = moov.payload;
    for (int i = 0; i < 256 && readBox(r, pos, moov.end, trak); ++i) {
        pos = trak.end;
        if (trak.type == fourcc("cmov"))
            return {}; // compressed movie header (old QuickTime): FFmpeg reads it
        if (trak.type != fourcc("trak"))
            continue;
        Box mdia, hdlr, minf, stbl, stsd;
        if (!findChild(r, trak.payload, trak.end, fourcc("mdia"), mdia)
            || !findChild(r, mdia.payload, mdia.end, fourcc("hdlr"), hdlr))
            continue;
        // hdlr: version/flags, pre_defined (QuickTime: component type), handler type.
        unsigned char h[12];
        if (hdlr.end - hdlr.payload < sizeof(h) || !r.readAt(hdlr.payload, h, sizeof(h)))
            return {};
        if (be32(h + 8) != fourcc("vide"))
            continue; // audio, timecode, subtitles, ...
        if (!findChild(r, mdia.payload, mdia.end, fourcc("minf"), minf)
            || !findChild(r, minf.payload, minf.end, fourcc("stbl"), stbl)
            || !findChild(r, stbl.payload, stbl.end, fourcc("stsd"), stsd))
            return {};
        // stsd: version/flags, entry count, then the first sample entry (size, type).
        unsigned char s[16];
        if (stsd.end - stsd.payload < sizeof(s) || !r.readAt(stsd.payload, s, sizeof(s)) || be32(s + 4) == 0)
            return {};
        const std::string trackCodec = codecForSampleEntry(be32(s + 12));
        if (trackCodec.empty() || (!codec.empty() && trackCodec != codec))
            return {}; // unmapped, or video tracks of different codecs: FFmpeg picks the best
        codec = trackCodec;
    }
    if (codec.empty() && pos != moov.end)
        return {}; // stopped early: a malformed box, or too many
    return codec;
}

bool headerCheckable(const std::string &ext) {
    static const char *const kExtensions[] = {"mov", "qt", "mp4", "m4v", "3gp", "3g2"};
    return std::any_of(std::begin(kExtensions), std::end(kExtensions), [&](const char *e) { return ext == e; });
}

} // namespace

const Api *api() {
    std::call_once(g_loadOnce, load);
    return g_loaded ? &g_api : nullptr;
}

const Config &config() {
    std::call_once(g_configOnce, readConfig);
    return g_config;
}

bool enabled() {
    config();
    return engineEnabled();
}

std::string unavailableReason() {
    std::call_once(g_loadOnce, load);
    return g_reason;
}

bool shouldUseVulkanEngine(const std::string &path, std::string &codec) {
    codec.clear();
    if (path.empty() || !enabled())
        return false;
    const Config &c = config();

    std::error_code ec;
    // C-Play's paths are UTF-8.
    const std::filesystem::path p(std::u8string(reinterpret_cast<const char8_t *>(path.data()), path.size()));
    std::string ext = lower(pathToUtf8(p.extension()));
    if (!ext.empty() && ext.front() == '.')
        ext.erase(0, 1);
    if (!ext.empty() && std::find(c.extensions.begin(), c.extensions.end(), ext) != c.extensions.end())
        return api() != nullptr;

    // Local files only: network streams stay on mpv (and probing them could stall).
    if (!std::filesystem::is_regular_file(p, ec))
        return false;
    const uintmax_t size = std::filesystem::file_size(p, ec);
    if (ec)
        return false;
    const std::filesystem::file_time_type modified = std::filesystem::last_write_time(p, ec);
    if (ec)
        return false;

    {
        std::lock_guard<std::mutex> lock(g_decisionMutex);
        const auto it = g_decisions.find(path);
        if (it != g_decisions.end() && it->second.size == size && it->second.modified == modified) {
            codec = it->second.codec;
            return it->second.vulkan && api() != nullptr;
        }
    }

    bool vulkan = false;
    const char *source = "file header";
    // A clear MP4/MOV header decides alone: files for mpv never load the engine.
    std::optional<std::string> headerCodec;
    if (c.routing == "codec" && headerCheckable(ext))
        headerCodec = headerVideoCodec(p, size);
    if (headerCodec) {
        codec = *headerCodec; // "" = no video track: mpv
        vulkan = !codec.empty() && std::find(c.codecs.begin(), c.codecs.end(), codec) != c.codecs.end();
    } else {
        const Api *a = api();
        if (!a)
            return false;
        cpvk_media_info info{};
        info.struct_size = sizeof(info);
        if (a->probe(path.c_str(), &info) != 0)
            return false; // not cached: it may open later (a file being copied, a slow share)
        codec = lower(info.codec);
        vulkan = c.routing == "all" ? info.width > 0
                                    : std::find(c.codecs.begin(), c.codecs.end(), codec) != c.codecs.end();
        source = "engine probe";
    }
    sgct::Log::Debug(std::format("Vulkan engine routing: {} is {} ({}): {}", path, codec.empty() ? "no video" : codec,
                                 source, vulkan ? "Vulkan engine" : "mpv"));

    {
        std::lock_guard<std::mutex> lock(g_decisionMutex);
        if (g_decisions.size() >= kMaxCachedDecisions)
            g_decisions.clear();
        g_decisions[path] = CachedDecision{size, modified, vulkan, codec};
    }
    return vulkan && api() != nullptr;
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
