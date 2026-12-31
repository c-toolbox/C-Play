---
title: Playback settings
sidebar_position: 5
---

# Playback settings

![Playback settings](/assets/ui/settings/playback.png) 

The playback settings within C-Play control fading, visibility, seeking, and time synchronization behavior.

### Visibility and fading

* **Media visibility at startup** — Initial media visibility level (0–100%, default 0).
* **Fade duration** — Time in milliseconds for fade up/down transitions (0–20000, default 2000).
* **Fade to here duration** (C-Play v2.4.1 and newer) — Time in milliseconds of the fade out and of the fade up when you click **Fade to here** in the [seek preview](/playback/control_media#seek-preview-and-fade-to-here-c-play-v241-and-newer) (default 400).
* **Fade to here, longest seek wait** (C-Play v2.4.1 and newer) — After seeking, C-Play waits until the master and every node show the new time. When one of them has not done so within this time in milliseconds, playback continues anyway (default 3000).
* **Fade to here: fade the volume with the picture** (C-Play v2.4.1 and newer) — Fade the volume down and up together with the picture (default on).
* **Sync volume and visibility fading** — When enabled, volume and visibility fade together (default off).
* **Rewind on EOF when paused** — Rewind to start when end-of-file is reached while paused (default off).
* **Fade down before rewind** — Fade visibility down before rewinding (default off).
* **Default EOF mode on file load** — End-of-file mode applied when a loaded file has no saved EOF mode of its own, e.g. plain media files opened in the main video player (not C-Play files). Options: *Use current EOF mode* (keep the active mode, default), *Pause*, *Continue / Next*, and *Loop*.

### Seek steps

These control how far seeking jumps in seconds for each step size:

* **Small step** — Seconds per small seek (0–100, default 5).
* **Medium step** — Seconds per medium seek (0–100, default 15).
* **Big step** — Seconds per big seek (0–100, default 30).

### Time synchronization

From [2.5.0 Beta 29](/versions/v_2_5), **Use frame sync correction** is on by default with the **8K preset**. This gives all mpv nodes playing the main video one shared speed. Keep [master-to-node syncing](/playback/sync#master-to-clients-syncing) on.

C-Play keeps explicitly saved values and uses the new defaults for missing settings. On an existing installation, choose **Restore 8K preset** on the master before playback to apply all five settings together.

#### Continuous playback on 8K nodes

| Setting | 8K default | Effect |
| --- | --- | --- |
| Use frame sync correction | On | Takes precedence over position threshold correction. |
| Frame sync seek threshold | 0 s | Uses a shared speed. Ordinary drift cannot trigger a seek. |
| Frame sync in-sync threshold | 25 ms | Starts correcting when the group is about this far from the master. |
| Frame sync max speed adjustment | 3% | At normal speed, all nodes run between 0.97× and 1.03×. |
| Frame sync initial offset | 0 ms | A positive value places the target ahead of the master, including across loop boundaries. |

The preset leaves the decoder configuration unchanged. Allow enough decoding capacity for the small increase in speed. Use the same codec, hardware and genlock on the display nodes. A smaller master proxy can use another codec and run without genlock. All [video copies](/media/node-media-folders#requirements) must match in frame count, duration and frame timing.

Nodes report their average timing error over the [data transfer connection](/setup/sgct#communication-between-master-and-nodes) about twice per second. The master uses the median of recent reports and sends one rate in the same cluster update to all nodes. It returns to the requested speed inside half the tolerance, when the middle reports disagree strongly, or after a second without usable feedback. Slide videos keep their own speed in this mode.

**Check agreement at the projector seams first.** A frame or two of difference from the master may be acceptable. A shared speed cannot remove an existing offset between nodes. At 3%, even a 100 ms group offset takes at least 3.3 seconds to correct at normal speed. After a stall or [rejoin](/setup/sgct#restarting-a-node-during-a-show), pause on the master, wait for the pictures to line up, then press **Play**.

#### Other correction modes

* **Individual frame sync** — Set the seek threshold to **1–60 seconds**. Each node adjusts its own playback speed and can seek when the difference exceeds this threshold. Individual corrections can put adjacent projections on different frames.
* **Position threshold** — Turn off **Use frame sync correction** to make these controls available. With position correction enabled, a node seeks if its drift exceeds **Time position sync threshold** (100–5000 ms, default 100). **Time position skip iterations** (1–500, default 10) spaces out corrections.
* **Loop-only position checks** — Enabled by default for position threshold correction. The check runs near both ends of a loop, including a repeating section. The window defaults to 500 ms on each side and can be set from 0 to 20000 ms. Zero disables the check.

#### Loop and pause behavior

C-Play measures drift across a restart using the length of the file or the active section. Slide videos use their own section boundaries. When audio on the master delays a restart, a video-only node can briefly hold a picture near the start. With matching silent copies the 8K preset handles small timing differences by speed.

When a slide video is paused, C-Play allows about half a second for it to settle before aligning the paused picture. Explicit seeks, paused-picture alignment, loop restarts and recovery after a disconnect can still move a decoder to a new position.

### YouTube playback (C-Play v2.4 and newer)

The yt-dlp options for YouTube playback are on the [Streaming settings](/settings/streaming#youtube-playback) page.

### MPV configuration

The bottom of this page shows which MPV configuration (a folder in *data/mpv-conf*) is used for video playback, and selects the one to use at startup:

* **Loaded configuration** — The configuration C-Play is running with. When it was set with the `--mpvconf` command-line option, this is shown next to the name.
* **Startup configuration** — The configuration to load the next time C-Play starts (default *default*). The list contains every folder in *data/mpv-conf* with an *all.json* file. The selection is saved immediately but requires a restart. The master also sends it to the nodes at startup. A `--mpvconf` command-line option takes priority, separately on the master and on each node.
* **Copy button** — Copies the command-line option for the selected configuration (for instance `--mpvconf decoding_gpu_nvdec`) to the clipboard, for use in a launch script or shortcut.
* **Render API** — Only shown when the build supports it and `--mpvapi` is not given. Selects *OpenGL* or *OpenGL Next* for mpv rendering; requires a restart.
* **Configuration files** — Read-only view of the *all.json*, *master-only.json* and *nodes-only.json* files. It starts with the loaded configuration and switches to the configuration selected in the startup list, so you can compare what each configuration sets. The label shows which configuration is displayed, and marks the loaded one.

For more details on the configuration files and how they affect playback, see the [Video configuration guide](/setup/video#mpv-configuration-files).
