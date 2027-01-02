/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * C-Play Vulkan engine: the secondary compute/render playback engine.
 *
 * Built as its own DLL (cplay_vkengine.dll) against a separate FFmpeg tree that has Vulkan as
 * its only hwaccel and libplacebo enabled (e.g. FFmpeg 9.1). It plays the mezzanine codecs
 * without fixed-function decoders (APV, ProRes, ProRes RAW): Vulkan compute decoding, then the
 * libplacebo filter for colour management, tone mapping and scaling on the same Vulkan device.
 *
 * The primary engine (libmpv + its own FFmpeg) is untouched by this library. Both FFmpeg
 * runtimes are loaded side by side only because their DLL names differ (avcodec-59 vs
 * avcodec-63, ...) and this DLL is the only module importing the second one. Therefore this
 * header exposes no FFmpeg types: C-Play includes it without any FFmpeg headers, and loads the
 * DLL at runtime (see vkengineloader.h), so a missing DLL only disables the engine.
 *
 * Threading: every cpvk_player function may be called from any thread, but calls on one
 * player are expected from one thread at a time (C-Play: the render thread).
 */

#ifndef CPLAY_VKENGINE_H
#define CPLAY_VKENGINE_H

#include <stddef.h>
#include <stdint.h>

#ifdef _WIN32
#  ifdef CPVK_BUILDING_DLL
#    define CPVK_API __declspec(dllexport)
#  else
#    define CPVK_API __declspec(dllimport)
#  endif
#  define CPVK_CALL __cdecl
#else
#  define CPVK_API __attribute__((visibility("default")))
#  define CPVK_CALL
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* Bumped on any incompatible change of the functions or structs below. */
#define CPVK_ABI_VERSION 4

/* Output pixel formats. Frames are packed, 4 channels, rows bottom-up (OpenGL texture order). */
enum cpvk_pixel_format {
    /* RGB10A2 for sources of up to 10 bits without alpha (when the GPU supports it). Otherwise
     * RGBA16 with interop; without it RGBA16 up to 4096x4096 output pixels and 4 bytes per pixel
     * above (bandwidth): RGB10A2, or RGBA8 for sources with alpha. */
    CPVK_FMT_AUTO = 0,
    CPVK_FMT_RGBA8 = 1,   /* GL_RGBA8,   GL_RGBA / GL_UNSIGNED_BYTE   */
    CPVK_FMT_RGBA16 = 2,  /* GL_RGBA16,  GL_RGBA / GL_UNSIGNED_SHORT  */
    CPVK_FMT_RGBAF16 = 3, /* GL_RGBA16F, GL_RGBA / GL_HALF_FLOAT (HDR / extended range) */
    /* GL_RGB10_A2, GL_RGBA / GL_UNSIGNED_INT_2_10_10_10_REV: 10 bit colour in 4 bytes per pixel
     * (the bandwidth of RGBA8). R in the low bits; alpha is always opaque (3). */
    CPVK_FMT_RGB10A2 = 4
};

/* Same values as C-Play's eofMode. */
enum cpvk_eof_mode {
    CPVK_EOF_PAUSE = 0,    /* hold the last frame and report paused */
    CPVK_EOF_CONTINUE = 1, /* hold the last frame and report eof */
    CPVK_EOF_LOOP = 2      /* restart from the loop start (0 or the A point) */
};

enum cpvk_log_level {
    CPVK_LOG_ERROR = 0,
    CPVK_LOG_WARNING = 1,
    CPVK_LOG_INFO = 2,
    CPVK_LOG_DEBUG = 3
};

typedef void (CPVK_CALL *cpvk_log_fn)(void *user, int level, const char *message);

typedef struct cpvk_config {
    uint32_t struct_size;        /* sizeof(cpvk_config) */
    /* Vulkan device: NULL/"" = FFmpeg's choice (first discrete GPU), an index ("0") or a
     * device name. Should be the GPU that runs the OpenGL context. */
    const char *vulkan_device;
    int hw_decode;               /* 1 = Vulkan hwaccel when the decoder has one, 0 = software */
    int pixel_format;            /* enum cpvk_pixel_format */
    int max_width;               /* 0 = source size; else fit the output inside max_width x max_height */
    int max_height;
    /* Options for the libplacebo filter ("key=value:key=value"), appended after the defaults
     * (bt709 primaries/transfer, full range, bilinear chroma upsampling), so they override
     * them. E.g. "tonemapping=bt.2390:deband=1", or "upscaler=spline36" for sharper chroma at
     * the cost of an extra full-frame pass. */
    const char *placebo_options;
    /* Optional filters inserted before libplacebo on the decoded frames, e.g. "bwdif_vulkan". */
    const char *pre_filters;
    int decode_threads;          /* 0 = auto (software decoding only) */
    int queue_frames;            /* output frames buffered ahead of the clock, 2..16 (default 4) */
    const char *shader_cache;    /* libplacebo shader cache file, NULL/"" = none */
    /* 1 = output frames are only written into memory given by cpvk_set_output_buffers(): after
     * opening a file the engine waits until buffers of status.stride * status.height bytes are
     * set. 0 = engine owned memory (queue_frames slots) until cpvk_set_output_buffers(). */
    int external_buffers;
    /* 1 = GPU interop: frames stay in video memory, in exportable Vulkan images that OpenGL
     * imports (GL_EXT_memory_object_win32, GL_EXT_semaphore_win32), see
     * cpvk_get_interop_images(). These are libplacebo's output frames themselves (no copy), or
     * copies when those cannot be exported. Falls back to host memory frames when unavailable
     * (status.interop tells which path is active). */
    int gpu_interop;
    /* UUID of the OpenGL device (GL_DEVICE_UUID_EXT), all zero = unknown. Without
     * vulkan_device it selects the Vulkan device; interop is only enabled when they match. */
    uint8_t device_uuid[16];
    /* Packets read ahead of decoding by a reader thread, in MB: 0 = default (256), < 0 = no
     * reader thread (the decoding thread reads). Ignored when struct_size does not include it. */
    int read_ahead_mb;
} cpvk_config;

typedef struct cpvk_media_info {
    uint32_t struct_size;        /* sizeof(cpvk_media_info) */
    char codec[32];              /* FFmpeg codec name: "prores", "prores_raw", "apv", ... */
    char profile[64];
    char pix_fmt[32];
    char color_primaries[24];
    char color_trc[24];
    char color_space[24];
    int width;
    int height;
    double fps;
    double duration;             /* seconds, 0 when unknown */
    int hw_decode_supported;     /* the decoder has a Vulkan hwaccel */
} cpvk_media_info;

typedef struct cpvk_status {
    uint32_t struct_size;        /* sizeof(cpvk_status) */
    int opened;                  /* first frame decoded */
    int failed;                  /* open or decode failed, see error */
    int eof;                     /* the clock reached the end (pause/continue modes) */
    int paused;
    int hw_decoding;             /* frames come from the Vulkan hwaccel */
    int width;                   /* output frame size, 0 until known */
    int height;
    int pixel_format;            /* resolved enum cpvk_pixel_format */
    int stride;                  /* bytes per output row */
    double position;             /* playback clock, seconds */
    double duration;
    double fps;
    uint64_t frames_presented;
    uint64_t frames_dropped;     /* decoded but never presented (late) */
    char codec[32];
    char error[256];
    int interop;                 /* frames are delivered as interop images (no host memory) */
    uint32_t interop_generation; /* changes whenever the interop images are recreated */
    /* Appended within ABI 4: written only when struct_size covers it (older engines leave it 0). */
    uint64_t bytes_read;         /* read from the file since cpvk_open (all streams, seeks included) */
} cpvk_status;

/* One exported output image (interop). Handles are Win32 NT handles owned by the engine and
 * valid while the generation is current: import them, do not close them. */
typedef struct cpvk_interop_image {
    void *memory_handle;         /* GL_HANDLE_TYPE_OPAQUE_WIN32_EXT, optimal tiling, 1 mip level,
                                    the image at offset 0 */
    uint64_t memory_size;
    int dedicated;               /* GL_DEDICATED_MEMORY_OBJECT_EXT to set before importing */
    void *ready_semaphore;       /* binary: signaled by the engine when cpvk_acquire_frame() hands
                                    the image out. Wait for it (layout SHADER_READ_ONLY) before reading. */
    void *done_semaphore;        /* binary: signal it (layout SHADER_READ_ONLY) and flush when the
                                    image is no longer read, then call cpvk_release_frame(). */
} cpvk_interop_image;

typedef struct cpvk_frame {
    int slot;                    /* pass to cpvk_release_frame(); interop: generation << 8 | slot */
    int interop_image;           /* interop: index into cpvk_get_interop_images() (may be new,
                                    see there), else -1 */
    const void *data;            /* host frames: width x height pixels, rows bottom-up, stride bytes
                                    apart. NULL for interop frames (the image is bottom-up too). */
    int width;
    int height;
    int stride;
    int pixel_format;
    double pts;
} cpvk_frame;

typedef struct cpvk_player cpvk_player;

CPVK_API int CPVK_CALL cpvk_abi_version(void);
/* FFmpeg version and configuration of the runtime this DLL was linked against. */
CPVK_API const char *CPVK_CALL cpvk_version_string(void);
/* Process wide (FFmpeg's av_log of the engine's runtime only). level: enum cpvk_log_level. */
CPVK_API void CPVK_CALL cpvk_set_log_callback(cpvk_log_fn fn, void *user, int level);

/* Reads the container header of path (no decoding). Returns 0 on success, < 0 on failure. */
CPVK_API int CPVK_CALL cpvk_probe(const char *path, cpvk_media_info *info);

CPVK_API cpvk_player *CPVK_CALL cpvk_create(const cpvk_config *config);
CPVK_API void CPVK_CALL cpvk_destroy(cpvk_player *player);

/* Starts loading path on the engine thread, paused at 0. Progress: cpvk_get_status(). */
CPVK_API int CPVK_CALL cpvk_open(cpvk_player *player, const char *path);
CPVK_API void CPVK_CALL cpvk_close(cpvk_player *player);

/*
 * Memory the engine writes output frames into, e.g. persistently mapped OpenGL pixel unpack
 * buffers, one per slot. Each must hold status.stride * status.height bytes. count = 0 returns
 * to engine owned memory. Frames queued in the old memory are dropped, so call it before
 * acquiring frames, with no frame acquired.
 */
CPVK_API void CPVK_CALL cpvk_set_output_buffers(cpvk_player *player, int count, void *const *buffers, size_t bytes_each);

CPVK_API void CPVK_CALL cpvk_set_paused(cpvk_player *player, int paused);
CPVK_API void CPVK_CALL cpvk_seek(cpvk_player *player, double position);
/* Moves the clock by delta seconds without seeking the decoder (small drift corrections). */
CPVK_API void CPVK_CALL cpvk_adjust_clock(cpvk_player *player, double delta);
CPVK_API void CPVK_CALL cpvk_set_speed(cpvk_player *player, double speed);
CPVK_API void CPVK_CALL cpvk_set_eof_mode(cpvk_player *player, int mode);
CPVK_API void CPVK_CALL cpvk_set_loop_range(cpvk_player *player, double a, double b, int enabled);

/*
 * The next frame for the current clock. During playback, two frames due on the same tick
 * can be presented in order if the newer one has only just become due. The tolerance is
 * 1/4 frame (at most 5 ms) and can double for one delayed poll.
 * A larger backlog skips to the newest due frame.
 * Returns 1 and fills frame, or 0. The frame stays valid until cpvk_release_frame(frame.slot);
 * release it once the GPU finished reading it (the slot memory is reused after that).
 */
CPVK_API int CPVK_CALL cpvk_acquire_frame(cpvk_player *player, cpvk_frame *frame);
CPVK_API void CPVK_CALL cpvk_release_frame(cpvk_player *player, int slot);

CPVK_API void CPVK_CALL cpvk_get_status(cpvk_player *player, cpvk_status *status);

/* The current interop images (status.interop). Returns their count (<= max) and fills the
 * generation and the image size/format (enum cpvk_pixel_format). 0 when interop is off, or no
 * image exists yet. Within a generation images are only added (as the engine first uses them;
 * their indices stay): import the new ones when a frame's interop_image is not imported yet. A
 * new generation replaces them all. */
CPVK_API int CPVK_CALL cpvk_get_interop_images(cpvk_player *player, uint32_t *generation, int *width, int *height,
                                               int *pixel_format, cpvk_interop_image *images, int max);

#ifdef __cplusplus
}
#endif

#endif /* CPLAY_VKENGINE_H */
