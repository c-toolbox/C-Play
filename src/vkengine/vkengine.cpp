/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

// C-Play Vulkan engine (see cplay_vkengine.h). Compiled only against the Vulkan/libplacebo
// FFmpeg tree. Never include headers of the primary (mpv) FFmpeg tree here.
//
// Pipeline, on one engine thread per player:
//   avformat demux -> avcodec decode (Vulkan hwaccel, frames stay on the GPU)
//   -> [optional pre filters] -> libplacebo (colour management, tone mapping, scaling)
//   -> buffersink -> output slot:
//      interop: libplacebo's output frame (video memory, rendered flipped) is shared with
//               OpenGL as is, or blitted into an image of our own when it cannot be exported;
//      host:    packed RGBA downloaded by libplacebo, copied flipped into the slot memory.
// The caller's render thread picks the slot due at the playback clock (cpvk_acquire_frame).

#define CPVK_BUILDING_DLL
#include "cplay_vkengine.h"
#include "framepacing.h"
#include "vkinterop.h"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavfilter/avfilter.h>
#include <libavfilter/buffersink.h>
#include <libavfilter/buffersrc.h>
#include <libavformat/avformat.h>
#include <libavutil/avutil.h>
#include <libavutil/hwcontext.h>
#include <libavutil/opt.h>
#include <libavutil/pixdesc.h>
#include <libavcodec/version.h>
#include <libavfilter/version.h>
#include <libavformat/version.h>
#include <libavutil/version.h>
}
#include "../utils/ffmpegversioncheck.h" // headers of the Vulkan/libplacebo FFmpeg tree only

#include <algorithm>
#include <exception>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <deque>
#include <execution>
#include <map>
#include <memory>
#include <mutex>
#include <numeric>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
#include <malloc.h>
#endif

namespace {

// ---------------------------------------------------------------------------------------------
// Logging

std::mutex g_logMutex;
cpvk_log_fn g_logFn = nullptr;
void *g_logUser = nullptr;
int g_logLevel = CPVK_LOG_WARNING;

void logMessage(int level, const char *fmt, ...) {
    std::lock_guard<std::mutex> lock(g_logMutex);
    if (!g_logFn || level > g_logLevel)
        return;
    char buffer[1024];
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(buffer, sizeof(buffer), fmt, args);
    va_end(args);
    g_logFn(g_logUser, level, buffer);
}

void avLogCallback(void *avcl, int level, const char *fmt, va_list vl) {
    int ourLevel;
    if (level <= AV_LOG_ERROR)
        ourLevel = CPVK_LOG_ERROR;
    else if (level <= AV_LOG_WARNING)
        ourLevel = CPVK_LOG_WARNING;
    else if (level <= AV_LOG_INFO)
        ourLevel = CPVK_LOG_INFO;
    else
        ourLevel = CPVK_LOG_DEBUG;

    std::lock_guard<std::mutex> lock(g_logMutex);
    if (!g_logFn || ourLevel > g_logLevel)
        return;
    char line[1024];
    int printPrefix = 1;
    av_log_format_line2(avcl, level, fmt, vl, line, sizeof(line), &printPrefix);
    size_t len = std::strlen(line);
    while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r'))
        line[--len] = '\0';
    if (len > 0)
        g_logFn(g_logUser, ourLevel, line);
}

std::string avError(int err) {
    char buffer[AV_ERROR_MAX_STRING_SIZE] = {0};
    av_strerror(err, buffer, sizeof(buffer));
    return buffer;
}

void copyString(char *dst, size_t size, const char *src) {
    if (size == 0)
        return;
    std::snprintf(dst, size, "%s", src ? src : "");
}

// ---------------------------------------------------------------------------------------------
// The FFmpeg DLLs loaded at runtime must be those the headers describe: same major version
// (ABI), and a minor version at least as new (functions and struct fields used).

bool runtimeMatchesHeaders() {
    static const bool ok = [] {
        struct Lib {
            const char *name;
            unsigned runtime;
            unsigned header;
        };
        const Lib libs[] = {
            {"avcodec", avcodec_version(), LIBAVCODEC_VERSION_INT},
            {"avformat", avformat_version(), LIBAVFORMAT_VERSION_INT},
            {"avfilter", avfilter_version(), LIBAVFILTER_VERSION_INT},
            {"avutil", avutil_version(), LIBAVUTIL_VERSION_INT},
        };
        bool match = true;
        for (const Lib &lib : libs) {
            const unsigned rMajor = lib.runtime >> 16, rMinor = (lib.runtime >> 8) & 0xFF;
            const unsigned hMajor = lib.header >> 16, hMinor = (lib.header >> 8) & 0xFF;
            if (rMajor != hMajor) {
                logMessage(CPVK_LOG_ERROR, "lib%s runtime %u.%u does not match the headers %u.%u: wrong FFmpeg DLLs in the engine folder",
                           lib.name, rMajor, rMinor, hMajor, hMinor);
                match = false;
            } else if (rMinor < hMinor) {
                logMessage(CPVK_LOG_ERROR, "lib%s runtime %u.%u is older than the headers %u.%u: wrong FFmpeg DLLs in the engine folder",
                           lib.name, rMajor, rMinor, hMajor, hMinor);
                match = false;
            }
        }
        return match;
    }();
    return ok;
}

// ---------------------------------------------------------------------------------------------
// Shared Vulkan devices: one per device string for the whole process, so every layer decodes and
// filters on the same VkDevice (no cross device copies, one shader cache per GPU).

std::mutex g_deviceMutex;
std::map<std::string, AVBufferRef *> g_devices;

#ifdef _WIN32
// On NVIDIA, exportable images with VK_IMAGE_USAGE_HOST_TRANSFER_BIT_EXT can be
// backed by very slow host-visible memory, even when the CPU never copies them.
// FFmpeg derives image usage from the extensions at device-context init time.
// Give the whole engine one view of the same VkDevice without host image copy.
// The original context owns the handles, feature chain and extension strings.
struct VulkanDeviceView {
    AVBufferRef *owner = nullptr;
    std::vector<const char *> extensions;

    ~VulkanDeviceView() { av_buffer_unref(&owner); }
};

int avoidHostImageCopy(AVBufferRef *&device) {
    const auto *hw = reinterpret_cast<const AVHWDeviceContext *>(device->data);
    const auto *vk = static_cast<const AVVulkanDeviceContext *>(hw->hwctx);
    if (!vk->get_proc_addr || !vk->nb_enabled_dev_extensions)
        return 0;
    auto getProperties = reinterpret_cast<PFN_vkGetPhysicalDeviceProperties>(
        vk->get_proc_addr(vk->inst, "vkGetPhysicalDeviceProperties"));
    if (!getProperties)
        return 0;
    VkPhysicalDeviceProperties props{};
    getProperties(vk->phys_dev, &props);
    if (props.vendorID != 0x10de) // NVIDIA
        return 0;

    auto state = std::make_unique<VulkanDeviceView>();
    bool win32Export = false;
    for (int i = 0; i < vk->nb_enabled_dev_extensions; ++i) {
        const char *name = vk->enabled_dev_extensions[i];
        if (std::strcmp(name, "VK_EXT_host_image_copy") == 0)
            continue;
        if (std::strcmp(name, "VK_KHR_external_memory_win32") == 0)
            win32Export = true;
        state->extensions.push_back(name);
    }
    if (!win32Export || state->extensions.size() == static_cast<size_t>(vk->nb_enabled_dev_extensions))
        return 0;

    state->owner = av_buffer_ref(device);
    if (!state->owner)
        return AVERROR(ENOMEM);
    AVBufferRef *view = av_hwdevice_ctx_alloc(AV_HWDEVICE_TYPE_VULKAN);
    if (!view)
        return AVERROR(ENOMEM);
    auto *viewHw = reinterpret_cast<AVHWDeviceContext *>(view->data);
    auto *viewVk = static_cast<AVVulkanDeviceContext *>(viewHw->hwctx);
    *viewVk = *vk;
    viewVk->enabled_dev_extensions = state->extensions.data();
    viewVk->nb_enabled_dev_extensions = static_cast<int>(state->extensions.size());
    viewHw->user_opaque = state.release();
    viewHw->free = [](AVHWDeviceContext *ctx) { delete static_cast<VulkanDeviceView *>(ctx->user_opaque); };
    const int ret = av_hwdevice_ctx_init(view);
    if (ret < 0) {
        av_buffer_unref(&view);
        return ret;
    }
    av_buffer_unref(&device);
    device = view;
    logMessage(CPVK_LOG_INFO, "%s: disabled VK_EXT_host_image_copy for Win32 exportable images", props.deviceName);
    return 0;
}
#endif

AVBufferRef *acquireVulkanDevice(const std::string &device, std::string &error) {
    std::lock_guard<std::mutex> lock(g_deviceMutex);
    auto it = g_devices.find(device);
    if (it != g_devices.end())
        return av_buffer_ref(it->second);

    AVBufferRef *ctx = nullptr;
    const int ret = av_hwdevice_ctx_create(&ctx, AV_HWDEVICE_TYPE_VULKAN,
                                           device.empty() ? nullptr : device.c_str(), nullptr, 0);
    if (ret < 0) {
        error = "Could not create Vulkan device '" + device + "': " + avError(ret);
        return nullptr;
    }
#ifdef _WIN32
    const int viewRet = avoidHostImageCopy(ctx);
    if (viewRet < 0)
        logMessage(CPVK_LOG_WARNING, "Could not disable Vulkan host image copy, using the original device: %s",
                   avError(viewRet).c_str());
#endif
    g_devices[device] = ctx;
    return av_buffer_ref(ctx);
}

// ---------------------------------------------------------------------------------------------
// Helpers

bool decoderHasVulkanHwaccel(const AVCodec *codec) {
    for (int i = 0;; ++i) {
        const AVCodecHWConfig *config = avcodec_get_hw_config(codec, i);
        if (!config)
            return false;
        if (config->device_type == AV_HWDEVICE_TYPE_VULKAN
            && (config->methods & AV_CODEC_HW_CONFIG_METHOD_HW_DEVICE_CTX))
            return true;
    }
}

bool isBayer(AVPixelFormat format) {
    const AVPixFmtDescriptor *desc = av_pix_fmt_desc_get(format);
    return desc && (desc->flags & AV_PIX_FMT_FLAG_BAYER);
}

AVPixelFormat avFormatFor(int format) {
    switch (format) {
    case CPVK_FMT_RGBA16:
        return AV_PIX_FMT_RGBA64LE;
    case CPVK_FMT_RGBAF16:
        return AV_PIX_FMT_RGBAF16LE;
    case CPVK_FMT_RGB10A2:
        // (msb) 2X 10B 10G 10R (lsb): GL_UNSIGNED_INT_2_10_10_10_REV. libplacebo writes the
        // padding bits as opaque alpha (it has no alpha component to write).
        return AV_PIX_FMT_X2BGR10LE;
    default:
        return AV_PIX_FMT_RGBA;
    }
}

int bytesPerPixel(int format) {
    return format == CPVK_FMT_RGBA8 || format == CPVK_FMT_RGB10A2 ? 4 : 8;
}

const char *formatName(int format) {
    switch (format) {
    case CPVK_FMT_RGBA8:
        return "rgba8";
    case CPVK_FMT_RGBA16:
        return "rgba16";
    case CPVK_FMT_RGBAF16:
        return "rgbaf16";
    case CPVK_FMT_RGB10A2:
        return "rgb10a2";
    default:
        return "auto";
    }
}

double secondsNow() {
    using namespace std::chrono;
    return duration<double>(steady_clock::now().time_since_epoch()).count();
}

void *alignedAlloc(size_t size) {
#ifdef _WIN32
    return _aligned_malloc(size, 4096);
#else
    void *p = nullptr;
    return posix_memalign(&p, 4096, size) == 0 ? p : nullptr;
#endif
}

void alignedFree(void *p) {
#ifdef _WIN32
    _aligned_free(p);
#else
    free(p);
#endif
}

// ---------------------------------------------------------------------------------------------
// Demuxer + decoder of one file

struct Source {
    AVFormatContext *fmt = nullptr;
    AVCodecContext *dec = nullptr;
    AVPacket *pkt = nullptr;
    int stream = -1;
    AVRational tb{1, 1};
    int64_t startTs = 0;
    double fps = 0.0;
    double frameDur = 0.04;
    double duration = 0.0;
    bool hw = false;
    bool draining = false;
    std::string codecName;
    const AVCodec *m_codec = nullptr;
    int m_threads = 0;
    // Late packets (see next()): intra only codecs decode any packet on its own, so late ones
    // are never decoded. The newest skipped one is held, as it may be the last of the stream.
    bool intraOnly = false;
    AVPacket *late = nullptr;
    uint64_t skippedFrames = 0; // since the caller last reset it
    double skippedEnd = 0.0;    // end of the newest skipped frame

    // Read-ahead: a reader thread demuxes into a queue bounded in bytes, so reading overlaps
    // decoding and I/O stalls shorter than the queue are absorbed. Once started, only the
    // reader touches fmt. Without it (startReader(0)) the decoding thread reads itself.
    AVIOInterruptCB userInterrupt{};
    std::atomic_bool stopReader{false};
    std::thread reader;
    std::mutex qm;
    std::condition_variable qcv;
    std::deque<AVPacket *> queue; // packets of the video stream, current seek only (qm)
    size_t queueBytes = 0;        // qm
    size_t readAheadBytes = 0;
    int readerEnd = 0;            // qm: EOF or error after the queued packets, until a seek
    bool seekPending = false;     // qm
    int64_t seekTs = 0;           // qm
    uint32_t seekSerial = 0;      // qm: packets read across a seek request are dropped
    // Bytes read from the file (AVIOContext::bytes_read, all streams, seeks included): the
    // thread reading fmt adds what it read since its previous count to *bytesCounter.
    std::atomic<uint64_t> *bytesCounter = nullptr;
    int64_t countedBytes = 0;

    ~Source() {
        if (reader.joinable()) {
            {
                std::lock_guard<std::mutex> lock(qm);
                stopReader = true;
            }
            qcv.notify_all();
            reader.join();
        }
        clearQueue();
        av_packet_free(&pkt);
        av_packet_free(&late);
        avcodec_free_context(&dec);
        avformat_close_input(&fmt);
    }

    static int interruptCallback(void *opaque) {
        auto *s = static_cast<Source *>(opaque);
        if (s->stopReader.load())
            return 1;
        return s->userInterrupt.callback ? s->userInterrupt.callback(s->userInterrupt.opaque) : 0;
    }

    void clearQueue() { // qm held, or the reader stopped
        for (AVPacket *p : queue)
            av_packet_free(&p);
        queue.clear();
        queueBytes = 0;
    }

    void countRead() { // by the thread reading fmt
        if (!bytesCounter || !fmt || !fmt->pb)
            return;
        const int64_t total = fmt->pb->bytes_read;
        if (total > countedBytes)
            bytesCounter->fetch_add(static_cast<uint64_t>(total - countedBytes), std::memory_order_relaxed);
        countedBytes = total;
    }

    void seekFormat(int64_t ts) {
        if (av_seek_frame(fmt, stream, ts, AVSEEK_FLAG_BACKWARD) < 0)
            av_seek_frame(fmt, stream, startTs, AVSEEK_FLAG_BACKWARD);
    }

    // After open() and everything else that reads fmt. bytes = 0: no reader thread.
    void startReader(size_t bytes) {
        if (bytes == 0 || reader.joinable())
            return;
        readAheadBytes = bytes;
        reader = std::thread([this] { readLoop(); });
    }

    void readLoop() {
        AVPacket *read = av_packet_alloc();
        if (!read) {
            std::lock_guard<std::mutex> lock(qm);
            readerEnd = AVERROR(ENOMEM);
            qcv.notify_all();
            return;
        }
        for (;;) {
            bool doSeek;
            int64_t ts;
            uint32_t serial;
            {
                std::unique_lock<std::mutex> lock(qm);
                qcv.wait(lock, [&] {
                    return stopReader || seekPending || (readerEnd == 0 && queueBytes < readAheadBytes);
                });
                if (stopReader)
                    break;
                doSeek = seekPending;
                seekPending = false;
                ts = seekTs;
                serial = seekSerial;
            }
            if (doSeek) {
                seekFormat(ts);
                continue;
            }
            const int ret = av_read_frame(fmt, read);
            countRead();
            if (ret == AVERROR(EAGAIN)) {
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
                continue;
            }
            std::lock_guard<std::mutex> lock(qm);
            if (serial != seekSerial || seekPending) {
                av_packet_unref(read); // from before a seek
                continue;
            }
            if (ret < 0) {
                readerEnd = ret; // waits for a seek
                qcv.notify_all();
                continue;
            }
            if (read->stream_index != stream) {
                av_packet_unref(read);
                continue;
            }
            AVPacket *queued = av_packet_alloc();
            if (!queued) {
                av_packet_unref(read);
                readerEnd = AVERROR(ENOMEM);
                qcv.notify_all();
                continue;
            }
            av_packet_move_ref(queued, read);
            queueBytes += static_cast<size_t>(std::max(0, queued->size));
            queue.push_back(queued);
            qcv.notify_all();
        }
        av_packet_free(&read);
    }

    // Next packet of the video stream: 0, AVERROR_EOF or an error.
    int readPacket(AVPacket *out) {
        if (!reader.joinable()) {
            for (;;) {
                const int ret = av_read_frame(fmt, out);
                countRead();
                if (ret < 0 || out->stream_index == stream)
                    return ret;
                av_packet_unref(out);
            }
        }
        std::unique_lock<std::mutex> lock(qm);
        qcv.wait(lock, [&] { return !queue.empty() || readerEnd != 0 || stopReader; });
        if (queue.empty())
            return readerEnd != 0 ? readerEnd : AVERROR_EXIT;
        AVPacket *p = queue.front();
        queue.pop_front();
        queueBytes -= static_cast<size_t>(std::max(0, p->size));
        av_packet_move_ref(out, p);
        av_packet_free(&p);
        qcv.notify_all(); // room for the reader
        return 0;
    }

    static AVPixelFormat getFormat(AVCodecContext *ctx, const AVPixelFormat *formats) {
        const bool wantHw = ctx->hw_device_ctx != nullptr;
        for (const AVPixelFormat *f = formats; *f != AV_PIX_FMT_NONE; ++f) {
            if (wantHw && *f == AV_PIX_FMT_VULKAN)
                return *f;
        }
        // No Vulkan path for this stream (e.g. an unsupported profile): first software format.
        for (const AVPixelFormat *f = formats; *f != AV_PIX_FMT_NONE; ++f) {
            const AVPixFmtDescriptor *desc = av_pix_fmt_desc_get(*f);
            if (desc && !(desc->flags & AV_PIX_FMT_FLAG_HWACCEL))
                return *f;
        }
        return AV_PIX_FMT_NONE;
    }

    bool open(const std::string &path, AVIOInterruptCB interrupt, AVBufferRef *device, int threads,
              std::string &error) {
        fmt = avformat_alloc_context();
        if (!fmt) {
            error = "Out of memory";
            return false;
        }
        userInterrupt = interrupt;
        fmt->interrupt_callback = AVIOInterruptCB{&Source::interruptCallback, this};
        int ret = avformat_open_input(&fmt, path.c_str(), nullptr, nullptr);
        if (ret < 0) {
            error = "Could not open '" + path + "': " + avError(ret);
            return false;
        }
        ret = avformat_find_stream_info(fmt, nullptr);
        if (ret < 0) {
            error = "Could not read stream info: " + avError(ret);
            return false;
        }
        const AVCodec *codec = nullptr;
        stream = av_find_best_stream(fmt, AVMEDIA_TYPE_VIDEO, -1, -1, &codec, 0);
        if (stream < 0 || !codec) {
            error = "No decodable video stream";
            return false;
        }
        AVStream *st = fmt->streams[stream];
        for (unsigned i = 0; i < fmt->nb_streams; ++i) {
            if (static_cast<int>(i) != stream)
                fmt->streams[i]->discard = AVDISCARD_ALL;
        }
        tb = st->time_base;
        startTs = st->start_time != AV_NOPTS_VALUE ? st->start_time : 0;
        AVRational rate = st->avg_frame_rate.num > 0 ? st->avg_frame_rate : st->r_frame_rate;
        fps = rate.num > 0 && rate.den > 0 ? av_q2d(rate) : 0.0;
        frameDur = fps > 0.0 ? 1.0 / fps : 0.04;
        // The video's own length: the container's spans all streams (often longer audio), and
        // seeks clamped to it could land past the last frame. Corrected at the end of decoding.
        if (st->duration > 0)
            duration = static_cast<double>(st->duration) * av_q2d(tb);
        else if (fmt->duration > 0)
            duration = static_cast<double>(fmt->duration) / AV_TIME_BASE;
        codecName = codec->name;
        m_codec = codec;
        m_threads = threads;
        const AVCodecDescriptor *desc = avcodec_descriptor_get(codec->id);
        intraOnly = desc && (desc->props & AV_CODEC_PROP_INTRA_ONLY);        pkt = av_packet_alloc();
        late = av_packet_alloc();
        if (!pkt || !late) {
            error = "Out of memory";
            return false;
        }
        return openDecoder(device && decoderHasVulkanHwaccel(codec) ? device : nullptr, error);
    }

    // device = Vulkan hwaccel, nullptr = software decoding.
    bool openDecoder(AVBufferRef *device, std::string &error) {
        avcodec_free_context(&dec);
        dec = avcodec_alloc_context3(m_codec);
        if (!dec) {
            error = "Out of memory";
            return false;
        }
        avcodec_parameters_to_context(dec, fmt->streams[stream]->codecpar);
        dec->pkt_timebase = tb;
        if (device) {
            // The GPU decodes: CPU frame/slice threads only multiply the frames in flight, each
            // with full size surfaces and buffers. 8192x8192 APV with 32 threads: 9.7 GB video
            // memory and 98 fps; with one thread: 2.3 GB and 126 fps.
            dec->thread_count = m_threads > 0 ? m_threads : 1;
            dec->hw_device_ctx = av_buffer_ref(device);
            dec->get_format = &Source::getFormat;
            dec->extra_hw_frames = 2;
        } else {
            dec->thread_count = m_threads; // 0 = auto: software decoding needs the CPU cores
        }
        hw = device != nullptr;
        draining = false;
        const int ret = avcodec_open2(dec, m_codec, nullptr);
        if (ret < 0) {
            error = std::string("Could not open decoder ") + m_codec->name + ": " + avError(ret);
            return false;
        }
        return true;
    }

    // Frame time of a packet, seconds from the start; false when it has none.
    bool packetTimes(const AVPacket *p, double &start, double &end) const {
        const int64_t ts = p->pts != AV_NOPTS_VALUE ? p->pts : p->dts;
        if (ts == AV_NOPTS_VALUE)
            return false;
        start = static_cast<double>(ts - startTs) * av_q2d(tb);
        end = start + (p->duration > 0 ? static_cast<double>(p->duration) * av_q2d(tb) : frameDur);
        return true;
    }

    // Drops the held late packet, counting it as skipped.
    void dropLate() {
        if (!late->data)
            return;
        double start;
        double end;
        if (packetTimes(late, start, end))
            skippedEnd = end;
        ++skippedFrames;
        av_packet_unref(late);
    }

    // 0 = frame, AVERROR_EOF = end of stream, < 0 = error. Intra only codecs: packets whose
    // frame ends at or before skipBefore (s, < 0 = none) are not decoded, as they would only be
    // dropped as late, except the last one of the stream (the frame held at the end).
    int next(AVFrame *frame, double skipBefore = -1.0) {
        for (;;) {
            int ret = avcodec_receive_frame(dec, frame);
            if (ret == 0 || ret == AVERROR_EOF)
                return ret;
            if (ret != AVERROR(EAGAIN))
                return ret;
            if (draining)
                return AVERROR_EOF;
            ret = readPacket(pkt);
            if (ret == AVERROR_EOF) {
                if (late->data) {
                    av_packet_move_ref(pkt, late); // the stream's last frame: decoded after all
                } else {
                    draining = true;
                    avcodec_send_packet(dec, nullptr);
                    continue;
                }
            } else if (ret < 0) {
                return ret;
            } else if (intraOnly && skipBefore > 0.0) {
                double start;
                double end;
                if (packetTimes(pkt, start, end) && end <= skipBefore) {
                    dropLate();
                    av_packet_move_ref(late, pkt);
                    continue;
                }
            }
            dropLate(); // an older frame than this packet's
            ret = avcodec_send_packet(dec, pkt);
            av_packet_unref(pkt);
            if (ret < 0 && ret != AVERROR(EAGAIN) && ret != AVERROR_INVALIDDATA)
                return ret;
        }
    }

    void seek(double seconds) {
        const int64_t ts = startTs + static_cast<int64_t>(std::llround(seconds / av_q2d(tb)));
        if (reader.joinable()) {
            // The reader seeks; queued packets and those it is reading now are dropped.
            std::lock_guard<std::mutex> lock(qm);
            ++seekSerial;
            seekPending = true;
            seekTs = ts;
            readerEnd = 0;
            clearQueue();
            qcv.notify_all();
        } else {
            seekFormat(ts);
        }
        avcodec_flush_buffers(dec);
        av_packet_unref(late); // of the old position: not a skip of the new timeline
        draining = false;
    }

    double ptsSeconds(const AVFrame *frame) const {
        const int64_t ts = frame->best_effort_timestamp != AV_NOPTS_VALUE ? frame->best_effort_timestamp : frame->pts;
        if (ts == AV_NOPTS_VALUE)
            return -1.0;
        return static_cast<double>(ts - startTs) * av_q2d(tb);
    }

    double durationSeconds(const AVFrame *frame) const {
        if (frame->duration > 0)
            return static_cast<double>(frame->duration) * av_q2d(tb);
        return frameDur;
    }
};

// ---------------------------------------------------------------------------------------------
// Filter graph: buffersrc -> [bayer debayer] -> [pre filters] -> libplacebo -> buffersink

struct Graph {
    AVFilterGraph *graph = nullptr;
    AVFilterContext *src = nullptr;
    AVFilterContext *sink = nullptr;
    // Input parameters the graph was built for; a change rebuilds it.
    int width = 0;
    int height = 0;
    int format = AV_PIX_FMT_NONE;
    void *framesCtx = nullptr;
    bool closed = false; // EOF sent; must be rebuilt before new input

    ~Graph() { reset(); }

    void reset() {
        avfilter_graph_free(&graph);
        src = nullptr;
        sink = nullptr;
        framesCtx = nullptr;
        closed = false;
        width = height = 0;
        format = AV_PIX_FMT_NONE;
    }

    bool matches(const AVFrame *frame) const {
        return graph && !closed && frame->width == width && frame->height == height && frame->format == format
               && (frame->hw_frames_ctx ? frame->hw_frames_ctx->data : nullptr) == framesCtx;
    }

    bool build(const AVFrame *frame, AVBufferRef *device, int outWidth, int outHeight, AVPixelFormat outFormat,
               const std::string &preFilters, const std::string &placeboOptions, const std::string &shaderCache,
               bool vulkanOut, std::string &error) {
        reset();
        graph = avfilter_graph_alloc();
        if (!graph) {
            error = "Out of memory";
            return false;
        }
        graph->nb_threads = 1;

        // Input: time base in microseconds (the engine sends synthetic, monotonic timestamps).
        src = avfilter_graph_alloc_filter(graph, avfilter_get_by_name("buffer"), "in");
        AVBufferSrcParameters *par = av_buffersrc_parameters_alloc();
        if (!src || !par) {
            av_free(par);
            error = "Out of memory";
            return false;
        }
        par->format = frame->format;
        par->width = frame->width;
        par->height = frame->height;
        par->time_base = AVRational{1, 1000000};
        par->sample_aspect_ratio = frame->sample_aspect_ratio.num > 0 ? frame->sample_aspect_ratio : AVRational{1, 1};
        par->color_space = frame->colorspace;
        par->color_range = frame->color_range;
        par->hw_frames_ctx = frame->hw_frames_ctx;
        int ret = av_buffersrc_parameters_set(src, par);
        av_free(par);
        if (ret >= 0)
            ret = avfilter_init_dict(src, nullptr);
        if (ret < 0) {
            error = "Could not create buffer source: " + avError(ret);
            return false;
        }

        // libplacebo on the decoder's Vulkan device: decoded images are used without a copy.
        AVFilterContext *placebo = avfilter_graph_alloc_filter(graph, avfilter_get_by_name("libplacebo"), "placebo");
        if (!placebo) {
            error = "The FFmpeg runtime has no libplacebo filter";
            return false;
        }
        if (device)
            placebo->hw_device_ctx = av_buffer_ref(device);
        // Filter options go through avfilter_init_dict(), which applies them to the filter's
        // private options (a plain av_opt_set() on the context would silently miss them).
        AVDictionary *opts = nullptr;
        av_dict_set(&opts, "w", std::to_string(outWidth).c_str(), 0);
        av_dict_set(&opts, "h", std::to_string(outHeight).c_str(), 0);
        av_dict_set(&opts, "format", av_get_pix_fmt_name(outFormat), 0);
        // Display referred SDR output for the OpenGL compositor, like mpv's default target.
        av_dict_set(&opts, "color_primaries", "bt709", 0);
        av_dict_set(&opts, "color_trc", "bt709", 0);
        // The output is never larger than the source, so the upscaler only upsamples subsampled
        // chroma. Bilinear does it inside the main pass; the default (spline36) adds a full-frame
        // pass (4096x4320 APV on an RTX 5080: about 0.35 of libplacebo's 0.6 ms per frame).
        av_dict_set(&opts, "upscaler", "bilinear", 0);
        if (vulkanOut) {
            // OpenGL texture order (bottom row first): a flipped target rectangle, so the frames
            // are shared with OpenGL as rendered, without a copy.
            av_dict_set(&opts, "pos_y", "oh", 0);
            av_dict_set(&opts, "pos_h", "-oh", 0);
        }
        if (!shaderCache.empty())
            av_dict_set(&opts, "shader_cache", shaderCache.c_str(), 0);
        if (!placeboOptions.empty()) {
            ret = av_dict_parse_string(&opts, placeboOptions.c_str(), "=", ":", 0);
            if (ret < 0) {
                av_dict_free(&opts);
                error = "Invalid libplacebo options '" + placeboOptions + "': " + avError(ret);
                return false;
            }
        }
        ret = avfilter_init_dict(placebo, &opts);
        if (ret >= 0 && av_dict_count(opts) > 0) {
            error = std::string("Unknown libplacebo option '") + av_dict_iterate(opts, nullptr)->key + "'";
            ret = AVERROR(EINVAL);
        } else if (ret < 0) {
            error = "Could not initialize libplacebo: " + avError(ret);
        }
        av_dict_free(&opts);
        if (ret < 0)
            return false;

        sink = avfilter_graph_alloc_filter(graph, avfilter_get_by_name("buffersink"), "out");
        if (!sink) {
            error = "Out of memory";
            return false;
        }
        // Interop: libplacebo's output images stay in video memory (Vulkan frames). Otherwise
        // packed RGBA in system memory: libplacebo downloads asynchronously itself, which is
        // much faster than a separate hwdownload filter.
        av_dict_set(&opts, "pixel_formats", vulkanOut ? "vulkan" : av_get_pix_fmt_name(outFormat), 0);
        ret = avfilter_init_dict(sink, &opts);
        if (ret >= 0 && av_dict_count(opts) > 0)
            ret = AVERROR_OPTION_NOT_FOUND;
        av_dict_free(&opts);
        if (ret >= 0)
            ret = avfilter_link(placebo, 0, sink, 0);
        if (ret < 0) {
            error = "Could not create buffer sink: " + avError(ret);
            return false;
        }

        // Middle of the chain, as filtergraph text.
        std::string chain;
        const AVPixelFormat inFormat = static_cast<AVPixelFormat>(frame->format);
        AVPixelFormat swFormat = inFormat;
        if (frame->hw_frames_ctx)
            swFormat = reinterpret_cast<AVHWFramesContext *>(frame->hw_frames_ctx->data)->sw_format;
        if (isBayer(swFormat)) {
            // ProRes RAW and other sensor data: libplacebo has no debayer, so debayer with
            // swscale (CPU) and let libplacebo upload the RGB result.
            if (frame->hw_frames_ctx)
                chain += std::string("hwdownload,format=") + av_get_pix_fmt_name(swFormat) + ",";
            chain += "scale,format=rgb48le,";
            logMessage(CPVK_LOG_WARNING, "Bayer input (%s): debayering on the CPU", av_get_pix_fmt_name(swFormat));
        }
        if (!preFilters.empty())
            chain += preFilters + ",";

        if (chain.empty()) {
            ret = avfilter_link(src, 0, placebo, 0);
        } else {
            chain.pop_back(); // trailing comma
            AVFilterInOut *outputs = avfilter_inout_alloc();
            AVFilterInOut *inputs = avfilter_inout_alloc();
            if (!outputs || !inputs) {
                avfilter_inout_free(&outputs);
                avfilter_inout_free(&inputs);
                error = "Out of memory";
                return false;
            }
            outputs->name = av_strdup("in");
            outputs->filter_ctx = src;
            outputs->pad_idx = 0;
            outputs->next = nullptr;
            inputs->name = av_strdup("out");
            inputs->filter_ctx = placebo;
            inputs->pad_idx = 0;
            inputs->next = nullptr;
            ret = avfilter_graph_parse_ptr(graph, chain.c_str(), &inputs, &outputs, nullptr);
            avfilter_inout_free(&outputs);
            avfilter_inout_free(&inputs);
            if (ret < 0) {
                error = "Invalid filter chain '" + chain + "': " + avError(ret);
                return false;
            }
        }
        if (ret < 0) {
            error = "Could not link filters: " + avError(ret);
            return false;
        }

        // Vulkan filters in the pre chain (hwupload, *_vulkan) run on the same device.
        if (device) {
            for (unsigned i = 0; i < graph->nb_filters; ++i) {
                if (!graph->filters[i]->hw_device_ctx)
                    graph->filters[i]->hw_device_ctx = av_buffer_ref(device);
            }
        }

        ret = avfilter_graph_config(graph, nullptr);
        if (ret < 0) {
            error = "Could not configure the filter graph: " + avError(ret);
            return false;
        }

        width = frame->width;
        height = frame->height;
        format = frame->format;
        framesCtx = frame->hw_frames_ctx ? frame->hw_frames_ctx->data : nullptr;
        logMessage(CPVK_LOG_INFO, "Filter graph: %s%s%s -> libplacebo %dx%d %s%s",
                   av_get_pix_fmt_name(inFormat), frame->hw_frames_ctx ? "/" : "",
                   frame->hw_frames_ctx ? av_get_pix_fmt_name(swFormat) : "", outWidth, outHeight,
                   av_get_pix_fmt_name(outFormat), vulkanOut ? " (video memory, OpenGL interop)" : "");
        return true;
    }
};

} // namespace

// ---------------------------------------------------------------------------------------------
// Player

struct cpvk_player {
    struct Slot {
        // Returning/Reclaiming: direct interop only, the frame goes back to the engine thread,
        // which takes its image back from OpenGL (Interop::reclaim) before the slot is Free.
        enum State { Free, Writing, Ready, Acquired, Returning, Reclaiming } state = Free;
        uint8_t *mem = nullptr;
        size_t capacity = 0;
        bool owned = false;
        uint64_t seq = 0;
        uint32_t serial = 0;
        uint32_t gen = 0;
        double pts = 0.0;
        // Interop: the image holding the frame (copy mode: the slot's own image, = slot index).
        int image = -1;
        // Copy interop: the image's ready semaphore was signaled and nobody waited for it yet /
        // the caller signaled its done semaphore. Both must be consumed by the next blit.
        bool readyPending = false;
        bool donePending = false;
        bool glUsed = false; // direct interop, Returning: the caller waited ready and signaled done
    };

    // Timeline segment between loop restarts (one "generation" of decoded frames).
    struct Gen {
        double start = 0.0;
        double end = -1.0; // < 0: not known yet
    };

    // Frame identity through the filter graph (it may hold frames back).
    struct Tag {
        int64_t synth = 0;
        uint32_t serial = 0;
        uint32_t gen = 0;
        double pts = 0.0;
    };

    // Configuration (immutable after create)
    std::string device;
    bool hwDecode = true;
    int pixelFormat = CPVK_FMT_AUTO;
    int maxWidth = 0;
    int maxHeight = 0;
    std::string placeboOptions;
    std::string preFilters;
    std::string shaderCache;
    int threads = 0;
    int queueFrames = 4;
    size_t readAheadBytes = 256u << 20; // 0 = the decoding thread reads
    bool gpuInterop = false;
    uint8_t uuid[16]{};

    // Vulkan device of this player, kept across files (engine thread; released in destroy).
    AVBufferRef *vkDevice = nullptr;
    // OpenGL interop images (engine thread creates/blits; m guards the flags below).
    std::unique_ptr<cpvk::Interop> interop;
    bool interopActive = false;
    bool interopFailed = false;   // unavailable: host memory frames from now on
    bool interopDirect = false;   // m: frames are shared as libplacebo rendered them (no copy)
    bool interopCopyOnly = false; // engine thread: the output frames could not be shared directly
    uint32_t interopGeneration = 0;
    int rgb10a2Supported = -1;    // the device renders CPVK_FMT_RGB10A2, -1 = not checked yet

    std::thread worker;
    std::mutex m;
    std::condition_variable cv;
    std::atomic_bool abortIo{false};

    // Commands (guarded by m)
    bool quit = false;
    bool pendingOpen = false;
    bool closeRequested = false;
    std::string pendingPath;
    bool seekRequested = false;
    double seekTarget = 0.0;
    uint32_t serial = 0;

    // Settings (guarded by m)
    int eofMode = CPVK_EOF_LOOP;
    bool loopEnabled = false;
    double loopA = 0.0;
    double loopB = 0.0;
    double speed = 1.0;

    // Clock (guarded by m)
    bool paused = true;
    bool clockWaiting = true;  // frozen until the first frame after open/seek is decoded
    bool clockEof = false;
    // The decoder ran to the end of the file in a mode that does not loop: it waits for a seek.
    bool decoderAtEnd = false;
    // Target of the last paused cpvk_seek, < 0 = none. Synced callers repeat the paused
    // position every frame; seeking again to it would restart the timeline each time, so
    // the target frame would never be presented. Cleared whenever the clock may move.
    double pausedSeekTarget = -1.0;
    double clockPos = 0.0;
    double clockBase = 0.0;    // secondsNow() at clockPos
    double lastAcquireClock = -1.0; // includes polls that repeated the current picture
    uint32_t clockGen = 0;
    std::map<uint32_t, Gen> gens;

    // Output slots (guarded by m)
    std::vector<Slot> slots;
    bool externalBuffers = false; // slots are caller memory (cpvk_set_output_buffers)
    bool externalOnly = false;    // cpvk_config.external_buffers: never allocate engine memory
    uint64_t nextSeq = 1;
    int outWidth = 0;
    int outHeight = 0;
    int outFormat = CPVK_FMT_RGBA8;
    int stride = 0;

    // Status (guarded by m)
    bool opened = false;
    bool failed = false;
    bool hw = false;
    double duration = 0.0;
    double fps = 0.0;
    double frameDur = 0.04;
    std::string codec;
    std::string error;
    uint64_t presented = 0;
    uint64_t dropped = 0;
    std::atomic<uint64_t> bytesRead{0}; // from the file since cpvk_open (Source::countRead)

    // --- clock (call with m held) ---

    double clockNow() const {
        if (paused || clockWaiting || clockEof)
            return clockPos;
        return clockPos + (secondsNow() - clockBase) * speed;
    }

    void updateClock() {
        double pos = clockNow();
        clockBase = secondsNow();
        for (;;) {
            auto it = gens.find(clockGen);
            if (it == gens.end() || it->second.end < 0.0 || (pos < it->second.end && !clockEof))
                break;
            if (eofMode == CPVK_EOF_LOOP) {
                // Stopped at the end, then switched to loop: the last frame stays until playback
                // goes on, as in mpv.
                if (clockEof && paused)
                    break;
                auto next = gens.find(clockGen + 1);
                const double start = next != gens.end() ? next->second.start : (loopEnabled ? loopA : 0.0);
                if (next == gens.end() && decoderAtEnd) {
                    // The mode changed after the decoder reached the end, so no next pass is coming.
                    restartTimeline(start);
                    cv.notify_all();
                    return;
                }
                clockEof = false;
                const double over = pos - it->second.end;
                pos = start + std::clamp(over, 0.0, frameDur);
                gens.erase(gens.begin(), gens.upper_bound(clockGen));
                ++clockGen;
                lastAcquireClock = -1.0;
                if (gens.find(clockGen) == gens.end())
                    gens[clockGen].start = start;
            } else {
                pos = it->second.end;
                clockEof = true;
                if (eofMode == CPVK_EOF_PAUSE)
                    paused = true;
                break;
            }
        }
        clockPos = pos;
    }

    // A slot whose frame will not be shown (anymore). Direct interop frames first go back to the
    // engine thread, which takes the image back from OpenGL. glUsed: the caller acquired the
    // frame (waited for ready) and released it (signaled done).
    void retireSlot(Slot &s, bool glUsed) {
        if (interopActive && interopDirect && s.image >= 0) {
            s.state = Slot::Returning;
            s.glUsed = glUsed;
        } else {
            s.state = Slot::Free;
        }
    }

    bool hasReturns() const {
        return std::any_of(slots.begin(), slots.end(), [](const Slot &s) { return s.state == Slot::Returning; });
    }

    void freeReadySlots() {
        for (Slot &s : slots) {
            if (s.state == Slot::Ready)
                retireSlot(s, false);
        }
    }

    // New timeline from position (open/seek): all queued frames are stale.
    void restartTimeline(double position) {
        ++serial;
        seekRequested = true;
        seekTarget = position;
        pausedSeekTarget = -1.0;
        clockPos = position;
        clockBase = secondsNow();
        lastAcquireClock = -1.0;
        clockGen = 0;
        clockWaiting = true;
        clockEof = false;
        decoderAtEnd = false;
        gens.clear();
        gens[0].start = position;
        freeReadySlots();
    }

    bool aborting() const { return quit || pendingOpen || closeRequested; }

    // --- engine thread ---

    void run() {
        for (;;) {
            std::string path;
            {
                std::unique_lock<std::mutex> lock(m);
                cv.wait(lock, [&] { return quit || pendingOpen; });
                if (quit)
                    return;
                path = pendingPath;
                pendingOpen = false;
                closeRequested = false;
                abortIo = false;
            }
            runFile(path);
        }
    }

    void fail(const std::string &message) {
        std::lock_guard<std::mutex> lock(m);
        failLocked(message);
    }

    // Needs m. Once the caller opened another file or closed this one, the status belongs to
    // that: the interrupted I/O of the file being left is not a failure of the next one.
    void failLocked(const std::string &message) {
        if (aborting()) {
            logMessage(CPVK_LOG_DEBUG, "Left the file: %s", message.c_str());
            return;
        }
        logMessage(CPVK_LOG_ERROR, "%s", message.c_str());
        failed = true;
        error = message;
    }

    void computeOutput(const AVStream *st, AVFormatContext *fmt) {
        int w = st->codecpar->width;
        const int h = st->codecpar->height;
        const AVRational sar = av_guess_sample_aspect_ratio(fmt, const_cast<AVStream *>(st), nullptr);
        if (sar.num > 0 && sar.den > 0 && sar.num != sar.den)
            w = static_cast<int>(std::lround(static_cast<double>(w) * sar.num / sar.den));
        double scale = 1.0;
        if (maxWidth > 0 && w > maxWidth)
            scale = std::min(scale, static_cast<double>(maxWidth) / w);
        if (maxHeight > 0 && h > maxHeight)
            scale = std::min(scale, static_cast<double>(maxHeight) / h);
        int ow = std::max(2, static_cast<int>(std::lround(w * scale)) & ~1);
        int oh = std::max(2, static_cast<int>(std::lround(h * scale)) & ~1);

        if (rgb10a2Supported < 0) {
            rgb10a2Supported = cpvk::outputFormatSupported(vkDevice, CPVK_FMT_RGB10A2) ? 1 : 0;
            if (!rgb10a2Supported)
                logMessage(CPVK_LOG_INFO, "The Vulkan device cannot render rgb10a2 output (A2B10G10R10 storage/blit)");
        }
        int requested = pixelFormat;
        if (requested == CPVK_FMT_RGB10A2 && !rgb10a2Supported) {
            logMessage(CPVK_LOG_WARNING, "pixel_format rgb10a2 is not supported by the Vulkan device, using auto");
            requested = CPVK_FMT_AUTO;
        }
        // The source's sample format from the stream header (no frame decoded yet).
        const AVPixFmtDescriptor *src = av_pix_fmt_desc_get(static_cast<AVPixelFormat>(st->codecpar->format));
        const bool noAlpha = src && !(src->flags & AV_PIX_FMT_FLAG_ALPHA);
        const bool upTo10Bits = src && src->nb_components > 0 && src->comp[0].depth <= 10;
        auto autoFormat = [&](bool interop) {
            // 10 bit sources (APV/ProRes 422) lose nothing in 10 bit RGB, at half the memory,
            // copy and sampling bandwidth of 16 bit.
            if (rgb10a2Supported && noAlpha && upTo10Bits)
                return CPVK_FMT_RGB10A2;
            // Interop keeps frames in video memory, so 16 bit costs no PCIe bandwidth even at 8K.
            if (interop || static_cast<int64_t>(ow) * oh <= 4096LL * 4096LL)
                return CPVK_FMT_RGBA16;
            return rgb10a2Supported && noAlpha ? CPVK_FMT_RGB10A2 : CPVK_FMT_RGBA8;
        };
        int format = requested != CPVK_FMT_AUTO ? requested : autoFormat(gpuInterop && !interopFailed);
        if (gpuInterop && !interopFailed) {
            setupInterop(ow, oh, format);
            if (interopFailed && requested == CPVK_FMT_AUTO)
                format = autoFormat(false); // host memory frames: PCIe bandwidth counts
        }
        if (pixelFormat == CPVK_FMT_AUTO || format != pixelFormat)
            logMessage(CPVK_LOG_INFO, "Output format %s (requested %s, source %s)", formatName(format),
                       formatName(pixelFormat), src ? src->name : "unknown");

        std::lock_guard<std::mutex> lock(m);
        outWidth = ow;
        outHeight = oh;
        outFormat = format;
        stride = ow * bytesPerPixel(format);
        const size_t needed = static_cast<size_t>(stride) * oh;
        if (!externalBuffers && !interopActive) {
            // Engine owned slots, resized for the new file (none is acquired across files).
            for (Slot &s : slots) {
                if (s.owned && s.state != Slot::Acquired && s.capacity < needed) {
                    alignedFree(s.mem);
                    s.mem = nullptr;
                    s.capacity = 0;
                }
            }
            if (slots.empty())
                slots.resize(static_cast<size_t>(queueFrames));
            for (Slot &s : slots) {
                if (!s.mem && s.state != Slot::Acquired) {
                    s.mem = static_cast<uint8_t *>(alignedAlloc(needed));
                    s.capacity = s.mem ? needed : 0;
                    s.owned = true;
                }
            }
        }
    }

    // A new set of interop images (a new generation for the caller): frames in the old ones are
    // dropped. Engine thread, m held (the caller reads the image list). The slot count does not
    // change, so Slot pointers stay valid.
    bool restartInteropLocked(cpvk::Interop::Mode mode, int width, int height, int format, std::string &err) {
        interopActive = false;
        const bool ok = interop->reset(mode, queueFrames, width, height, format, err);
        slots.assign(static_cast<size_t>(queueFrames), Slot{});
        cv.notify_all();
        if (!ok)
            return false;
        interopActive = true;
        interopDirect = mode == cpvk::Interop::Mode::Direct;
        ++interopGeneration;
        if (interopDirect)
            logMessage(CPVK_LOG_INFO, "OpenGL interop: libplacebo's %dx%d output frames shared in video memory, no copy (generation %u)",
                       width, height, interopGeneration);
        else
            logMessage(CPVK_LOG_INFO, "OpenGL interop: %d images %dx%d in video memory, frames copied (generation %u)",
                       queueFrames, width, height, interopGeneration);
        return true;
    }

    // (Re)starts the interop images for this output, on the engine thread: libplacebo's output
    // frames shared directly, unless they could not be before (then copies into images of our
    // own). On failure the player falls back to host memory frames for good.
    void setupInterop(int width, int height, int format) {
        if (interopActive && interop && interop->width() == width && interop->height() == height
            && interop->pixelFormat() == format)
            return;
        std::string err;
        if (!interop) {
            interop = std::make_unique<cpvk::Interop>();
            if (!interop->init(vkDevice, uuid, err)) {
                logMessage(CPVK_LOG_WARNING, "OpenGL interop unavailable (%s): frames go through host memory", err.c_str());
                interop.reset();
                interopFailed = true;
                return;
            }
        }
        std::lock_guard<std::mutex> lock(m);
        const auto mode = interopCopyOnly ? cpvk::Interop::Mode::Copy : cpvk::Interop::Mode::Direct;
        if (!restartInteropLocked(mode, width, height, format, err)) {
            logMessage(CPVK_LOG_WARNING, "OpenGL interop images failed (%s): frames go through host memory", err.c_str());
            interop.reset();
            interopFailed = true;
        }
    }

    // Engine thread: takes the images of returned (direct interop) frames back from OpenGL, so
    // they go back to libplacebo's pool.
    void processReturns() {
        struct Work {
            size_t slot;
            int image;
            bool glUsed;
        };
        std::vector<Work> work;
        {
            std::lock_guard<std::mutex> lock(m);
            for (size_t i = 0; i < slots.size(); ++i) {
                if (slots[i].state == Slot::Returning) {
                    slots[i].state = Slot::Reclaiming;
                    work.push_back({i, slots[i].image, slots[i].glUsed});
                }
            }
        }
        if (work.empty())
            return;
        // Only this thread replaces the images, so they stay valid outside the lock.
        for (const Work &w : work)
            interop->reclaim(w.image, w.glUsed);
        std::lock_guard<std::mutex> lock(m);
        for (const Work &w : work) {
            Slot &s = slots[w.slot];
            if (s.state == Slot::Reclaiming) {
                s.state = Slot::Free;
                s.image = -1;
            }
        }
        cv.notify_all();
    }

    // A delivered slot becomes Ready, unless the timeline moved on meanwhile. Needs m.
    void markDelivered(Slot *slot, const Tag &tag) {
        if (slot->state == Slot::Writing && tag.serial == serial && !seekRequested) {
            slot->state = Slot::Ready;
            slot->seq = nextSeq++;
            slot->serial = tag.serial;
            slot->gen = tag.gen;
            slot->pts = tag.pts;
            if (!opened) {
                opened = true;
                logMessage(CPVK_LOG_INFO, "First frame ready (%s, %s decoding, %s)", codec.c_str(),
                           hw ? "Vulkan" : "software", interopActive ? "OpenGL interop" : "host memory");
            }
        } else if (slot->state == Slot::Writing) {
            retireSlot(*slot, false);
        }
        cv.notify_all();
    }

    // Interop: hands a Vulkan frame to OpenGL in a free slot, as is (direct) or blitted into the
    // slot's image (copy). Blocks while all slots are in use. Returns false when aborting.
    bool deliverInterop(const AVFrame *frame, const Tag &tag) {
        Slot *slot = nullptr;
        int index = -1; // copy: the slot's image
        bool direct = false;
        bool waitReady = false;
        bool waitDone = false;
        for (;;) {
            processReturns(); // frees slots (and pool images) the caller is done with
            std::unique_lock<std::mutex> lock(m);
            if (aborting())
                return false;
            if (tag.serial != serial || seekRequested || !interopActive)
                return true; // stale: dropped
            if (hasReturns())
                continue;
            for (Slot &s : slots) {
                if (s.state == Slot::Free) {
                    slot = &s;
                    break;
                }
            }
            if (slot) {
                if (frame->format != AV_PIX_FMT_VULKAN || frame->width != outWidth || frame->height != outHeight) {
                    logMessage(CPVK_LOG_ERROR, "Unexpected interop frame %dx%d %s", frame->width, frame->height,
                               av_get_pix_fmt_name(static_cast<AVPixelFormat>(frame->format)));
                    return true;
                }
                slot->state = Slot::Writing;
                index = static_cast<int>(slot - slots.data());
                direct = interopDirect;
                break;
            }
            cv.wait(lock);
        }

        std::string err;
        if (direct) {
            int image = -1;
            bool toCopy = false;
            {
                std::lock_guard<std::mutex> lock(m); // the caller reads the image list
                auto lookup = interop->directImage(frame, image, err);
                if (lookup == cpvk::Interop::Lookup::NewPool) {
                    // A new filter graph renders into a pool of its own.
                    if (restartInteropLocked(cpvk::Interop::Mode::Direct, outWidth, outHeight, outFormat, err)) {
                        slot->state = Slot::Writing;
                        lookup = interop->directImage(frame, image, err);
                    } else {
                        lookup = cpvk::Interop::Lookup::Unsupported;
                    }
                }
                if (lookup == cpvk::Interop::Lookup::Unsupported) {
                    logMessage(CPVK_LOG_WARNING, "libplacebo's output frames cannot be shared with OpenGL (%s): copying them",
                               err.c_str());
                    interopCopyOnly = true;
                    if (!restartInteropLocked(cpvk::Interop::Mode::Copy, outWidth, outHeight, outFormat, err)) {
                        failLocked("OpenGL interop images failed: " + err);
                        return false;
                    }
                    slot->state = Slot::Writing;
                    toCopy = true;
                } else if (lookup == cpvk::Interop::Lookup::Error) {
                    logMessage(CPVK_LOG_ERROR, "%s", err.c_str());
                    slot->state = Slot::Free;
                    cv.notify_all();
                    return true;
                }
            }
            if (!toCopy) {
                const bool ok = interop->share(image, frame, err);
                std::lock_guard<std::mutex> lock(m);
                if (!ok) {
                    logMessage(CPVK_LOG_ERROR, "%s", err.c_str());
                    slot->state = Slot::Free;
                    cv.notify_all();
                    return true;
                }
                slot->image = image;
                markDelivered(slot, tag);
                return true;
            }
        } else {
            std::lock_guard<std::mutex> lock(m);
            waitReady = slot->readyPending;
            waitDone = slot->donePending;
            slot->readyPending = false;
            slot->donePending = false;
        }

        const bool ok = interop->blit(index, frame, waitReady, waitDone, err);
        std::lock_guard<std::mutex> lock(m);
        if (!ok) {
            logMessage(CPVK_LOG_ERROR, "%s", err.c_str());
            slot->state = Slot::Free;
            cv.notify_all();
            return true;
        }
        slot->image = index;
        slot->readyPending = true; // until the caller acquires the frame (and waits for it)
        markDelivered(slot, tag);
        return true;
    }

    // Copies a filtered frame into a free slot. Blocks while all slots are in use.
    // Returns false when the file is being aborted.
    bool deliver(const AVFrame *frame, const Tag &tag) {
        if (frame->format == AV_PIX_FMT_VULKAN)
            return deliverInterop(frame, tag);
        {
            std::lock_guard<std::mutex> lock(m);
            if (interopActive)
                return true; // host frame from a graph of before the interop images: dropped
        }
        Slot *slot = nullptr;
        uint8_t *dst = nullptr;
        int h = 0;
        int rowBytes = 0;
        {
            std::unique_lock<std::mutex> lock(m);
            const size_t needed = static_cast<size_t>(stride) * outHeight;
            for (;;) {
                if (aborting())
                    return false;
                if (tag.serial != serial || seekRequested)
                    return true; // stale: dropped
                for (Slot &s : slots) {
                    if (s.state == Slot::Free && s.mem && s.capacity >= needed) {
                        slot = &s;
                        break;
                    }
                }
                if (slot)
                    break;
                cv.wait(lock);
            }
            if (frame->width != outWidth || frame->height != outHeight || frame->format != avFormatFor(outFormat)
                || !frame->data[0] || frame->linesize[0] < stride) {
                logMessage(CPVK_LOG_ERROR, "Unexpected output frame %dx%d %s", frame->width, frame->height,
                           av_get_pix_fmt_name(static_cast<AVPixelFormat>(frame->format)));
                return true;
            }
            slot->state = Slot::Writing;
            dst = slot->mem;
            h = outHeight;
            rowBytes = stride;
        }

        // Rows bottom-up for OpenGL. Large frames (8K) are copied in parallel strips.
        const uint8_t *src = frame->data[0];
        const int srcStride = frame->linesize[0];
        const int strips = std::clamp(h / 256, 1, 16);
        std::vector<int> stripIds(static_cast<size_t>(strips));
        std::iota(stripIds.begin(), stripIds.end(), 0);
        std::for_each(std::execution::par, stripIds.begin(), stripIds.end(), [&](int strip) {
            const int y0 = h * strip / strips;
            const int y1 = h * (strip + 1) / strips;
            for (int y = y0; y < y1; ++y)
                std::memcpy(dst + static_cast<size_t>(h - 1 - y) * rowBytes,
                            src + static_cast<ptrdiff_t>(y) * srcStride, static_cast<size_t>(rowBytes));
        });

        std::lock_guard<std::mutex> lock(m);
        markDelivered(slot, tag);
        return true;
    }

    static int interruptCallback(void *opaque) {
        return static_cast<cpvk_player *>(opaque)->abortIo.load() ? 1 : 0;
    }

    void runFile(const std::string &path) {
        std::string err;
        // One Vulkan device for the life of the player: libplacebo always needs it (also for
        // software decoding), and the interop images live on it.
        if (!vkDevice) {
            vkDevice = acquireVulkanDevice(this->device, err);
            if (!vkDevice) {
                fail(err);
                return;
            }
        }
        AVBufferRef *device = hwDecode ? vkDevice : nullptr;
        AVBufferRef *filterDevice = vkDevice;

        Source source;
        source.bytesCounter = &bytesRead;
        if (!source.open(path, AVIOInterruptCB{&cpvk_player::interruptCallback, this}, device, threads, err)) {
            fail(err);
            return;
        }
        source.countRead(); // the header
        uint32_t mySerial = 0;
        {
            std::lock_guard<std::mutex> lock(m);
            if (aborting())
                return; // the status belongs to the next file already (cpvk_seek uses its duration)
            duration = source.duration;
            fps = source.fps;
            frameDur = source.frameDur;
            hw = source.hw;
            codec = source.codecName;
            mySerial = serial;
        }
        computeOutput(source.fmt->streams[source.stream], source.fmt);
        logMessage(CPVK_LOG_INFO, "Opened %s: %s %dx%d, %.3f fps, %.2f s, %s decoding -> %dx%d, read-ahead %zu MB",
                   path.c_str(), source.codecName.c_str(), source.dec->width, source.dec->height, source.fps,
                   source.duration, source.hw ? "Vulkan" : "software", outWidth, outHeight, readAheadBytes >> 20);
        source.startReader(readAheadBytes); // from here on only the reader touches source.fmt

        Graph graph;
        std::deque<Tag> tags;
        int64_t synth = 0;
        uint32_t gen = 0;
        double discardBefore = 0.0;
        double lastEnd = 0.0;
        int genFrames = 0;
        bool genFromSeek = false; // this generation starts at a seek target, not a loop start
        bool decodeEof = false;
        AVFrame *frame = av_frame_alloc();
        AVFrame *out = av_frame_alloc();
        // The newest frame skipped on the way to a seek target: the last frame of the video when
        // the target is past it (a header duration longer than the video).
        AVFrame *skipped = av_frame_alloc();
        std::unique_ptr<AVFrame, void (*)(AVFrame *)> frameGuard(frame, [](AVFrame *f) { av_frame_free(&f); });
        std::unique_ptr<AVFrame, void (*)(AVFrame *)> outGuard(out, [](AVFrame *f) { av_frame_free(&f); });
        std::unique_ptr<AVFrame, void (*)(AVFrame *)> skippedGuard(skipped, [](AVFrame *f) { av_frame_free(&f); });

        // Pulls everything the graph has ready. Returns false when aborting.
        auto drainGraph = [&]() -> bool {
            for (;;) {
                const int ret = av_buffersink_get_frame(graph.sink, out);
                if (ret == AVERROR(EAGAIN) || ret == AVERROR_EOF)
                    return true;
                if (ret < 0) {
                    fail("Filter graph error: " + avError(ret));
                    return false;
                }
                const int64_t pts = av_rescale_q(out->pts, av_buffersink_get_time_base(graph.sink), AVRational{1, 1000000});
                while (!tags.empty() && tags.front().synth < pts)
                    tags.pop_front();
                if (!tags.empty() && tags.front().synth == pts) {
                    const Tag tag = tags.front();
                    tags.pop_front();
                    if (!deliver(out, tag)) {
                        av_frame_unref(out);
                        return false;
                    }
                }
                av_frame_unref(out);
            }
        };

        // Starts the next loop generation at the loop start. Returns false to stop looping.
        auto loopRestart = [&](double endPts) -> bool {
            double start;
            {
                std::lock_guard<std::mutex> lock(m);
                start = loopEnabled ? loopA : 0.0;
                if (genFrames == 0) {
                    if (!genFromSeek) {
                        logMessage(CPVK_LOG_WARNING, "Empty loop range, playback stops");
                        return false;
                    }
                    // A seek at or past the end of the video (or the B point) has no frame to
                    // show: this generation starts over at the loop start instead, as a clock
                    // passing the end would. A second empty pass stops (genFromSeek is cleared).
                    logMessage(CPVK_LOG_INFO, "Seek target %.3f s past the end, looping to %.3f s", discardBefore,
                               start);
                    genFromSeek = false;
                    gens[gen].start = start;
                    if (clockWaiting && clockGen == gen && mySerial == serial && !seekRequested)
                        clockPos = start;
                } else {
                    gens[gen].end = endPts;
                    ++gen;
                    gens[gen].start = start;
                    genFromSeek = false;
                }
            }
            discardBefore = start;
            lastEnd = start;
            genFrames = 0;
            source.seek(start);
            return true;
        };

        for (;;) {
            bool loopMode;
            bool abLoop;
            double b;
            bool doSeek = false;
            processReturns();
            {
                std::unique_lock<std::mutex> lock(m);
                if (decodeEof) {
                    // Idle at the end; frames the caller hands back still go back to the pool.
                    cv.wait(lock, [&] { return aborting() || seekRequested || hasReturns(); });
                    if (!aborting() && !seekRequested)
                        continue;
                }
                if (aborting())
                    break;
                if (seekRequested) {
                    seekRequested = false;
                    mySerial = serial;
                    gen = 0;
                    genFrames = 0;
                    genFromSeek = true;
                    discardBefore = std::max(0.0, seekTarget);
                    lastEnd = discardBefore; // not the end of frames before the seek
                    decodeEof = false;
                    doSeek = true;
                }
                loopMode = eofMode == CPVK_EOF_LOOP;
                abLoop = loopMode && loopEnabled && loopB > loopA;
                b = loopB;
            }
            if (doSeek) {
                av_frame_unref(skipped);
                // Outside the lock: the render thread keeps presenting meanwhile.
                source.seek(discardBefore);
                // A graph that got EOF must be rebuilt; frames still inside an open graph
                // come out with the old serial and are dropped.
                if (graph.closed)
                    graph.reset();
            }

            // Behind the clock (a slow node, a clock nudge): frames that end before it would be
            // decoded, filtered and blitted only to be dropped, which keeps the decoder behind.
            // Only while the clock runs in this generation (not up to a seek target).
            double skipBefore = -1.0;
            if (source.intraOnly && discardBefore <= 0.0) {
                std::lock_guard<std::mutex> lock(m);
                if (!paused && !clockWaiting && !clockEof && clockGen == gen && mySerial == serial && !seekRequested)
                    skipBefore = abLoop ? std::min(clockNow(), b) : clockNow();
            }
            int ret = source.next(frame, skipBefore);
            if (source.skippedFrames > 0) {
                genFrames += static_cast<int>(source.skippedFrames);
                lastEnd = std::max(lastEnd, source.skippedEnd);
                std::lock_guard<std::mutex> lock(m);
                dropped += source.skippedFrames;
                source.skippedFrames = 0;
            }
            if (ret == AVERROR_EOF && genFrames == 0 && genFromSeek && skipped->buf[0]) {
                // The seek target is past the last frame, which was skipped on the way.
                const double end = std::max(0.0, source.ptsSeconds(skipped)) + source.durationSeconds(skipped);
                {
                    std::lock_guard<std::mutex> lock(m);
                    if (mySerial == serial && std::abs(duration - end) > 1e-3) {
                        logMessage(CPVK_LOG_INFO, "Video ends at %.3f s (header: %.3f s)", end, duration);
                        duration = end;
                    }
                }
                if (!loopMode) {
                    // Hold the last frame, as at a normal end (loop mode restarts below).
                    av_frame_move_ref(frame, skipped);
                    discardBefore = 0.0;
                    ret = 0;
                }
                av_frame_unref(skipped);
            }
            if (ret == AVERROR_EOF) {
                if (genFrames > 0) {
                    // Decoded to the end: the real length of the video, for seeks and loops.
                    std::lock_guard<std::mutex> lock(m);
                    if (mySerial == serial && std::abs(duration - lastEnd) > 1e-3) {
                        logMessage(CPVK_LOG_INFO, "Video ends at %.3f s (header: %.3f s)", lastEnd, duration);
                        duration = lastEnd;
                    }
                }
                if (loopMode) {
                    if (loopRestart(lastEnd))
                        continue;
                }
                // End of file: flush the frames libplacebo still holds, then wait for a seek.
                if (graph.graph && !graph.closed) {
                    (void)av_buffersrc_add_frame_flags(graph.src, nullptr, 0); // EOF; nothing to do on failure
                    graph.closed = true;
                    if (!drainGraph())
                        break;
                }
                std::lock_guard<std::mutex> lock(m);
                gens[gen].end = lastEnd;
                decodeEof = true;
                // Not after an empty loop range (loopRestart() above): restarting it would not end.
                if (!loopMode && mySerial == serial)
                    decoderAtEnd = true;
                continue;
            }
            if (ret < 0) {
                // AVERROR_EXIT: reading was interrupted for another file or close, not a failure.
                if (ret != AVERROR_EXIT)
                    fail("Decoding failed: " + avError(ret));
                break;
            }

            const double pts = source.ptsSeconds(frame);
            const double dur = source.durationSeconds(frame);
            const double framePts = pts >= 0.0 ? pts : lastEnd;
            if (source.hw && !frame->hw_frames_ctx) {
                // The Vulkan decoder did not take this stream (e.g. a profile it lacks): decode
                // on the CPU with all cores rather than the single thread meant for the GPU.
                logMessage(CPVK_LOG_WARNING, "%s: no Vulkan decoding for this stream, decoding on the CPU",
                           source.codecName.c_str());
                av_frame_unref(frame);
                av_frame_unref(skipped);
                if (!source.openDecoder(nullptr, err)) {
                    fail(err);
                    break;
                }
                discardBefore = std::max(discardBefore, std::max(0.0, framePts));
                source.seek(discardBefore);
                continue;
            }
            if (framePts + dur <= discardBefore + 1e-6) {
                av_frame_unref(skipped);
                av_frame_move_ref(skipped, frame);
                continue; // decoded up to an accurate seek target
            }
            av_frame_unref(skipped);
            if (abLoop && framePts >= b) {
                av_frame_unref(frame);
                if (loopRestart(b))
                    continue;
                std::lock_guard<std::mutex> lock(m);
                gens[gen].end = b;
                decodeEof = true;
                continue;
            }
            discardBefore = 0.0;
            lastEnd = framePts + dur;
            ++genFrames;

            if (!graph.matches(frame)) {
                if (graph.graph && !graph.closed)
                    logMessage(CPVK_LOG_INFO, "Input changed, rebuilding filter graph");
                AVPixelFormat outFmt;
                int ow;
                int oh;
                bool vulkanOut;
                {
                    std::lock_guard<std::mutex> lock(m);
                    outFmt = avFormatFor(outFormat);
                    ow = outWidth;
                    oh = outHeight;
                    vulkanOut = interopActive;
                }
                tags.clear();
                if (!graph.build(frame, filterDevice, ow, oh, outFmt, preFilters, placeboOptions, shaderCache, vulkanOut,
                                 err)) {
                    av_frame_unref(frame);
                    fail(err);
                    break;
                }
                // The decoder may fall back to software for profiles its Vulkan path lacks.
                std::lock_guard<std::mutex> lock(m);
                hw = frame->hw_frames_ctx != nullptr;
            }

            synth += std::max<int64_t>(1, static_cast<int64_t>(std::llround(dur * 1e6)));
            tags.push_back(Tag{synth, mySerial, gen, framePts});
            frame->pts = synth;
            frame->duration = std::max<int64_t>(1, static_cast<int64_t>(std::llround(dur * 1e6)));
            ret = av_buffersrc_add_frame_flags(graph.src, frame, AV_BUFFERSRC_FLAG_KEEP_REF);
            av_frame_unref(frame);
            if (ret < 0) {
                fail("Could not filter frame: " + avError(ret));
                break;
            }
            if (!drainGraph())
                break;
        }

        // Leaving this file: queued frames are invalid. An acquired frame stays the caller's.
        {
            std::lock_guard<std::mutex> lock(m);
            freeReadySlots();
            cv.notify_all();
        }
        processReturns();
    }
};

// ---------------------------------------------------------------------------------------------
// C API

extern "C" {

CPVK_API int CPVK_CALL cpvk_abi_version(void) {
    return CPVK_ABI_VERSION;
}

CPVK_API const char *CPVK_CALL cpvk_version_string(void) {
    static std::string version;
    static std::once_flag once;
    std::call_once(once, [] {
        version = std::string("FFmpeg ") + av_version_info();
        const char *config = avfilter_configuration();
        version += std::strstr(config, "--enable-libplacebo") ? ", libplacebo" : ", NO libplacebo";
        version += std::strstr(avutil_configuration(), "--enable-vulkan") ? ", Vulkan" : ", NO Vulkan";
    });
    return version.c_str();
}

CPVK_API void CPVK_CALL cpvk_set_log_callback(cpvk_log_fn fn, void *user, int level) {
    {
        std::lock_guard<std::mutex> lock(g_logMutex);
        g_logFn = fn;
        g_logUser = user;
        g_logLevel = level;
    }
    static const int avLevels[] = {AV_LOG_ERROR, AV_LOG_WARNING, AV_LOG_INFO, AV_LOG_VERBOSE};
    av_log_set_level(avLevels[std::clamp(level, 0, 3)]);
    av_log_set_callback(fn ? &avLogCallback : &av_log_default_callback);
}

CPVK_API int CPVK_CALL cpvk_probe(const char *path, cpvk_media_info *info) {
    if (!path || !info)
        return -1;
    const uint32_t size = info->struct_size;
    std::memset(info, 0, sizeof(*info));
    info->struct_size = size;

    AVFormatContext *fmt = nullptr;
    if (avformat_open_input(&fmt, path, nullptr, nullptr) < 0)
        return -2;
    std::unique_ptr<AVFormatContext *, void (*)(AVFormatContext **)> guard(&fmt, avformat_close_input);

    int stream = av_find_best_stream(fmt, AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0);
    if (stream < 0 || fmt->streams[stream]->codecpar->codec_id == AV_CODEC_ID_NONE
        || fmt->streams[stream]->codecpar->width <= 0) {
        // Containers without full headers (elementary streams): read a few packets.
        if (avformat_find_stream_info(fmt, nullptr) < 0)
            return -3;
        stream = av_find_best_stream(fmt, AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0);
    }
    if (stream < 0)
        return -4;

    const AVStream *st = fmt->streams[stream];
    const AVCodecParameters *par = st->codecpar;
    copyString(info->codec, sizeof(info->codec), avcodec_get_name(par->codec_id));
    copyString(info->profile, sizeof(info->profile), avcodec_profile_name(par->codec_id, par->profile));
    copyString(info->pix_fmt, sizeof(info->pix_fmt), av_get_pix_fmt_name(static_cast<AVPixelFormat>(par->format)));
    copyString(info->color_primaries, sizeof(info->color_primaries), av_color_primaries_name(par->color_primaries));
    copyString(info->color_trc, sizeof(info->color_trc), av_color_transfer_name(par->color_trc));
    copyString(info->color_space, sizeof(info->color_space), av_color_space_name(par->color_space));
    info->width = par->width;
    info->height = par->height;
    const AVRational rate = st->avg_frame_rate.num > 0 ? st->avg_frame_rate : st->r_frame_rate;
    info->fps = rate.num > 0 && rate.den > 0 ? av_q2d(rate) : 0.0;
    if (st->duration > 0)
        info->duration = static_cast<double>(st->duration) * av_q2d(st->time_base);
    else if (fmt->duration > 0)
        info->duration = static_cast<double>(fmt->duration) / AV_TIME_BASE;
    const AVCodec *codec = avcodec_find_decoder(par->codec_id);
    info->hw_decode_supported = codec && decoderHasVulkanHwaccel(codec) ? 1 : 0;
    return 0;
}

CPVK_API cpvk_player *CPVK_CALL cpvk_create(const cpvk_config *config) {
    if (!runtimeMatchesHeaders())
        return nullptr; // C-Play plays the file on mpv instead
    auto *p = new (std::nothrow) cpvk_player();
    if (!p)
        return nullptr;
    if (config) {
        p->device = config->vulkan_device ? config->vulkan_device : "";
        p->hwDecode = config->hw_decode != 0;
        p->pixelFormat = std::clamp(config->pixel_format, 0, static_cast<int>(CPVK_FMT_RGB10A2));
        p->maxWidth = std::max(0, config->max_width);
        p->maxHeight = std::max(0, config->max_height);
        p->placeboOptions = config->placebo_options ? config->placebo_options : "";
        p->preFilters = config->pre_filters ? config->pre_filters : "";
        p->threads = std::max(0, config->decode_threads);
        p->queueFrames = config->queue_frames > 0 ? std::clamp(config->queue_frames, 2, 16) : 4;
        p->shaderCache = config->shader_cache ? config->shader_cache : "";
        p->externalOnly = config->external_buffers != 0;
        p->externalBuffers = p->externalOnly;
        p->gpuInterop = config->gpu_interop != 0;
        std::memcpy(p->uuid, config->device_uuid, sizeof(p->uuid));
        // Fields added later are read only when the caller's struct has them.
        if (config->struct_size >= offsetof(cpvk_config, read_ahead_mb) + sizeof(config->read_ahead_mb)) {
            const int mb = config->read_ahead_mb;
            if (mb < 0)
                p->readAheadBytes = 0;
            else if (mb > 0)
                p->readAheadBytes = static_cast<size_t>(std::min(mb, 16384)) << 20;
        }
        if (p->device.empty()) {
            // The Vulkan device of the OpenGL GPU, so OpenGL can import the images.
            const int index = cpvk::findVulkanDeviceIndex(p->uuid);
            if (index >= 0) {
                p->device = std::to_string(index);
                logMessage(CPVK_LOG_INFO, "Using Vulkan device %d (the OpenGL device)", index);
            }
        }
    }
    p->worker = std::thread([p] {
        try {
            p->run();
        } catch (const std::exception &e) {
            logMessage(CPVK_LOG_ERROR, "The player stopped because of an error: %s", e.what());
        }
    });
    return p;
}

CPVK_API void CPVK_CALL cpvk_destroy(cpvk_player *p) {
    if (!p)
        return;
    {
        std::lock_guard<std::mutex> lock(p->m);
        p->quit = true;
        p->abortIo = true;
    }
    p->cv.notify_all();
    if (p->worker.joinable())
        p->worker.join();
    for (auto &s : p->slots) {
        if (s.owned)
            alignedFree(s.mem);
    }
    p->interop.reset(); // waits for its blits; OpenGL imports keep their own references
    av_buffer_unref(&p->vkDevice);
    delete p;
}

CPVK_API int CPVK_CALL cpvk_open(cpvk_player *p, const char *path) {
    if (!p || !path || !*path)
        return -1;
    {
        std::lock_guard<std::mutex> lock(p->m);
        p->pendingPath = path;
        p->pendingOpen = true;
        p->closeRequested = false;
        p->abortIo = true; // interrupts blocking I/O of the current file
        p->opened = false;
        p->failed = false;
        p->error.clear();
        p->codec.clear();
        p->paused = true;
        p->duration = 0.0;
        p->presented = 0;
        p->dropped = 0;
        p->bytesRead = 0;
        p->outWidth = 0; // unknown until the engine opened the file
        p->outHeight = 0;
        p->stride = 0;
        p->restartTimeline(0.0);
        p->seekRequested = false; // the new file starts at 0 by itself
    }
    p->cv.notify_all();
    return 0;
}

CPVK_API void CPVK_CALL cpvk_close(cpvk_player *p) {
    if (!p)
        return;
    {
        std::lock_guard<std::mutex> lock(p->m);
        p->pendingOpen = false;
        p->closeRequested = true;
        p->abortIo = true;
        p->opened = false;
        p->failed = false;
        p->error.clear();
        p->paused = true;
        p->restartTimeline(0.0);
        p->seekRequested = false;
    }
    p->cv.notify_all();
}

CPVK_API void CPVK_CALL cpvk_set_output_buffers(cpvk_player *p, int count, void *const *buffers, size_t bytesEach) {
    if (!p)
        return;
    std::unique_lock<std::mutex> lock(p->m);
    if (p->interopActive)
        return; // frames stay in video memory
    p->cv.wait(lock, [&] {
        return std::none_of(p->slots.begin(), p->slots.end(),
                            [](const cpvk_player::Slot &s) { return s.state == cpvk_player::Slot::Writing; });
    });
    bool hadQueued = false;
    for (auto &s : p->slots) {
        hadQueued = hadQueued || s.state == cpvk_player::Slot::Ready;
        if (s.owned)
            alignedFree(s.mem);
    }
    p->slots.clear();
    if (count > 0 && buffers) {
        p->externalBuffers = true;
        p->slots.resize(static_cast<size_t>(count));
        for (int i = 0; i < count; ++i) {
            p->slots[static_cast<size_t>(i)].mem = static_cast<uint8_t *>(buffers[i]);
            p->slots[static_cast<size_t>(i)].capacity = bytesEach;
        }
    } else if (count == 0 && p->externalOnly) {
        // The caller's buffers went away: wait for new ones (deliver() blocks meanwhile).
        p->externalBuffers = true;
    } else if (count == 0) {
        p->externalBuffers = false;
        const size_t needed = static_cast<size_t>(p->stride) * p->outHeight;
        p->slots.resize(static_cast<size_t>(p->queueFrames));
        if (needed > 0) {
            for (auto &s : p->slots) {
                s.mem = static_cast<uint8_t *>(alignedAlloc(needed));
                s.capacity = s.mem ? needed : 0;
                s.owned = true;
            }
        }
    }
    // Frames lost with the old memory are decoded again from the current position.
    if (hadQueued) {
        p->updateClock();
        const bool wasPaused = p->paused;
        p->restartTimeline(p->clockPos);
        p->paused = wasPaused;
    }
    p->cv.notify_all();
}

CPVK_API void CPVK_CALL cpvk_set_paused(cpvk_player *p, int paused) {
    if (!p)
        return;
    std::lock_guard<std::mutex> lock(p->m);
    p->updateClock();
    p->paused = paused != 0;
    p->clockBase = secondsNow();
    if (!p->paused)
        p->pausedSeekTarget = -1.0;
}

CPVK_API void CPVK_CALL cpvk_seek(cpvk_player *p, double position) {
    if (!p)
        return;
    {
        std::lock_guard<std::mutex> lock(p->m);
        double target = std::max(0.0, position);
        if (p->duration > 0.0)
            target = std::min(target, std::max(0.0, p->duration - p->frameDur));
        // Paused at this very target already (decoding it or showing it): nothing to do.
        if (p->paused && p->pausedSeekTarget >= 0.0 && std::abs(target - p->pausedSeekTarget) < 1e-6)
            return;
        p->restartTimeline(target);
        if (p->paused)
            p->pausedSeekTarget = target;
    }
    p->cv.notify_all();
}

CPVK_API void CPVK_CALL cpvk_adjust_clock(cpvk_player *p, double delta) {
    if (!p)
        return;
    std::lock_guard<std::mutex> lock(p->m);
    p->pausedSeekTarget = -1.0;
    p->updateClock();
    p->clockPos = std::max(0.0, p->clockPos + delta);
}

CPVK_API void CPVK_CALL cpvk_set_speed(cpvk_player *p, double speed) {
    if (!p)
        return;
    std::lock_guard<std::mutex> lock(p->m);
    p->updateClock();
    p->speed = std::clamp(speed, 0.01, 100.0);
}

CPVK_API void CPVK_CALL cpvk_set_eof_mode(cpvk_player *p, int mode) {
    if (!p)
        return;
    std::lock_guard<std::mutex> lock(p->m);
    p->eofMode = std::clamp(mode, 0, 2);
}

CPVK_API void CPVK_CALL cpvk_set_loop_range(cpvk_player *p, double a, double b, int enabled) {
    if (!p)
        return;
    std::lock_guard<std::mutex> lock(p->m);
    p->loopA = std::max(0.0, a);
    p->loopB = b;
    p->loopEnabled = enabled != 0 && b > a;
}

CPVK_API int CPVK_CALL cpvk_acquire_frame(cpvk_player *p, cpvk_frame *frame) {
    if (!p || !frame)
        return 0;
    std::lock_guard<std::mutex> lock(p->m);
    bool freed = false;
    using Slot = cpvk_player::Slot;

    // Stale frames of an older timeline.
    for (Slot &s : p->slots) {
        if (s.state == Slot::Ready && s.serial != p->serial) {
            p->retireSlot(s, false);
            freed = true;
        }
    }

    // Start the clock at the first frame of a new timeline.
    if (p->clockWaiting) {
        const Slot *first = nullptr;
        for (const Slot &s : p->slots) {
            if (s.state == Slot::Ready && s.gen == p->clockGen && (!first || s.seq < first->seq))
                first = &s;
        }
        if (first) {
            if (first->pts > p->clockPos)
                p->clockPos = first->pts;
            p->clockWaiting = false;
            p->clockBase = secondsNow();
        }
    }
    p->updateClock();

    // Keep the 1 ms early allowance. When a render tick arrives just before
    // that cutoff, the next tick can have two frames due despite a full queue.
    const double previousPoll = p->lastAcquireClock;
    p->lastAcquireClock = p->clockPos;
    const double due = p->clockPos + cplay::vkengine::earlyAllowance;
    std::vector<Slot *> ready;
    for (Slot &s : p->slots) {
        if (s.state == Slot::Ready)
            ready.push_back(&s);
    }
    std::sort(ready.begin(), ready.end(), [](const Slot *a, const Slot *b) { return a->seq < b->seq; });
    Slot *best = nullptr;
    for (Slot *s : ready) {
        if (s->gen < p->clockGen) {
            p->retireSlot(*s, false);
            ++p->dropped;
            freed = true;
        } else if (s->gen == p->clockGen && s->pts <= due) {
            if (best) {
                if (!freed && !p->paused && !p->clockEof && p->fps > 0.0 &&
                    cplay::vkengine::keepEarlierFrame(p->clockPos, previousPoll, p->frameDur, best->pts, s->pts))
                    continue;
                p->retireSlot(*best, false);
                ++p->dropped;
                freed = true;
            }
            best = s;
        }
    }
    if (freed)
        p->cv.notify_all();
    if (!best)
        return 0;

    best->state = Slot::Acquired;
    ++p->presented;
    const int index = static_cast<int>(best - p->slots.data());
    if (p->interopActive) {
        // The caller waits for the ready semaphore now.
        best->readyPending = false;
        frame->slot = static_cast<int>((p->interopGeneration & 0x7FFFFFu) << 8) | index;
        frame->interop_image = best->image;
        frame->data = nullptr;
    } else {
        frame->slot = index;
        frame->interop_image = -1;
        frame->data = best->mem;
    }
    frame->width = p->outWidth;
    frame->height = p->outHeight;
    frame->stride = p->stride;
    frame->pixel_format = p->outFormat;
    frame->pts = best->pts;
    return 1;
}

CPVK_API void CPVK_CALL cpvk_release_frame(cpvk_player *p, int slot) {
    if (!p)
        return;
    {
        std::lock_guard<std::mutex> lock(p->m);
        if (slot < 0)
            return;
        bool interopFrame = false;
        if (p->interopActive) {
            // Interop ids carry the generation: frames of replaced images are ignored.
            if (static_cast<uint32_t>(slot >> 8) != (p->interopGeneration & 0x7FFFFFu))
                return;
            slot &= 0xFF;
            interopFrame = true;
        }
        if (slot >= static_cast<int>(p->slots.size()))
            return;
        auto &s = p->slots[static_cast<size_t>(slot)];
        if (s.state == cpvk_player::Slot::Acquired) {
            // The caller signaled the done semaphore: consumed by the reclaim (direct) or the
            // next blit into the image (copy).
            p->retireSlot(s, interopFrame);
            s.donePending = interopFrame && !p->interopDirect;
        }
    }
    p->cv.notify_all();
}

CPVK_API int CPVK_CALL cpvk_get_interop_images(cpvk_player *p, uint32_t *generation, int *width, int *height,
                                               int *pixelFormat, cpvk_interop_image *images, int max) {
    if (!p)
        return 0;
    std::lock_guard<std::mutex> lock(p->m);
    if (!p->interopActive || !p->interop)
        return 0;
    if (generation)
        *generation = p->interopGeneration;
    if (width)
        *width = p->interop->width();
    if (height)
        *height = p->interop->height();
    if (pixelFormat)
        *pixelFormat = p->interop->pixelFormat();
    const auto &list = p->interop->images();
    const int count = std::min(max, static_cast<int>(list.size()));
    for (int i = 0; i < count && images; ++i) {
        images[i].memory_handle = list[static_cast<size_t>(i)].memoryHandle;
        images[i].memory_size = list[static_cast<size_t>(i)].size;
        images[i].dedicated = list[static_cast<size_t>(i)].dedicated ? 1 : 0;
        images[i].ready_semaphore = list[static_cast<size_t>(i)].readyHandle;
        images[i].done_semaphore = list[static_cast<size_t>(i)].doneHandle;
    }
    return count;
}

CPVK_API void CPVK_CALL cpvk_get_status(cpvk_player *p, cpvk_status *status) {
    if (!p || !status)
        return;
    // Callers built against an older header pass a shorter struct: fields past struct_size are
    // neither cleared nor written.
    const uint32_t size = status->struct_size;
    std::memset(status, 0, std::min<size_t>(size, sizeof(*status)));
    status->struct_size = size;
    if (size >= offsetof(cpvk_status, bytes_read) + sizeof(status->bytes_read))
        status->bytes_read = p->bytesRead.load(std::memory_order_relaxed);
    std::lock_guard<std::mutex> lock(p->m);
    p->updateClock();
    status->opened = p->opened ? 1 : 0;
    status->failed = p->failed ? 1 : 0;
    status->eof = p->clockEof ? 1 : 0;
    status->paused = p->paused ? 1 : 0;
    status->hw_decoding = p->hw ? 1 : 0;
    status->width = p->outWidth;
    status->height = p->outHeight;
    status->pixel_format = p->outFormat;
    status->stride = p->stride;
    status->position = p->clockPos;
    status->duration = p->duration;
    status->fps = p->fps;
    status->frames_presented = p->presented;
    status->frames_dropped = p->dropped;
    copyString(status->codec, sizeof(status->codec), p->codec.c_str());
    copyString(status->error, sizeof(status->error), p->error.c_str());
    status->interop = p->interopActive ? 1 : 0;
    status->interop_generation = p->interopGeneration;
}

} // extern "C"
