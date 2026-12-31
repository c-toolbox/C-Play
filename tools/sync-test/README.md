# Checking video copies before a show

Run this on the actual master and node files while preparing the show, with Python 3 and FFmpeg's `ffprobe` on your path.

```sh
python tools/sync-test/check_video_copies.py Show.mp4 Show_NODES/Left/Show.mp4 Show_NODES/Right/Show.mov
```

The check decodes the first video stream (excluding cover art) and compares the frame count,
stream duration in its original time base, and total file duration. The latter can differ
when a sound track extends the loop. A mismatch, a decode error or unavailable timing gives
a nonzero exit code. This can take time. C-Play never runs this scan during a show.
Equal totals alone cannot verify the order or individual timestamps of the pictures.

# Fulldome sync test videos

`make_sync_test.py` generates fisheye (domemaster) test videos for checking that the
dome's projectors show the same video frame, without dropped or repeated frames, and
that the blend zones match. Each file is checked after encoding: every frame's
timestamp, and the odd-frame patches and ladders of every frame in the first 21 s. The
files have no audio.

## What is in the picture

| Element | Where | What it shows |
|---|---|---|
| 12 colored lines sweeping in azimuth, 6 magenta/cyan lines sweeping the other way | Horizon to 78°, every 30° and 60° | Follow a line across a seam: a break where it crosses is an offset between the projectors. The speed is printed when the file is made (e.g. 8 px/frame at 60 fps). |
| 3 white rings rising to the zenith | All around, 30° apart | Offsets on the horizontal seams and the upper (zenith) projectors' seams. |
| Vertical ladders: 10 cells, 0 at the top to 9 at the bottom, one lit per frame | 15°-28°, every 10° | Compare neighbouring ladders across a blend zone: in sync, the lit cell is at the same height on both sides. In slow motion, a dropped frame skips a step, a repeated frame shows a step twice. |
| Patch marked ODD, lit on odd frames | 45°, every 30° | Same, readable without counting cells. |
| Color checks: red, green, blue, cyan, magenta, yellow over gray 0-100 % | 9° and 56°, every 30° | Color and brightness match between projectors, and the blending where a check falls in an overlap. |
| Frame number (6 digits) | 33°, every 30°, and at the zenith with the timecode (`HH:MM:SS  F<n mod 10>`) | Read the frame directly from a photo or the master preview. |
| `L` / `R` (orange / blue) | Stereo files, around the dome | Eye order. Both eyes otherwise show the same image (screen depth). |

Layout: zenith at the center, FRONT (azimuth 0) at the bottom of the image, azimuth 90
to the right. Stereo files are side-by-side, left eye left, full resolution per eye.

## Playing in C-Play

* Mono files: grid mode **Dome**, stereoscopic mode **2D (mono)**.
* Stereo files: grid mode **Dome**, stereoscopic mode **3D side-by-side**.

## Test procedure

1. On the master, open **Settings → Log and Measurements...**, enable node telemetry, and enable
   **Start/stop with playback** under *Measurement over time*.
2. Play the file to the end (10 minutes). The measurement table then shows, per node,
   lowest FPS, dropped frames and the largest sync offset.
3. During playback:
   * Follow the moving lines across the seams: a line that breaks or jumps at a seam
     shows an offset. Photograph each seam with a short shutter (1/1000 s or faster)
     to measure it.
   * Film the ladders and ODD patches across a seam in slow motion (240 fps), and
     compare the ladders on both sides.
   * Compare the color checks between projectors and in the overlaps.
4. Repeat with the other frame rates, and with OpenSpace running behind C-Play if that
   is the setup being tested.
5. If a video stutters or is offset, turn on **Settings → Log and Measurements... → Sync test
   pattern** (C-Play 2.4.1 and newer). The nodes then draw the same layout themselves,
   from the master's frame number and without decoding any video, and each projector
   shows its node's late frames (missed display refreshes). If the pattern runs
   smoothly while the video does not, the cause is decoding or video timing; if the
   pattern stutters too, it is the display system. With *Pattern over the content*
   both are on screen at once. The in-app pattern counts display frames, so its
   ladder steps once per refresh, not once per video frame.

| What you see | Likely cause |
|---|---|
| Lines break by a constant amount at one seam, or the ladders on its two sides are on different steps | That node runs late or early: check its sync offset in the telemetry. |
| Lines break only now and then | Missed refreshes without a swap barrier. |
| Repeated or skipped steps on all nodes at the same moment | One slow node holds the others back, or the frame rate does not match the display refresh rate. |
| Repeated or skipped steps on one node only | That node: refresh rate, mpv configuration, decoding, focus or composition. |

## Making the files

Needs ffmpeg 8 (drawtext with `boxw`/`boxh`, `v360`, the encoder), ffprobe next to it or
on the PATH, and Python 3 with Pillow and NumPy.

```
python tools/sync-test/make_sync_test.py --ffmpeg <path>/ffmpeg.exe --out <folder>
```

The default makes 10-minute 4096×4096 mono and 8192×4096 stereo files at 30 and 60 fps,
HEVC with NVENC, four at a time. Useful options:

* `--fps 59.94` (or `29.97`, `50`, ...) to match the display or house sync rate.
* `--size 8192` for an 8K dome master (also loads the decoders more).
* `--codec libx265` / `libx264` / `h264_nvenc` (H.264 NVENC is limited to 4096 wide).
* `--duration`, `--cq`, `--gop`, `--jobs`, `--layouts mono|stereo`.

The `_assets_<size>` folder next to the videos holds the static images, the ffmpeg
filtergraph and the ffmpeg log of each file.
