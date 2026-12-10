---
title: Vulkan engine (libplacebo)
sidebar_position: 5
---

# Vulkan/libplacebo playback engine (C-Play v2.4.1 and newer)

:::note[Not in the release binaries]
The Vulkan engine is currently not included in the C-Play release binaries. To use it, build C-Play from source with the engine turned on, as described in [Build](#build) below.
:::

C-Play can play some files on a second playback engine. It decodes with Vulkan compute shaders and processes the image with [libplacebo](https://code.videolan.org/videolan/libplacebo). It exists for mezzanine codecs that have no fixed-function decoder on the GPU: **Apple ProRes**, **ProRes RAW** and **APV**, up to 8K.

All other files play on mpv as before. The engine does not change mpv, its FFmpeg or its settings.

| | Primary engine | Vulkan engine |
|---|---|---|
| Libraries | libmpv 0.36 + FFmpeg 5.1, without libplacebo | FFmpeg 9.1 with libplacebo, Vulkan as the only hwaccel |
| Used for | H.264, HEVC, AV1, VP9 and everything not routed below | ProRes, ProRes RAW, APV (configurable) |
| Decoding | D3D11VA, DXVA2, NVDEC, QSV, AMF | Vulkan compute (`AV_PIX_FMT_VULKAN`), software fallback |
| Rendering | mpv `vo=gpu` into the layer FBO | libplacebo (colour management, tone mapping, scaling), shared with OpenGL in video memory |
| Audio | mpv | mpv, audio only, next to the Vulkan engine |

Where it is used:

| Video | Master | Nodes |
|---|---|---|
| Main video | mpv only (the master UI) | Vulkan engine for the listed codecs |
| Multi-video compositions (per-node files) | mpv (master reference) | Vulkan engine for the listed codecs |
| Video layers in slides | Vulkan engine for the listed codecs | Vulkan engine for the listed codecs |

## How it works

- The engine is `cplay_vkengine.dll`, built only against the second FFmpeg tree. C-Play loads it at runtime from `<bin>/vkengine/`, where its own FFmpeg DLLs are. The DLL names of the two FFmpeg versions differ (`avcodec-59.dll` and `avcodec-63.dll`), so both run in the same process. `C-Play.exe` imports only mpv's FFmpeg.
- When a file loads, the engine's FFmpeg reads the container header. If the video codec is listed in `data/vulkan-engine-conf.json`, the Vulkan engine plays the video. Otherwise mpv plays the file. Files over the network (URLs) always play on mpv.
- Pause, seek, loop, A-B loop and end-of-file mode work as with mpv and are synced to the nodes the same way. Nodes correct drift to the master's position.
- If the DLL is missing, the engine is disabled, or it fails on a file (`fallback_to_mpv`), the file plays on mpv.

### Frames: Vulkan to OpenGL in video memory

Frames never pass through system memory, and are not copied:

1. Vulkan compute decodes into video memory.
2. libplacebo processes the frame on the same Vulkan device, rendering it flipped for OpenGL into a Vulkan image of its output pool.
3. FFmpeg allocates those images with exportable memory (`VK_KHR_external_memory_win32`), so the engine shares each one with OpenGL the first time a frame uses it.
4. OpenGL imports them as textures (`GL_EXT_memory_object_win32`) and samples libplacebo's output directly.

Two exported semaphores per image (`GL_EXT_semaphore_win32`) order the access: OpenGL waits until libplacebo has finished a frame, and the image goes back to libplacebo's pool only once OpenGL stops reading it. The pool settles at `queue_frames` + 1 images. A new filter graph (another file, a seek after the end) has a new pool, and C-Play imports its images again.

If a driver cannot export libplacebo's output images, the engine logs it and falls back to copying each frame into a few exported images of its own: one copy within video memory per frame. The log line `OpenGL interop: ... shared in video memory, no copy` or `... frames copied` shows which is used.

This needs the Vulkan device to be the GPU that runs OpenGL. The engine picks it by the OpenGL device UUID unless `vulkan_device` is set. Without the extensions, or on another GPU, frames go through mapped pixel unpack buffers in host memory instead. The log shows which path is used.

### Audio

The Vulkan engine decodes only the video. When the video has audio to play (audio enabled for the layer or the nodes), mpv runs next to it for the audio only:

- A separate audio file (`audio-file`, e.g. from a multi-video composition) plays in mpv on its own. The video file is not read twice.
- With *audio files in the video folder* (`audio-file-auto`), mpv opens the video file with `vid=no`, so it reads only the audio tracks.
- The audio embedded in the video file plays only with `embedded_audio` set. mpv then reads the file a second time.

On the master, the video follows mpv's audio clock. On the nodes, the video follows the master, and the audio is corrected when it drifts more than `sync_seek_threshold`. When the video loops, the audio restarts with it.

## Build

1. Build FFmpeg with `--enable-vulkan --enable-libplacebo` and the other hwaccels disabled, for example with the media-autobuild_suite. The tree needs `include/` and `bin-video/`, with the MSVC import libraries (`avcodec.lib`, ...) and the DLLs.
2. Configure C-Play with:

   ```
   -DBUILD_CPLAY_WITH_VULKAN_ENGINE=ON
   -DCPLAY_VULKAN_FFMPEG_ROOT=D:/FFmpeg/mas2026_ff91_vulkan_libplacebo_only/local64
   ```

   Keep `Libmpv_LIBRARIES` / `CPLAY_FFMPEG_ROOT` pointing at the mpv tree, as before.
3. Build. The post-build step copies the engine and its FFmpeg DLLs to `<bin>/vkengine/`, and `INSTALL` installs them to `bin/vkengine/`. With `CPLAY_INSTALL_ITEMS_TO_DATA`, `data/vulkan-engine-conf.json` is installed too.

You can also build and test the engine on its own, without C-Play:

```
cmake -S src/vkengine -B build-vkengine -DCPLAY_VULKAN_FFMPEG_ROOT=D:/FFmpeg/<tree>/local64
cmake --build build-vkengine --config RelWithDebInfo
build-vkengine/bin/RelWithDebInfo/cplay_vkengine_test.exe clip.mov 3
```

The test player checks realtime playback, pause, seek, loop, A-B loop and end of file against a simulated 60 Hz render loop. Environment variables:

- `CPVK_GLTEST=1`: the OpenGL interop path, in a hidden OpenGL context. It imports the images as frames name them (as C-Play does), cycles the semaphores, reads back a texture, and checks that a new filter graph (a seek after the end, a reopen) brings a new set of images.
- `CPVK_EXTERNAL=1`: the host memory path with caller-owned buffers.
- `CPVK_DUMP=frame.ppm`: saves the first frame.

## Configuration

`data/vulkan-engine-conf.json` is read once at startup. Use the same file on the master and all nodes, so that every machine picks the same engine for a file.

| Key | Default | Meaning |
|---|---|---|
| `enabled` | `true` | `false` plays everything on mpv. |
| `routing` | `codec` | `codec`: files with a codec in `codecs` or an extension in `extensions`. `all`: every local file the engine can open. `off`: mpv only. |
| `codecs` | `["prores", "prores_raw", "apv"]` | FFmpeg codec names. |
| `extensions` | `[]` | File extensions always routed to the engine, without probing. |
| `fallback_to_mpv` | `true` | Play the file on mpv when the engine fails on it. |
| `vulkan_device` | `""` | Empty: the OpenGL GPU, otherwise FFmpeg's choice. Or an index or device name. |
| `hw_decode` | `true` | `false` decodes on the CPU; libplacebo still runs on Vulkan. |
| `gpu_interop` | `true` | Share frames with OpenGL in video memory. `false` always uses host memory. |
| `embedded_audio` | `false` | mpv also plays the audio embedded in files on the engine. |
| `pixel_format` | `auto` | `auto`: `rgb10a2` for sources of up to 10 bits without alpha (APV, ProRes 422, 10-bit HEVC). Other sources: 16 bit with interop; without it, 16 bit up to 4096x4096 and 4 bytes per pixel above (`rgb10a2`, or `rgba8` with alpha). Or `rgba8`, `rgba16`, `rgbaf16`, `rgb10a2`. `rgb10a2` is 10-bit RGB in 4 bytes per pixel, the memory and bandwidth of `rgba8` and half of `rgba16`, with no alpha. It needs a GPU that can use A2B10G10R10 as a storage image; otherwise `auto` skips it and an explicit `rgb10a2` falls back to `auto`. |
| `max_width`, `max_height` | `0` | Fit the output inside this size (libplacebo scales). |
| `libplacebo_options` | `""` | Extra [libplacebo filter](https://ffmpeg.org/ffmpeg-filters.html#libplacebo) options, `key=value` separated by `:`, e.g. `tonemapping=bt.2390:deband=1`. They override the defaults `color_primaries=bt709:color_trc=bt709:upscaler=bilinear`. The output is never larger than the source, so `upscaler` only upsamples the chroma of 4:2:0 and 4:2:2 sources. `bilinear` does it within libplacebo's main pass; `upscaler=spline36` is slightly sharper but adds a full-frame pass (4096x4320 APV on an RTX 5080: 0.35 ms per frame, of 1.95 ms for decoding and libplacebo together). |
| `pre_filters` | `""` | FFmpeg Vulkan filters before libplacebo, e.g. `bwdif_vulkan`. |
| `queue_frames` | `4` | Frames decoded ahead (2-16): output images in video memory, or host upload buffers. |
| `read_ahead_mb` | `256` | Compressed packets read ahead of decoding by a reader thread per video, in MB (8K APV/ProRes: roughly 10-30 MB per frame). Reading overlaps decoding, and I/O stalls shorter than the buffer do not reach the picture. `0` reads on the decoding thread. |
| `shader_cache` | `""` | libplacebo shader cache file, which speeds up the first frame. |
| `log_level` | `info` | `error`, `warning`, `info`, `debug`. Messages appear in the C-Play log with a `[vkengine]` prefix. |
| `sync_drift_threshold` | `0.08` | Drift in seconds before the video clock is nudged (nodes: to the master; master: to the audio). |
| `sync_seek_threshold` | `1.0` | Drift in seconds before seeking. |
| `stall_timeout` | `1.0` | Seconds without a new frame while playing before the engine is restarted by a seek to the current position (nodes: the master's). Clock nudges keep a stalled node within the drift threshold, so without this it would never seek. Doubles after each restart that brings no frame, up to 8x. `0` turns it off. |

## Performance

These figures are from an RTX 5080, with test clips in real time against a 60 Hz render loop:

| Source | Output | Interop (video memory) | Host memory |
|---|---|---|---|
| ProRes 422 HQ 1920x1080 25 fps | RGBA16 | realtime | realtime |
| APV 4:2:2 10-bit 3840x2160 30 fps | RGBA16 | realtime | realtime |
| ProRes 422 HQ 7680x4320 25 fps | RGBA16 | realtime | ~20 fps (265 MB per frame over PCIe) |
| ProRes 422 HQ 7680x4320 25 fps | RGBA8 | realtime | realtime |
| APV 4:2:2 10-bit 4096x4320 30 fps | RGB10A2 | realtime | realtime |

## Limitations

- ProRes RAW decodes to Bayer data. libplacebo cannot debayer, so the engine converts it to RGB with swscale on the CPU before libplacebo. This path has not been tested with real ProRes RAW footage.
- Interop needs the Vulkan engine and OpenGL on the same GPU.
- The audio and the video are two players, kept together by clock corrections rather than by one A/V sync.
