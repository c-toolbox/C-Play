---
title: Video configuration
sidebar_position: 1
---

# Video decoding configuration

This guide is intended for installers who want to get maximum performance out of C-Play. See [video](/media/video) in the media guide if you want to know how C-Play loads and handles video files.

C-Play has embedded [mpv](https://mpv.io/), which is highly capable free and open-source media player. MPV can be configured in many ways to maximize performance based on your system.

The bundled mpv and FFmpeg versions depend on the C-Play build. Check the libraries supplied with your installation when choosing decoder options; older releases and custom builds may support different options.

## MPV configuration files

C-Play ships with a bunch of different pre-configured mpv configuration files, located in the *data/mpv-conf* directory.

If nothing is specified, C-Play will load the configuration in the *default* folder. It sets `"hwdec": "auto-safe"`: mpv decodes on the GPU with the hardware decoders it considers safe, and falls back to the CPU for files they cannot decode. There are two ways to choose another configuration:

* **Startup configuration setting** — In *[Settings > Playback](/settings/playback#mpv-configuration)*, select a configuration in the *Startup configuration* list. The list shows every folder in *data/mpv-conf* that contains an *all.json*. Selecting a configuration shows its files in the text area below, so you can compare what each configuration sets before restarting. The selection is saved and used the next time C-Play starts. The master also sends it to the nodes at startup, so the whole cluster uses the same configuration without any command-line options. The folder must exist in *data/mpv-conf* on every computer; a node that does not have it keeps its current configuration and logs a warning.
* **Command-line option** — Supplying "*--mpvconf decoding_gpu_nvdec*" loads the configuration files in that folder when C-Play starts. The copy button next to the *Startup configuration* list copies this option for the selected configuration.

The command-line option always takes priority over the saved startup configuration, and it is handled separately on the master and the nodes:

* A master started with *--mpvconf* uses that configuration and does not send its saved choice to the nodes.
* A node started with *--mpvconf* keeps that configuration, even when the master sends its saved choice.
* A node started without *--mpvconf* uses the configuration the master sends, or *default* if the master was started with *--mpvconf*.

The nodes receive the master's choice after their video player has started, and apply it from the next file load. All options in the shipped configurations can be changed this way. An option in your own configuration that mpv only accepts before initialization would not take effect on the nodes; in that case start the nodes with *--mpvconf* instead.

Each configuration folder can contain up to three different JSON files:

* all.json
* master-only.json
* nodes-only.json

The *all.json* file should include options you want C-Play to use on both the master and the clients/nodes. Respectively, you can set options only for the master or only for the clients/nodes in the other two files.

The various configurations that C-Play ships with can be found [here](https://github.com/c-toolbox/C-Play/tree/master/data/mpv-conf), for reference.

All the different mpv options can be found [here](https://mpv.io/manual/stable/).

### CPU vs GPU

As seen in the included configurations, some are named "*_gpu*" and some are named "*_cpu*". MPV is a diverse and powerful media player that can take advantage of a high-end CPU system, by defining thread usage in the configuration file, or a high-end GPU by selecting a decoding library of your choice.

It should be noted that GPU decoding libraries are often more limited in terms of supported formats and resolutions.

However, should you load a video file that is not supported by the GPU to be decoded, MPV automatically tries to utilize the CPU to decode it if the GPU says it can't.

### Time sync vs Display sync

For a preview master and NVIDIA projection nodes, start with [VSync on the projection nodes](/setup/sgct#vsync-for-a-preview-master-and-projection-nodes) and the [8K playback preset](/settings/playback#continuous-playback-on-8k-nodes). Use local copies with matching frame counts, timestamps and durations. A low-resolution preview on the master is fine.

Keep the master on mpv's normal playback clock. Apply display timing to the nodes in `nodes-only.json`. This lets the preview and audio run independently of the projection displays. These options apply to mpv playback, including H.265 with NVDEC. They do not control the Vulkan APV decoder.

For **59.94 fps H.265 on a 60 Hz projection output**, select `decoding_gpu_nvdec_video_sync` on both computers. In C-Troll, add the same argument to the launch parameters for the master and nodes.

```text
--mpvconf decoding_gpu_nvdec_video_sync
```

Check the files in `data/mpv-conf/decoding_gpu_nvdec_video_sync` on **every computer**. Earlier versions of the profile used different timing options. If you have customized the files, merge the settings below with your existing options.

| File | Settings | Purpose |
| --- | --- | --- |
| `all.json` | `"hwdec": "nvdec"` | Use NVIDIA hardware decoding for supported media. |
| `master-only.json` | `"video-timing-offset": "0.008"` | Let mpv offer preview frames up to 8 ms early. This gives the master time to draw before the deadline. |
| `nodes-only.json` | `"video-sync": "display-vdrop"` and `"override-display-fps": "60"` | Schedule frames against the node's display cadence. mpv can repeat or skip a frame to keep time. |

Use the refresh rate at which the node actually presents frames. With 59.94 fps video on a 60 Hz display, about five repeated pictures in 80 seconds are normal. For a 59.94 Hz output, use `"59.94"` instead. The [mpv option](https://mpv.io/manual/stable/#options-override-display-fps) is `override-display-fps`. Older example files used the unrecognized name `display-fps-override`.

#### Check the result

1. Restart both players through C-Troll. Confirm that the node log reports `Using hardware decoding (nvdec)` for the main H.265 file and shows the expected high resolution.
2. In **Settings → Log and Measurements**, record the same busy section at normal speed at least twice. Check the node's **VO drops**, **Dec drops** and **Sync offset** together. Hover over the drop counts to identify the affected layer.
3. If **VO drops** increases while **Dec drops** stays at zero, check for late draws or speed corrections. At 1.025× speed, 59.94 fps video needs more than 61 frames per second. On a 60 Hz output it can skip a picture to stay in sync. Keep frame dropping enabled during the test.
4. If the offset spikes, check the projection with a moving frame counter, especially at seams. The telemetry table samples once per second and can miss brief stalls. In a frame trace, compare the received master position with the node's local position. A repeated master timestamp can temporarily make a smoothly advancing node look ahead.

## H264 vs H265

For preparing and encoding media for C-Play, use [C-Slice](https://c-toolbox.github.io/C-Slice/). Its [encoding guide](https://c-toolbox.github.io/C-Slice/guides/media/encoding.html) covers codec, frame-rate, and quality settings; see [video preparation](/media/video#prepare-videos-with-c-slice) for pre-splitting content to match your SGCT setup.

C-Play has been mostly tested with video files encoded with either H264 or H265, as they are very common formats around and well supported by various decoder libraries integrated in MPV.

### Pros/cons of H264

H264 has been around for quite some time, but it is still a widely used format. It is fast to encode, takes reasonably little space, and is fast to decode depending on bitrate.
Hardware H264 decoders commonly impose resolution limits. A side-by-side stereo file can exceed those limits even when each eye fits: two 3840 × 2160 views produce a 7680 × 2160 frame.

C-Play will load and play this video. However, even if you specified the use of a GPU decoding library such as nvdec, hardware decoding can fail if the file exceeds the GPU decoder's supported dimensions, profile, or level. So C-Play will play it using the CPU decoder, which is not restricted in the same way.

### Pros/cons of H265

H265 is a newer format and a premier choice for streaming 4K content and beyond. While it takes longer to encode, it produces higher quality at smaller bitrates and results in smaller files than H264 at the same quality.

However, H265 is much more complex to decode, and you might notice that if you try to play H265 files on the CPU with C-Play, it struggles a bit. However, the structure of H265 makes it much more suitable to be better decoded on the GPU. A capable HEVC GPU decoder can handle a side-by-side 4K-per-eye file (7680 × 2160), but support depends on the GPU, bit depth, chroma format, profile, and driver. Test representative files on your actual playback machines.

## Per-file MPV options

In addition to the global MPV configuration folders described above, C-Play can apply extra MPV options to individual layers. This makes it possible to use special decoding settings for a single file (for instance a transparent video) without affecting any other layer.

### Option files

Per-file options are defined in JSON files placed directly in the *data/mpv-conf* directory (next to the global configuration folders, not inside them). The file name determines which layer type the options apply to:

* *\<name\>_video.json* — video layers
* *\<name\>_audio.json* — audio layers
* *\<name\>_stream.json* — stream layers
* *\<name\>_youtube.json* — YouTube layers

The *\<name\>* part is what identifies the option set in the user interface, so a file named *transparent_video.json* shows up as *transparent* for video layers. You can create as many option sets as you need, and the same name can be used with different suffixes to cover several layer types.

Included presets cover transparent video (`transparent_video.json`), low-latency RTSP (`rtsp-tcp-lowlatency_stream.json`), and YouTube (`youtube_youtube.json`). The transparent-video preset is described below. The available files are scanned at runtime, so new files added to *data/mpv-conf* appear in the UI without restarting.

### Selecting options for a layer

Open the layer's view from the master UI. Video and audio layers have a **"Video Options"** dropdown next to the audio controls at the top of the window, and stream layers have the same dropdown in their stream controls. It lists *"Use global settings"* (the default) plus every option file found for that layer type.

When an option set is selected, C-Play first applies the global configuration (*all.json* and *master-only.json* / *nodes-only.json*) and then loads the per-file options, so the per-file values take precedence over the global ones. Changing the selection re-applies the options to the layer's already running MPV instance.

The selection is stored as part of the layer, so it is saved in the presentation's `.cplaypres` file and synced to the nodes in a cluster setup (master and nodes must run the same C-Play version, and the option file must exist in *data/mpv-conf* on all computers).

### Example: transparent videos

C-Play supports playing back transparent videos, which have been tested with both VP9 and HAP formats. This is implemented as the shipped *data/mpv-conf/transparent_video.json* option file, which contains:

```json
{
    "hwdec": "no",
    "alpha": "yes",
    "vd": "libvpx-vp9,libvpx"
}
```

To use it, open the Inspect view of the video layer and select *transparent* in the **"Video Options"** dropdown.

1) *"hwdec": "no"*

This disables hardware decoding for the layer, since GPU decoders do not support alpha channel output. The video is decoded on the CPU instead.

2) *"alpha": "yes"*

This option tells MPV to enable alpha channel rendering, so the transparent parts of the video are displayed as transparent. HAP encoded files (and other formats) with alpha support should now playback with transparency.

3) *"vd": "libvpx-vp9,libvpx"*

This forces MPV to use the libvpx VP8 & VP9 decoders for these video formats, which support alpha channel decoding compared to the default VP8 & VP9 decoders.
