#!/usr/bin/env python3
"""Generate fulldome sync test videos (fisheye domemaster, mono or side-by-side stereo).

Every element is designed to make a sync problem visible on the dome:

* Moving lines, a whole number of pixels per frame: twelve colored meridian lines
  sweeping one way in azimuth, six magenta/cyan lines sweeping the other way, and
  three white rings rising from the horizon to the zenith. Lines cross every seam in
  both directions; a break in a line at a seam is a sync offset, and its size divided
  by the speed is the number of frames.
* Vertical frame ladders (10 cells, top 0 to bottom 9, one lit per frame) every 10
  degrees around the dome, so that the ladders on both sides of a blend zone can be
  compared side by side, and a patch lit on odd frames every 30 degrees. Filmed in slow
  motion (e.g. a 240 fps phone camera), a dropped frame skips a ladder step and a
  repeated frame shows the same step twice.
* Color checks here and there (red, green, blue, cyan, magenta, yellow over a gray
  scale of 0, 20, 40, 60, 80 and 100 %), to compare the projectors' colors and the
  blending in the overlap zones.
* Frame number (6 digits) in one row around the dome and at the center (zenith), with
  the timecode, frame rate and layout. Stereo files mark each eye with "L" / "R"
  around the dome, to verify the eye order.

The files have no audio.

The pattern is drawn in equirectangular space and converted to a 180 degree fisheye
with ffmpeg's v360 filter: zenith at the center, front of the dome (azimuth 0) at the
bottom, azimuth 90 to the right (the domemaster convention). Stereo files place the
left eye left and the right eye right (side-by-side, full resolution per eye); both
eyes show the same image apart from the eye marks, so the content is at screen depth.

Everything that changes per frame is computed from the frame index F = round(t * fps),
so the content of frame F is exact also for 29.97/59.94 fps. Each finished file is
checked: every frame's timestamp, and the odd-frame patches and ladders of every frame
in the first 21 seconds.

Requires ffmpeg (8.x: drawtext with boxw/boxh, v360, and the chosen encoder), ffprobe
next to it or on the PATH, and Python with Pillow and NumPy.

Examples:
  python make_sync_test.py --ffmpeg D:/ffmpeg/bin/ffmpeg.exe --out D:/media/SyncTest
  python make_sync_test.py --fps 59.94 --layouts mono --duration 600
  python make_sync_test.py --size 8192 --codec libx265 --layouts mono --fps 30
"""

import argparse
import json
import math
import os
import shutil
import subprocess
import sys
import time
from concurrent.futures import ThreadPoolExecutor
from fractions import Fraction

from PIL import Image, ImageDraw, ImageFont

FONT_FILE = "C:/Windows/Fonts/consolab.ttf" if os.name == "nt" else "/usr/share/fonts/TTF/DejaVuSansMono-Bold.ttf"

# Elevations (degrees above the horizon) of the frame number rows, and the azimuth
# offset of each row.
NUMBER_ROWS = [(33.0, 15.0)]
NUMBER_AZIMUTHS = 12          # numbers per row, evenly spaced
# Vertical frame ladders: 10 cells from the top (0) to the bottom (9), centered on
# LADDER_ELEVATION, close together so that neighbors on both sides of a seam compare.
LADDER_ELEVATION = 21.5
LADDER_AZIMUTHS = range(5, 360, 10)
LADDER_STEP_DEG = 1.3
LADDER_CELL_DEG = 1.0
TOGGLE_ELEVATION = 45.0
TOGGLE_AZIMUTHS = range(0, 360, 30)
# Moving lines: meridian lines sweeping towards increasing azimuth (colors repeating),
# meridian lines sweeping the other way, and rings rising to the zenith, all evenly
# spaced. The meridian lines stop below the zenith, where they would all meet.
SWEEP_COLORS = ["#ff3030", "#30ff30", "#3080ff", "#ffff30"]
SWEEP_LINES = 12
REVERSE_COLORS = ["#ff40ff", "#40ffff"]
REVERSE_LINES = 6
RINGS = 3
LINE_TOP_ELEVATION = 78.0
# Color checks: (elevation, azimuth) of each, two rows of six cells.
COLOR_CHECKS = ([(9.0, float(az)) for az in range(15, 360, 30)] +
                [(56.0, float(az)) for az in range(0, 360, 30)])
COLOR_CHECK_CELL_DEG = 1.5
COLOR_CHECK_ROWS = [[(255, 0, 0), (0, 255, 0), (0, 0, 255), (0, 255, 255), (255, 0, 255), (255, 255, 0)],
                    [(v, v, v) for v in (0, 51, 102, 153, 204, 255)]]
EYE_MARK_ELEVATIONS = (39.0, 68.0)


def parse_fps(text):
    """Parse a frame rate such as 30, 59.94 or 60000/1001 into an exact Fraction."""
    known = {"23.976": Fraction(24000, 1001), "29.97": Fraction(30000, 1001),
             "59.94": Fraction(60000, 1001), "119.88": Fraction(120000, 1001)}
    if text in known:
        return known[text]
    return Fraction(text).limit_denominator(1001)


def fps_label(fps):
    return str(fps.numerator) if fps.denominator == 1 else f"{float(fps):.2f}"


def ff_escape_path(path):
    """Escape a file path for use inside a quoted filtergraph option."""
    return path.replace("\\", "/").replace(":", "\\:")


class Geometry:
    """Equirectangular canvas (EW x EH) feeding a fisheye of S x S pixels."""

    def __init__(self, size):
        self.S = size
        # Twice the fisheye width: at the horizon the fisheye circumference is pi * S,
        # so 2 * S keeps the detail at the horizon close to the output resolution.
        self.EW = 2 * size
        self.EH = size
        self.k = size / 4096.0  # scale for sizes tuned at 4096

    def x(self, azimuth):
        """Equirectangular x of an azimuth (degrees, 0 = front, positive = right)."""
        return (self.EW / 2 + azimuth / 360.0 * self.EW) % self.EW

    def y(self, elevation):
        return self.EH / 2 - elevation / 180.0 * self.EH

    def azimuth(self, x):
        return (x - self.EW / 2) / self.EW * 360.0

    def elevation(self, y):
        return (self.EH / 2 - y) / self.EH * 180.0

    def px(self, degrees):
        """Equirect pixels per degree, the same in both directions."""
        return degrees * self.EH / 180.0

    def wrapped(self, x, half_width):
        """x, plus a copy one image width away when an item at x crosses the left/right edge."""
        xs = [x]
        if x - half_width < 0:
            xs.append(x + self.EW)
        if x + half_width > self.EW:
            xs.append(x - self.EW)
        return xs

    def even(self, value):
        return int(round(value / 2.0)) * 2


def ladder_cell(geo):
    """Cell width and height and the vertical step, in equirect pixels. The width is
    widened by 1 / cos(elevation), so the cells are square on the dome."""
    h = geo.even(geo.px(LADDER_CELL_DEG))
    w = geo.even(h / math.cos(math.radians(LADDER_ELEVATION)))
    return w, h, geo.even(geo.px(LADDER_STEP_DEG))


def ladder_origins(geo):
    """Top left corner of the top cell (0) of each ladder."""
    w, h, step = ladder_cell(geo)
    y0 = geo.even(geo.y(LADDER_ELEVATION) - (9 * step + h) / 2)
    return [(geo.even(geo.x(az) - w / 2), y0) for az in LADDER_AZIMUTHS]


def sweep_lines(geo):
    """(x at frame 0, direction, color) of each meridian line."""
    lines = [(round(i * geo.EW / SWEEP_LINES), 1, SWEEP_COLORS[i % len(SWEEP_COLORS)])
             for i in range(SWEEP_LINES)]
    offset = geo.EW / REVERSE_LINES / 4
    lines += [(round(offset + j * geo.EW / REVERSE_LINES), -1, REVERSE_COLORS[j % len(REVERSE_COLORS)])
              for j in range(REVERSE_LINES)]
    return lines


def line_x(geo, fps, line, n):
    """Left edge of a meridian line in frame n (equirect)."""
    sweep_px, _, _ = motion(geo, fps)
    x0, direction, _ = line
    return (x0 + direction * n * sweep_px) % geo.EW


def toggle_size(geo):
    return geo.even(70 * geo.k)


def toggle_origins(geo):
    t = toggle_size(geo)
    y0 = geo.even(geo.y(TOGGLE_ELEVATION) - t / 2)
    return [(geo.even(geo.x(az) - t / 2), y0) for az in TOGGLE_AZIMUTHS]


def make_background(geo, path):
    """Static parts: grid, azimuth labels, ladder frames and patch frames."""
    im = Image.new("RGB", (geo.EW, geo.EH), (0, 0, 0))
    d = ImageDraw.Draw(im)
    k = geo.k
    width = max(1, int(round(2 * k)))
    for az in range(0, 360, 15):
        x = geo.x(az)
        d.line([(x, 0), (x, geo.EH / 2)], fill=(110, 110, 110) if az % 45 == 0 else (70, 70, 70), width=width)
    for el in range(0, 90, 15):
        y = geo.y(el)
        d.line([(0, y), (geo.EW, y)], fill=(140, 140, 140) if el == 0 else (70, 70, 70), width=width)

    font = ImageFont.truetype(FONT_FILE, int(56 * k))
    small = ImageFont.truetype(FONT_FILE, int(26 * k))
    for az in range(0, 360, 30):
        label = "FRONT" if az == 0 else ("BACK" if az == 180 else f"AZ {az:03d}")
        for x in geo.wrapped(geo.x(az), 200 * k):
            d.text((x, geo.y(3.0)), label, font=font, fill=(200, 200, 200), anchor="mb")

    frame = (150, 150, 150)
    w, h, step = ladder_cell(geo)
    for x0, y0 in ladder_origins(geo):
        for i in range(10):
            cy = y0 + i * step
            d.rectangle([x0 - 3, cy - 3, x0 + w + 2, cy + h + 2], outline=frame, width=max(1, int(2 * k)))
        d.text((x0 + w / 2, y0 - 8 * k), "0", font=small, fill=frame, anchor="mb")
        d.text((x0 + w / 2, y0 + 9 * step + h + 8 * k), "9", font=small, fill=frame, anchor="mt")
    t = toggle_size(geo)
    for x0, y0 in toggle_origins(geo):
        for x in geo.wrapped(x0 + t / 2, t):
            x = x - t / 2
            d.rectangle([x - 3, y0 - 3, x + t + 2, y0 + t + 2], outline=frame, width=max(1, int(2 * k)))
            d.text((x + t / 2, y0 + t + 6 * k), "ODD", font=small, fill=frame, anchor="mt")

    # Color checks: cells square on the dome (widened by 1 / cos(elevation)), on a dark
    # gray border so the black cell stands out.
    for el, az in COLOR_CHECKS:
        ch = geo.px(COLOR_CHECK_CELL_DEG)
        cw = ch / math.cos(math.radians(el))
        cols = len(COLOR_CHECK_ROWS[0])
        top = geo.y(el) - ch
        for x in geo.wrapped(geo.x(az), cols * cw / 2 + 8 * k):
            left = x - cols * cw / 2
            d.rectangle([left - 6 * k, top - 6 * k, left + cols * cw + 6 * k, top + 2 * ch + 6 * k],
                        fill=(60, 60, 60))
            for r, row in enumerate(COLOR_CHECK_ROWS):
                for c, color in enumerate(row):
                    d.rectangle([left + c * cw + 2 * k, top + r * ch + 2 * k,
                                 left + (c + 1) * cw - 2 * k, top + (r + 1) * ch - 2 * k], fill=color)
    im.save(path)


def make_eye_marks(geo, eye, path):
    """Transparent fisheye-sized overlay with the eye letter around the dome."""
    S = geo.S
    im = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    font = ImageFont.truetype(FONT_FILE, int(150 * geo.k))
    color = (255, 120, 0, 255) if eye == "L" else (0, 200, 255, 255)
    for az in range(0, 360, 45):
        for el in EYE_MARK_ELEVATIONS:
            cx, cy = fisheye_point(geo, az, el, 1.0)
            tile = Image.new("RGBA", (int(200 * geo.k), int(200 * geo.k)), (0, 0, 0, 0))
            ImageDraw.Draw(tile).text((tile.width / 2, tile.height / 2), eye, font=font, fill=color, anchor="mm",
                                      stroke_width=int(4 * geo.k), stroke_fill=(0, 0, 0, 255))
            # The letter's top points to the zenith (the image center).
            tile = tile.rotate(-az, resample=Image.BICUBIC, expand=True)
            im.alpha_composite(tile, (int(cx - tile.width / 2), int(cy - tile.height / 2)))
    im.save(path)


def fisheye_point(geo, azimuth, elevation, scale):
    """Pixel of a dome direction in the (scaled) fisheye: front at the bottom, right to the right."""
    r = (90.0 - elevation) / 90.0 * (geo.S / 2)
    a = math.radians(azimuth)
    return ((geo.S / 2 + r * math.sin(a)) * scale, (geo.S / 2 + r * math.cos(a)) * scale)


def motion(geo, fps):
    """Sweep and ring speeds in whole pixels per frame (about one revolution in 17 s and
    one horizon-to-zenith rise in 8.5 s at any frame rate), and the line width."""
    sweep_px = max(1, round(geo.EW / (17.0 * float(fps))))
    rise_px = max(1, round((geo.EH // 2) / (8.5 * float(fps))))
    return sweep_px, rise_px, geo.even(max(4, 8 * geo.k))


def ring_ys(geo, n, fps):
    """Top row of each rising ring in frame n (equirect)."""
    half = geo.EH // 2
    _, rise_px, bar = motion(geo, fps)
    span = half - bar
    return [span - (n * rise_px + r * (span // RINGS)) % span for r in range(RINGS)]


def build_filtergraph(geo, fps, stereo):
    """Filtergraph from the background (input 0) and eye marks (inputs 1, 2) to [vout].

    Only in-place filters (drawtext, drawbox) draw on the equirect canvas: each overlay
    would copy the whole 8192x4096 frame. drawtext with a fixed box (boxw/boxh) and a
    blank text draws the moving rectangles, as its position is evaluated per frame.
    """
    k = geo.k
    rate = f"({fps.numerator}/{fps.denominator})"
    F = f"round(t*{rate})"  # frame index of the current frame
    font = ff_escape_path(FONT_FILE)
    half = geo.EH // 2

    def rect(x, y, w, h, color):
        return (f"drawtext=fontfile='{font}':text=' ':fontsize=8:fontcolor={color}@0:box=1:"
                f"boxcolor={color}:boxborderw=0:boxw={w}:boxh={h}:x='{x}':y='{y}'")

    sweep_px, rise_px, bar = motion(geo, fps)

    f = []
    top = int(geo.y(LINE_TOP_ELEVATION))
    for x0, direction, color in sweep_lines(geo):
        x = f"mod({x0}{'+' if direction > 0 else '-'}{F}*{sweep_px},{geo.EW})"
        f.append(rect(x, top, bar, half - top, color))
        f.append(rect(f"{x}-{geo.EW}", top, bar, half - top, color))  # the part past the right edge
    span = half - bar
    for r in range(RINGS):
        f.append(rect("0", f"{span}-mod({F}*{rise_px}+{r * (span // RINGS)},{span})", geo.EW, bar, "white"))

    num_size = int(110 * k)
    for el, offset in NUMBER_ROWS:
        y = int(geo.y(el) - num_size / 2)
        for j in range(NUMBER_AZIMUTHS):
            for x in geo.wrapped(geo.x(offset + j * 360.0 / NUMBER_AZIMUTHS), 250 * k):
                f.append(f"drawtext=fontfile='{font}':text='%{{eif\\:{F}\\:d\\:6}}':fontsize={num_size}:"
                         f"fontcolor=white:box=1:boxcolor=black@0.85:boxborderw={int(10 * k)}:"
                         f"x={int(x)}-tw/2:y={y}")

    w, h, step = ladder_cell(geo)
    for x0, y0 in ladder_origins(geo):
        f.append(rect(x0, f"{y0}+mod({F},10)*{step}", w, h, "white"))

    t = toggle_size(geo)
    for x0, y0 in toggle_origins(geo):
        for x in geo.wrapped(x0 + t / 2, t):
            f.append(f"drawbox=x={int(x - t / 2)}:y={y0}:w={t}:h={t}:color=white:t=fill:enable='mod({F},2)'")

    S = geo.S
    title = f"SYNC TEST  {fps_label(fps)} fps  {'STEREO SBS' if stereo else 'MONO'}"
    tc = (f"%{{eif\\:floor({F}/{rate}/3600)\\:d\\:2}}\\:"
          f"%{{eif\\:mod(floor({F}/{rate}/60),60)\\:d\\:2}}\\:"
          f"%{{eif\\:mod(floor({F}/{rate}),60)\\:d\\:2}}  F%{{eif\\:mod({F},10)\\:d\\:1}}")
    f += [
        f"v360=input=e:output=fisheye:h_fov=180:v_fov=180:pitch=90:w={S}:h={S}:interp=linear",
        f"drawtext=fontfile='{font}':text='{title}':fontsize={int(64 * k)}:fontcolor=white:"
        f"x=(w-tw)/2:y=h/2-{int(260 * k)}",
        f"drawtext=fontfile='{font}':text='%{{eif\\:{F}\\:d\\:6}}':fontsize={int(230 * k)}:fontcolor=white:"
        f"box=1:boxcolor=black@0.85:boxborderw={int(16 * k)}:x=(w-tw)/2:y=(h-th)/2",
        f"drawtext=fontfile='{font}':text='{tc}':fontsize={int(64 * k)}:fontcolor=white:"
        f"x=(w-tw)/2:y=h/2+{int(170 * k)}",
    ]

    # The static images are decoded and converted once, then repeated by the loop
    # filter, with exact 1/fps timestamps (setpts) and frame rate (fps).
    timing = f"settb=expr={fps.denominator}/{fps.numerator},setpts=N,fps={fps.numerator}/{fps.denominator}"
    lines = [f"[0:v]format=yuv420p,setsar=1,loop=loop=-1:size=1:start=0,{timing}," + ",".join(f)]
    if not stereo:
        lines[0] += ",format=yuv420p[vout]"
    else:
        lines[0] += ",split[eyeL][eyeR]"
        for eye, idx in (("L", 1), ("R", 2)):
            lines.append(f"[{idx}:v]format=yuva420p,loop=loop=-1:size=1:start=0,{timing}[mk{eye}]")
            lines.append(f"[eye{eye}][mk{eye}]overlay=0:0:format=yuv420:shortest=1[ov{eye}]")
        lines.append("[ovL][ovR]hstack=inputs=2,format=yuv420p[vout]")
    return ";\n".join(lines) + "\n", sweep_px, rise_px


def encoder_args(codec, cq):
    if codec in ("hevc_nvenc", "h264_nvenc"):
        return ["-c:v", codec, "-preset", "p5", "-rc", "vbr", "-cq", str(cq), "-b:v", "0", "-bf", "2",
                "-spatial-aq", "1", "-profile:v", "main" if codec == "hevc_nvenc" else "high"]
    if codec == "libx265":
        return ["-c:v", "libx265", "-preset", "medium", "-crf", str(cq), "-tag:v", "hvc1"]
    if codec == "libx264":
        return ["-c:v", "libx264", "-preset", "medium", "-crf", str(cq)]
    raise SystemExit(f"Unsupported codec {codec}")


def verify(args, geo, fps, stereo, path, frames_expected):
    """Check the timestamps of the whole file and the content of every frame at the start."""
    import numpy as np
    exe = ".exe" if args.ffmpeg.lower().endswith(".exe") else ""
    ffprobe = os.path.join(os.path.dirname(args.ffmpeg), "ffprobe" + exe)
    if not os.path.exists(ffprobe):
        ffprobe = shutil.which("ffprobe") or "ffprobe"
    probe = subprocess.run([ffprobe, "-v", "error", "-select_streams", "v:0", "-show_entries", "packet=pts",
                            "-show_entries", "stream=time_base", "-of", "json", path],
                           capture_output=True, text=True, check=True)
    info = json.loads(probe.stdout)
    pts = sorted(int(p["pts"]) for p in info["packets"])
    tb = Fraction(info["streams"][0]["time_base"])
    problems = []
    if len(pts) != frames_expected:
        problems.append(f"{len(pts)} frames, expected {frames_expected}")
    steps = {b - a for a, b in zip(pts, pts[1:])}
    if len(steps) != 1 or Fraction(next(iter(steps))) * tb != 1 / fps:
        problems.append(f"frame durations are not a constant 1/{fps_label(fps)} s: {sorted(steps)[:5]}")

    # Decode the start at a quarter of the size, luma only, and check every frame.
    scale = 0.25
    s = int(geo.S * scale)
    eyes = 2 if stereo else 1
    n_check = int(min(args.verify_seconds * fps, frames_expected))
    dec = subprocess.Popen([args.ffmpeg, "-v", "error", "-i", path, "-map", "0:v:0", "-frames:v", str(n_check),
                            "-vf", f"scale={s * eyes}:{s}:flags=area", "-pix_fmt", "gray", "-f", "rawvideo", "pipe:1"],
                           stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
    w, h, step = ladder_cell(geo)
    tsize = toggle_size(geo)
    _, _, bar = motion(geo, fps)
    toggle_row = (toggle_origins(geo)[0][1], tsize)
    lines = sweep_lines(geo)
    margin = 8 * geo.k

    def ring_crosses(row, n):
        # A white ring lights every check point in a row while it passes it.
        top, height = row
        return any(y + bar + margin > top and y - margin < top + height for y in ring_ys(geo, n, fps))

    def line_crosses(x_center, half_width, n):
        # A meridian line lights the check points of an item while it passes it.
        for line in lines:
            center = line_x(geo, fps, line, n) + bar / 2
            if abs((center - x_center + geo.EW / 2) % geo.EW - geo.EW / 2) < half_width + bar / 2 + margin:
                return True
        return False

    ladders = [(x0 + w / 2,
                [fisheye_point(geo, geo.azimuth(x0 + w / 2), geo.elevation(y0 + i * step + h / 2), scale)
                 for i in range(10)])
               for x0, y0 in ladder_origins(geo)]
    toggles = [(geo.x(az), fisheye_point(geo, az, TOGGLE_ELEVATION, scale)) for az in TOGGLE_AZIMUTHS]

    def lum(img, pt, ox):
        x, y = int(round(pt[0])) + ox, int(round(pt[1]))
        return float(img[y - 1:y + 2, x - 1:x + 2].mean())

    n = 0
    frame_bytes = s * eyes * s
    while n < n_check and len(problems) < 10:
        buf = dec.stdout.read(frame_bytes)
        if len(buf) < frame_bytes:
            problems.append(f"decoded only {n} of {n_check} frames")
            break
        img = np.frombuffer(buf, np.uint8).reshape(s, s * eyes)
        for e in range(eyes):
            ox = e * s
            where = f"frame {n}" + (f" ({'LR'[e]})" if stereo else "")
            # Items a moving line passes in this frame are skipped; a ring passing the
            # ladders lights at most one more cell.
            if not ring_crosses(toggle_row, n):
                patches = [p for x, p in toggles if not line_crosses(x, tsize / 2, n)]
                lit = sum(lum(img, p, ox) > 128 for p in patches)
                expected = len(patches) if n % 2 else 0
                if abs(lit - expected) > 1:
                    problems.append(f"{where}: {lit} of {len(patches)} odd-frame patches lit, expected {expected}")
            wrong = checked = 0
            for x, cells in ladders:
                if line_crosses(x, w / 2, n):
                    continue
                checked += 1
                on = [i for i, v in enumerate(lum(img, p, ox) for p in cells) if v > 128]
                if n % 10 not in on or len(on) > 2:
                    wrong += 1
            if wrong > 1:
                problems.append(f"{where}: {wrong} of {checked} ladders not on step {n % 10}")
        n += 1
    dec.stdout.close()
    dec.wait()
    return problems, n


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--out", default="sync-test-output", help="output folder")
    ap.add_argument("--ffmpeg", default=shutil.which("ffmpeg") or "ffmpeg", help="ffmpeg executable")
    ap.add_argument("--size", type=int, default=4096, help="fisheye size per eye in pixels (default 4096)")
    ap.add_argument("--fps", nargs="+", default=["30", "60"], help="frame rates, e.g. 30 60 59.94 (default 30 60)")
    ap.add_argument("--layouts", nargs="+", default=["mono", "stereo"], choices=["mono", "stereo"])
    ap.add_argument("--duration", type=float, default=600, help="seconds (default 600)")
    ap.add_argument("--codec", default="hevc_nvenc", choices=["hevc_nvenc", "h264_nvenc", "libx265", "libx264"])
    ap.add_argument("--cq", type=int, default=20, help="constant quality (NVENC cq / x26x crf, default 20)")
    ap.add_argument("--gop", type=float, default=1.0, help="keyframe interval in seconds (default 1)")
    ap.add_argument("--jobs", type=int, default=4, help="files encoded in parallel (default 4)")
    ap.add_argument("--no-verify", dest="verify", action="store_false", help="skip checking the finished files")
    ap.add_argument("--verify-seconds", type=float, default=21, help="seconds of content to check (default 21)")
    args = ap.parse_args()

    if args.size % 16:
        raise SystemExit("--size must be a multiple of 16")
    os.makedirs(args.out, exist_ok=True)
    geo = Geometry(args.size)
    assets = os.path.join(args.out, f"_assets_{args.size}")
    os.makedirs(assets, exist_ok=True)
    bg = os.path.join(assets, "background_equirect.png")
    marks = {e: os.path.join(assets, f"eye_{e}.png") for e in "LR"}
    make_background(geo, bg)
    for e, p in marks.items():
        make_eye_marks(geo, e, p)

    codec_tag = {"hevc_nvenc": "hevc", "libx265": "hevc", "h264_nvenc": "h264", "libx264": "h264"}[args.codec]
    jobs = []
    for layout in args.layouts:
        stereo = layout == "stereo"
        for fps_text in args.fps:
            fps = parse_fps(fps_text)
            frames = int(round(args.duration * fps))
            w = args.size * (2 if stereo else 1)
            name = f"synctest_fisheye_{layout}_{w}x{args.size}_{fps_label(fps).replace('.', 'p')}fps_{codec_tag}.mp4"
            out = os.path.join(args.out, name)
            graph, sweep_px, rise_px = build_filtergraph(geo, fps, stereo)
            graph_file = os.path.join(assets, name + ".filtergraph.txt")
            with open(graph_file, "w", newline="\n") as fh:
                fh.write(graph)

            rate = f"{fps.numerator}/{fps.denominator}"
            cmd = [args.ffmpeg, "-hide_banner", "-loglevel", "warning", "-stats", "-stats_period", "10", "-y", "-i", bg]
            if stereo:
                cmd += ["-i", marks["L"], "-i", marks["R"]]
            cmd += ["-/filter_complex", graph_file, "-map", "[vout]",
                    "-frames:v", str(frames), "-fps_mode", "passthrough", "-g", str(max(1, round(args.gop * fps))),
                    "-color_primaries", "bt709", "-color_trc", "bt709", "-colorspace", "bt709", "-color_range", "tv"]
            cmd += encoder_args(args.codec, args.cq)
            cmd += ["-an", "-movflags", "+faststart", out]
            note = (f"{frames} frames, sweep {sweep_px} px/frame ({sweep_px * 360.0 / geo.EW:.3f} deg/frame), "
                    f"ring {rise_px} px/frame ({rise_px * 180.0 / geo.EH:.3f} deg/frame)")
            jobs.append(dict(name=name, out=out, cmd=cmd, fps=fps, stereo=stereo, frames=frames, note=note,
                             log=os.path.join(assets, name + ".log")))

    def run(job):
        t0 = time.time()
        with open(job["log"], "w") as log:
            rc = subprocess.run(job["cmd"], stdout=log, stderr=subprocess.STDOUT).returncode
        return job, rc, time.time() - t0

    for job in jobs:
        print(f"queued {job['name']}: {job['note']}", flush=True)
    failed = False
    with ThreadPoolExecutor(max_workers=max(1, args.jobs)) as pool:
        for job, rc, secs in pool.map(run, jobs):
            if rc != 0:
                failed = True
                print(f"FAILED {job['name']} (ffmpeg exit {rc}); see {job['log']}", flush=True)
                continue
            line = f"encoded {job['name']} in {secs / 60:.1f} min"
            if args.verify:
                problems, checked = verify(args, geo, job["fps"], job["stereo"], job["out"], job["frames"])
                if problems:
                    failed = True
                    line += "\n   VERIFY FAILED:\n   " + "\n   ".join(problems)
                else:
                    line += (f"; verified: {job['frames']} frames at a constant 1/{fps_label(job['fps'])} s, "
                             f"odd-frame patches and ladders correct in all {checked} frames checked")
            print(line, flush=True)
    sys.exit(1 if failed else 0)


if __name__ == "__main__":
    main()
