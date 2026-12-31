#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Run C-Play as a real local SGCT cluster and compare rendered video frames."""

import argparse
import copy
import csv
import json
import math
import os
from pathlib import Path
import re
import shutil
import socket
import subprocess
import tempfile
import time
from typing import NamedTuple


ROLES = ("master", "node1", "node2")
FPS = 30
FRAME_COUNT = 6 * FPS
MAX_LOOP_SKEW_MS = int(os.environ.get("CPLAY_PLAYBACK_MAX_LOOP_SKEW_MS", "100"))
HWDEC = os.environ.get("CPLAY_PLAYBACK_HWDEC", "no")
CODEC = os.environ.get("CPLAY_PLAYBACK_CODEC", "mpeg4")
# How far these scenarios put node1 ahead of the master, and node2 behind it.
OFFSET_MS = {"frame-sync": 250, "loop-check": 400, "slide-section": 400, "slide-pause": 200}
# Number of final frames missing from each node's own copy.
SHORTER_BY = {"loop-ahead": 1, "loop-ahead-2": 2, "loop-ahead-3": 3}
REJOIN_MASTER = 225
REJOIN_COPY = 135
BOTH_SHORTER = ("rejoin-shorter-both", "rejoin-shorter-sound")
# The master's clip has a sound track.
SOUND = ("loop-sound", "frame-offset", "rejoin-loop", "rejoin-shorter-sound")


class Frame(NamedTuple):
    ms: int
    phase: str
    number: int
    paused: bool
    mix: int
    visibility: int
    foreground: int


def require(condition, message):
    if not condition:
        raise RuntimeError(message)


def make_cluster(root, large=False):
    example = Path(__file__).resolve().parents[1] / "help/sgct/master_and_node_simple.json"
    config = json.loads(example.read_text(encoding="utf-8"))
    nodes = config["nodes"]
    nodes.append(copy.deepcopy(nodes[1]))
    # Reserve distinct sync and data ports until all have been chosen.
    ports = []
    try:
        for i, node in enumerate(nodes):
            node["address"] = f"127.0.0.{i + 1}"
            node["windows"][0]["size"] = {"x": 1920, "y": 1080} if large and i else {"x": 320, "y": 180}
            for key in ("port", "datatransferport"):
                sock = socket.socket()
                ports.append(sock)
                sock.bind(("127.0.0.1", 0))
                node[key] = sock.getsockname()[1]
        path = root / "cluster.json"
        path.write_text(json.dumps(config), encoding="utf-8")
        return path
    finally:
        for sock in ports:
            sock.close()


def make_clip(ffmpeg, clip, env, seconds, second=False, sound=False, fps=FPS, large=False):
    # The halves of the barcode come from different clips. Each contains
    # a white reference bar and 9 frame number bits, least significant first.
    x = 160 if second else 0
    bars = ["drawbox=0:78:320:24:black:fill", f"drawbox={x}:78:16:24:white:fill"]
    bars += [f"drawbox={x + 16 * (bit + 1)}:78:16:24:white:fill:enable='bitand(n,{1 << bit})'"
             for bit in range(9)]
    if large:
        # The texture may be inverted. Put the same marker on both scanlines.
        bars += [bar.replace(":78:", ":4218:") for bar in bars]
        encoder = ["-c:v", "hevc_nvenc", "-bf", "2", "-preset", "p3", "-b:v", "115M",
                   "-maxrate", "160M", "-bufsize", "230M"]
    elif CODEC == "h264":
        encoder = ["-c:v", "libx264", "-crf", "18", "-bf", "0", "-sc_threshold", "0", "-threads", "1"]
    else:
        require(CODEC == "mpeg4", f"Unsupported test codec: {CODEC}")
        encoder = ["-c:v", "mpeg4", "-q:v", "3"]
    # A silent track is enough. The master has to play it, which takes longer to start again.
    audio = ["-f", "lavfi", "-i", f"anullsrc=r=48000:cl=stereo:d={seconds}"] if sound else []
    size = "7680x4320" if large else "320x180"
    subprocess.run([ffmpeg, "-nostdin", "-v", "error", "-f", "lavfi", "-i",
                    f"testsrc2=size={size}:rate={fps}:duration={seconds}", *audio, "-vf", ",".join(bars),
                    *(["-c:a", "aac"] if sound else ["-an"]), *encoder, "-g", "90" if large else "15", str(clip)],
                   env=env, timeout=120 if large else 15, check=True)


def start(exe, env, config, index, cwd, hwdec=HWDEC):
    options = cwd / "data/mpv-conf/test"
    options.mkdir(parents=True)
    (cwd / "data/log").mkdir()
    (cwd / "data/http-server-conf.json").write_text('{"run":"no"}')
    settings = {"hwdec": hwdec, "vd-lavc-threads": "2"}
    if hwdec != "no" and CODEC == "mpeg4":
        # mpv's default hardware codec allowlist omits MPEG-4 Part 2.
        settings["hwdec-codecs"] = "all"
    (options / "all.json").write_text(json.dumps(settings))
    # This output keeps the time of a real one. The test then needs no audio device.
    (options / "master-only.json").write_text('{"ao": "null"}')
    (options / "nodes-only.json").write_text("{}")
    args = [str(exe), "--config", str(config), "--local", str(index),
            "--mpvconf", "test", "--logfile", "player.log"]
    args += ["--client"] if index else ["--loadfile", str(config.parent / "test.mp4")]
    with (cwd / "console.log").open("wb") as log:
        return subprocess.Popen(args, cwd=cwd, env=env, stdin=subprocess.DEVNULL,
                                stdout=log, stderr=subprocess.STDOUT)


def launch(exe, runtime, root, scenario, nvdec_8k=None):
    env = os.environ.copy()
    env["PATH"] = str(runtime) + os.pathsep + env["PATH"]
    if scenario == "rejoin-shorter-frame":
        # The replacement has about 1.4 seconds to join before the first
        # boundary. Warming up an unused web renderer can take longer.
        env["CPLAY_PREPARE_WEB"] = "0"
    ffmpeg = shutil.which("ffmpeg", path=env["PATH"])
    require(ffmpeg, f"FFmpeg is missing from {runtime} and PATH")
    clip = root / "test.mp4"
    seconds = {"loop-sync": 2, "loop-sound": 2, **dict.fromkeys(SHORTER_BY, 2), "rejoin": 14, "rejoin-loop": 1,
               "rejoin-shorter": REJOIN_MASTER / FPS, **dict.fromkeys(BOTH_SHORTER, REJOIN_MASTER / FPS),
               "rejoin-shorter-frame": (REJOIN_COPY + .5) / FPS,
               "transition": 10, "frame-sync": 10, "continuous-sync": 16, "loop-check": 10,
               "slide-section": 8, "slide-pause": 8}.get(scenario, 6)
    make_clip(ffmpeg, clip, env, seconds, sound=scenario in SOUND)
    if nvdec_8k:
        own = root / "test_NODES/127.0.0.2/test.mp4"
        own.parent.mkdir(parents=True)
        make_clip(nvdec_8k, own, env, seconds, large=True)
        other = root / "test_NODES/127.0.0.3/test.mp4"
        other.parent.mkdir(parents=True)
        shutil.copyfile(own, other)
    if scenario.startswith("rejoin-shorter"):
        for index in (2, 3) if scenario in BOTH_SHORTER else (3,):
            own = root / f"test_NODES/127.0.0.{index}/test.mp4"
            own.parent.mkdir(parents=True)
            make_clip(ffmpeg, own, env, REJOIN_COPY / FPS)
    if scenario in SHORTER_BY:
        # End in the middle of the last picture so rounding cannot add another.
        for index in (2, 3):
            own = root / f"test_NODES/127.0.0.{index}/test.mp4"
            own.parent.mkdir(parents=True)
            make_clip(ffmpeg, own, env, seconds - (SHORTER_BY[scenario] + .5) / FPS)
    if scenario == "timing-mismatch":
        # Identical six-second duration, 150 frames on node2 versus 180 on the master.
        own = root / "test_NODES/127.0.0.3/test.mp4"
        own.parent.mkdir(parents=True)
        make_clip(ffmpeg, own, env, seconds, fps=25)
    if scenario in ("load-failure", "timing-mismatch", "transition", "rapid"):
        make_clip(ffmpeg, root / "other.mp4", env, 6, second=True)
    if scenario == "load-failure":
        # Exercise C-Play's per-node file resolution and mpv's actual error path.
        broken = root / "test_NODES/127.0.0.3/test.mp4"
        broken.parent.mkdir(parents=True)
        broken.write_bytes(b"Invalid video for the second node")
    if scenario.startswith("rejoin"):
        subprocess.run([ffmpeg, "-nostdin", "-v", "error", "-i", str(clip),
                        "-frames:v", "1", str(root / "foreground.png")],
                       env=env, timeout=15, check=True)
    if os.name == "nt":
        if scenario == "playback":
            # Exercise the same startup path as C-Troll when Qt's adapter probe
            # rejects desktop OpenGL but SGCT can still use it (disconnected RDP).
            env.pop("QT_OPENGL", None)
            buglist = root / "qt-gl-buglist.json"
            buglist.write_text(json.dumps({"entries": [
                {"id": 1, "description": "Simulate Qt rejecting desktop OpenGL on Windows",
                 "os": {"type": "win"}, "features": ["disable_desktopgl"]}
            ]}), encoding="utf-8")
            env["QT_OPENGL_BUGLIST"] = str(buglist)
        env["QT_PLUGIN_PATH"] = str(runtime / "plugins")
        env["QML_IMPORT_PATH"] = str(runtime / "qml")
        env["QTWEBENGINEPROCESS_PATH"] = str(runtime / "QtWebEngineProcess.exe")
        env["QTWEBENGINE_RESOURCES_PATH"] = str(runtime / "resources")
        env["QTWEBENGINE_LOCALES_PATH"] = str(runtime / "translations/qtwebengine_locales")
    env["CPLAY_PLAYBACK_TEST"] = scenario
    config = make_cluster(root, large=bool(nvdec_8k))
    processes = {}
    try:
        for index, role in enumerate(ROLES):
            offset = {}
            if index and scenario in OFFSET_MS:
                offset["CPLAY_PLAYBACK_OFFSET_MS"] = str(OFFSET_MS[scenario] * (1 if index == 1 else -1))
            hwdec = ("nvdec" if index else "no") if nvdec_8k else HWDEC
            processes[role] = start(exe, env | offset, config, index, root / role, hwdec)
        deadline = time.monotonic() + 45
        trace = root / "master/frames.csv"
        while time.monotonic() < deadline:
            codes = {role: p.poll() for role, p in processes.items()}
            require(all(code in (None, 0) for code in codes.values()), f"Player exited abnormally: {codes}")
            if None not in codes.values():
                return
            if scenario.startswith("rejoin") and trace.exists():
                # Restart only the process this launcher created. Keep both
                # traces to prove the old process played before the interruption.
                phases = trace.read_bytes()
                if "node2" in processes and b",disconnect," in phases:
                    require(codes["node2"] is None, "Node exited before disconnect")
                    processes["node2"].kill()
                    processes["node2"].wait(timeout=3)
                    del processes["node2"]
                    print("Stopped node2 during playback")
                if "restarted" not in processes and b",restart," in phases:
                    processes["restarted"] = start(exe, env, config, 2, root / "restarted")
                    print("Restarted node2 with the original cluster configuration")
            time.sleep(0.05)
        missing = [role for role in processes if not (root / role / "frames.csv").exists()]
        raise RuntimeError(f"Cluster timed out (exit codes {codes}, no frames from {missing})")
    finally:
        for process in processes.values():
            if process.poll() is None:
                process.kill()
            process.wait(timeout=3)


def check_decoder(root, role, hwdec=None, codec=None):
    # Check mpv's decoder selection after the run. Loading an interop driver
    # alone does not mean the clip was actually hardware decoded.
    log = (root / role / "console.log").read_text(encoding="utf-8", errors="replace")
    hardware = set(re.findall(r"Using hardware decoding \(([^)]+)\)", log))
    software = "Using software decoding." in log
    hwdec = hwdec or HWDEC
    print(f"{role}: {codec or CODEC}, requested hwdec={hwdec}, hardware={sorted(hardware)}, software={software}")
    if codec == "hevc":
        require("hevc 7680x4320" in log, f"{role}: did not load the 8K copy")
    if hwdec == "no":
        require(software and not hardware, f"{role}: software decoding not confirmed")
    else:
        require(hardware and not software, f"{role}: hardware decoding not confirmed or fell back to software")
        if not hwdec.startswith("auto"):
            require(hardware == {hwdec}, f"{role}: unexpected hardware decoder")


def frames(root, role):
    with (root / role / "frames.csv").open(newline="") as stream:
        rows = [Frame(int(ms), phase, int(number), bool(int(paused)), int(mix), int(alpha), int(fg))
                for ms, phase, number, paused, mix, alpha, fg in csv.reader(stream)]
    require(rows, f"{role}: no frame samples")
    return rows


def check_speed(label, part, missing=0):
    require(len(part) >= 4, f"{label}: insufficient samples")
    seconds = (part[-1].ms - part[0].ms) / 1000
    if missing:
        # A shorter copy has to wait for the missing pictures on each turn.
        # Exclude only observed pauses, capped at the known duration difference.
        paused = sum(b.ms - a.ms for a, b in zip(part, part[1:]) if a.paused) / 1000
        seconds -= min(paused, missing / FPS)
    advance = (part[-1].number - part[0].number) / FPS
    distinct = len({f.number for f in part})
    require(seconds >= 0.4 and abs(advance - seconds) <= 0.15 and distinct >= FPS / 2 * seconds,
            f"{label}: {distinct} distinct frames, advanced {advance:.3f}s in {seconds:.3f}s")


PAUSED = {"ready", "pause", "seek", "back", "finish", "settled"}


def check_samples(label, part, start, end, max_gap=250):
    require(len(part) >= 4, f"{label}: only {len(part)} frame samples")
    times = [start] + [f.ms for f in part] + [end]
    gap = max(b - a for a, b in zip(times, times[1:]))
    require(gap <= max_gap, f"{label}: {gap} ms without a frame sample")
    require(all(f.number >= 0 for f in part), f"{label}: missing video or unreadable marker")


def loop_boundaries(label, part, length, count):
    wraps = []
    holds = []
    for i in range(1, len(part)):
        before, after = part[i - 1].number, part[i].number
        if after >= before:
            continue
        require(before >= length - 4 and after <= 3,
                f"{label}: unexpected rewind from frame {before} to {after}")
        last = i - 1
        while last and part[last - 1].number == before:
            last -= 1
        holds.append(part[i].ms - part[last].ms)
        wraps.append(i)
    require(len(wraps) == count, f"{label}: expected {count} loops, saw {len(wraps)}")
    print(f"{label} last-frame holds (ms): {holds}")
    require(max(holds) <= 150, f"{label}: held the last frame for {max(holds)} ms")
    return wraps


def check_phase(role, phase, part, start, end, previous, loop_frames=None):
    label = f"{role} {phase}"
    check_samples(label, part, start, end)
    playing = phase not in PAUSED
    require(all(f.paused != playing for f in part), f"{label}: unexpected pause state")
    second = phase in ("recovered", "taken", "settled", "resume")
    require(all(abs(f.mix - (100 if second else 0)) <= 5 for f in part),
            f"{label}: wrong clip on screen")
    numbers = [f.number for f in part]
    if not playing:
        require(max(numbers) - min(numbers) <= 1, f"{label}: moved while paused")
        # A pause should hold the picture that was playing when commanded.
        target = {"ready": 0, "seek": 4.25 * FPS, "back": 2.25 * FPS,
                  "settled": 2.5 * FPS}.get(phase, previous.number)
        difference = abs(numbers[-1] - target)
        if loop_frames:
            require(max(numbers) < loop_frames, f"{label}: outside the loop")
            difference = min(difference, loop_frames - difference)
        require(difference <= 2,
                f"{label}: frame {numbers[-1]}, expected {target}")
        return
    if phase in ("play", "loop", "resume", "resync"):
        expected = previous.number + (part[0].ms - previous.ms) * FPS / 1000
        require(abs(numbers[0] - expected) <= 4, f"{label}: playback resumed at the wrong position")
    if phase != "loop":
        require(all(a - b <= FRAME_COUNT / 2 for a, b in zip(numbers, numbers[1:])),
                f"{label}: unexpected wrap")
        check_speed(label, part)
        return
    i, = loop_boundaries(label, part, FRAME_COUNT, 1)
    # File looping may briefly hold the last frame and resync the nodes.
    # Measure normal speed on both sides and compare the actual wrap times separately.
    last = numbers.index(numbers[i - 1])
    check_speed(label + " before wrap", part[:last + 1])
    check_speed(label + " after wrap", [f for f in part if f.ms >= part[i].ms + 300])
    return part[i].ms


def compare(role, phase, master, node, loop_frames=None, limit=3, max_drift=7, coverage=0.9):
    label = f"{role} {phase}"
    errors = []
    for ref in master:
        nearest = min(node, key=lambda f: abs(f.ms - ref.ms))
        if abs(nearest.ms - ref.ms) <= 40:
            if loop_frames:
                require(0 <= ref.number < loop_frames and 0 <= nearest.number < loop_frames,
                        f"{label}: outside the loop of {loop_frames} frames ({ref.number}, {nearest.number})")
            diff = abs(nearest.number - ref.number)
            errors.append(min(diff, loop_frames - diff) if loop_frames else diff)
    require(len(errors) >= coverage * len(master), f"{label}: insufficient simultaneous samples")
    p95 = sorted(errors)[math.ceil(len(errors) * 0.95) - 1]
    peak = max(errors)
    print(f"{label}: {len(errors)} pairs, frame drift p95 {p95}, max {peak}")
    if phase not in PAUSED:
        require(p95 <= limit and peak <= max_drift, f"{label}: out of sync")
    else:
        require(peak <= 2, f"{label}: paused on a different frame")


def check_transition(streams):
    master = streams["master"]
    start = phase_frames(master, "prepare")[-1].ms
    end = phase_frames(master, "taken")[0].ms + 150
    for role, stream in streams.items():
        part = [f for f in stream if start <= f.ms <= end]
        check_samples(f"{role} dissolve", part, start, end)
        levels = [f.mix for f in part]
        require(levels[0] <= 5 and levels[-1] >= 95 and len(set(levels)) >= 15,
                f"{role}: expected a gradual dissolve from A to B")
        require(all(-3 <= b - a <= 20 for a, b in zip(levels, levels[1:])),
                f"{role}: dissolve reversed or jumped")
        # At mid-fade the master switches which set of frame bits it can
        # read. Nodes expose the incoming texture throughout the dissolve.
        if role == "master":
            check_speed("master outgoing", [f for f in part if f.mix < 45])
        check_speed(f"{role} incoming", [f for f in part if f.mix > 55])
        if role != "master":
            peak = max(abs(f.mix - min(master, key=lambda ref: abs(f.ms - ref.ms)).mix)
                       for f in part)
            print(f"{role}: maximum dissolve difference {peak} percentage points")
            require(peak <= 15, f"{role}: dissolve out of sync")


def phase_frames(master, phase):
    window = [f for f in master if f.phase == phase]
    require(window, f"Master never reached {phase}")
    return window


def check_offline(streams):
    offline = phase_frames(streams["master"], "offline")
    require(streams["node2"][-1].ms < offline[0].ms and streams["restarted"][0].ms > offline[-1].ms,
            "Node2 must be offline during the change to the show")


def rejoined_frames(streams, end):
    """Return all playback from the replacement's first valid, unpaused picture."""
    check_offline(streams)
    master = streams["master"]
    restart = phase_frames(master, "restart")[0].ms
    start = phase_frames(master, "rejoined")[0].ms
    first = next((f for f in streams["restarted"] if f.ms >= restart and not f.paused and f.number >= 0), None)
    require(first and first.ms <= min(start, restart + 5000), "Restarted node did not start playing within five seconds")
    # The returned node must recover the image and opacity set while it was absent.
    for role in ("node1", "restarted"):
        part = [f for f in streams[role] if start <= f.ms <= end]
        require(part and all(f.visibility == 65 and f.foreground == 40 for f in part),
                f"{role}: did not recover video visibility and foreground layer")
    return [f for f in streams["restarted"] if first.ms <= f.ms <= end]


def check_rejoin(streams):
    master = streams["master"]
    start = phase_frames(master, "play")[0].ms + 350
    end = phase_frames(master, "rejoined")[-1].ms - 35
    continuous = {role: [f for f in streams[role] if start <= f.ms <= end]
                  for role in ("master", "node1")}
    for role, part in continuous.items():
        check_phase(role, "continuous", part, start, end, None)
    compare("node1", "continuous", continuous["master"], continuous["node1"])
    # On the dome, a node is seen next to the other nodes, not to the master. Samples of two
    # players in sync are up to a frame apart.
    resumed = rejoined_frames(streams, end)
    check_samples("restarted playback", resumed, resumed[0].ms, end, max_gap=100)
    require(all(not f.paused for f in resumed), "Restarted node paused after catching up")
    compare("restarted to node1", "rejoined", resumed, continuous["node1"], limit=1, max_drift=1, coverage=1.)


def check_loop_samples(label, part, start, end, length, waits, max_gap=150):
    # A stall on all players would otherwise pass a relative timing check.
    check_samples(label, part, start, end, max_gap)
    # Nodes may wait only at the beginning of a turn. When the wait starts,
    # the last picture can still be on screen.
    early, late = (FPS / 2, length - 4) if waits else (0, length)
    require(all(not (f.paused and early <= f.number < late) and f.number < length for f in part),
            f"{label}: interrupted playback")


def check_loops(streams, phase, count, first=0, waits=False, offset_ms=0, length=2 * FPS, window=None,
                slack=0, missing=0):
    """Measure successive restarts without pause, seek or reload commands.

    The slack is how many frames more than usual nodes may be away from the master.
    """
    playing = phase_frames(streams["master"], phase)
    # Give the speed controller time to reach a deliberate offset before the first wrap.
    start, end = window or (playing[0].ms + (4000 if offset_ms else 350), playing[-1].ms - 50)
    restarts = {}
    parts = {role: [f._replace(number=f.number - first) for f in stream if start <= f.ms <= end]
             for role, stream in streams.items()}
    for role, part in parts.items():
        label = f"{role} {phase}"
        check_loop_samples(label, part, start, end, length, waits and role != "master")
        wraps = loop_boundaries(label, part, length, count)
        if missing and role != "master":
            check_shorter_waits(label, part, wraps, length - 1 - missing)
        restarts[role] = [part[i].ms for i in wraps]
        for i, j in zip(wraps, wraps[1:]):
            check_speed(f"{label} between restarts", part[i:j], missing if role != "master" else 0)
    target = parts["master"]
    if offset_ms:
        target = [f._replace(number=(f.number + round(offset_ms * FPS / 1000)) % length) for f in target]
    for role in ROLES[1:]:
        offsets = [n - m for n, m in zip(restarts[role], restarts["master"])]
        print(f"{role} {phase} restarts relative to master (ms): {offsets}")
        require(max(abs(delta + offset_ms) for delta in offsets) <= MAX_LOOP_SKEW_MS + slack * 1000 / FPS,
                f"{role} {phase}: excessive loop skew for {offset_ms} ms offset")
        compare(role, phase, target, parts[role], length, limit=3 + slack)
    compare("node2 to node1", phase, parts["node1"], parts["node2"], length)


def check_shorter_waits(label, part, wraps, last):
    # A pause can begin while the previous turn's last picture is still
    # displayed. Count transitions between midpoints so it belongs to the
    # upcoming wrap, even when it continues onto frame zero.
    midpoints = [0] + [(a + b) // 2 for a, b in zip(wraps, wraps[1:])] + [len(part)]
    starts = []
    for turn, (a, b) in enumerate(zip(midpoints, midpoints[1:]), 1):
        waits = []
        for i in range(a, b):
            f = part[i]
            if f.paused:
                require(f.number in (0, 1, 2, last), f"{label}: waited too late, with frame {f.number}")
                if not i or not part[i - 1].paused:
                    waits.append(f.number)
        require(len(waits) <= 1, f"{label}: multiple waits on turn {turn}, frames {waits}")
        starts.append(waits[0] if waits else None)
    print(f"{label} wait start frames per turn: {starts}")


def check_shorter_loops(streams, missing):
    last = 2 * FPS - 1 - missing
    for role in ROLES[1:]:
        require(max(f.number for f in streams[role]) == last, f"{role}: expected a copy ending at frame {last}")
    check_loops(streams, "play", 6, waits=True, slack=2, missing=missing)


def check_rejoin_loop(streams):
    """The loop is too short to line up in, but the restarted node must follow it like the other node."""
    master = streams["master"]
    last_playing = phase_frames(master, "rejoined")[-1]
    end = last_playing.ms
    resumed = rejoined_frames(streams, end)
    start = resumed[0].ms
    live = {"master": master, "node1": streams["node1"], "node2": resumed}
    # Compare complete turns between midpoints. The two partial turns at the
    # edges may wrap on only one player, but every released picture still counts.
    for role, stream in live.items():
        part = [f for f in stream if start <= f.ms <= end]
        check_loop_samples(f"{role} rejoined", part, start, end, FPS, role != "master", max_gap=100)
        # At 30 fps even a 100 ms gap plus rounding spans at most four pictures.
        require(all((b.number - a.number) % FPS <= 4 for a, b in zip(part, part[1:])),
                f"{role} rejoined: unexpected rewind or jump")
    midpoints = [b.ms + 500 for a, b in zip(master, master[1:])
                 if start <= a.ms < b.ms <= end - 500 and b.number < a.number]
    require(len(midpoints) >= 3, "master rejoined: fewer than two complete turns")
    check_loops(live, "rejoined", len(midpoints) - 1, waits=True, length=FPS,
                window=(midpoints[0], midpoints[-1]))
    compare("restarted to node1", "rejoined", resumed, streams["node1"], FPS, max_drift=3, coverage=1.)
    compare("restarted to master", "rejoined", resumed, master, FPS, coverage=1.)

    check_rejoin_finish(streams, last_playing, FPS)


def check_rejoin_finish(streams, last_playing, length):
    master = streams["master"]
    finish = phase_frames(master, "finish")
    start, end = finish[0].ms + 350, finish[-1].ms - 35
    stopped = {role: [f for f in streams[role] if start <= f.ms <= end]
               for role in ("master", "node1", "restarted")}
    for role, part in stopped.items():
        check_phase(role, "finish", part, start, end, last_playing, loop_frames=length)
        if role != "master":
            compare(role, "finish", stopped["master"], part, length)


def check_rejoin_shorter(streams, sound=False, both=False, one_frame=False):
    """Check all visible pictures when the replacement has a shorter copy."""
    length = REJOIN_COPY + 1 if one_frame else REJOIN_MASTER
    count = 2 if one_frame else 1
    master = streams["master"]
    last = phase_frames(master, "rejoined")[-1]
    resumed = rejoined_frames(streams, last.ms)
    start = resumed[0].ms
    active = [f for f in master if start <= f.ms <= last.ms]
    other = [f for f in streams["node1"] if start <= f.ms <= last.ms]
    check_loop_samples("master", active, start, last.ms, length, False, max_gap=100)
    wraps = loop_boundaries("master", active, length, count)
    restart = active[wraps[0]].ms
    # Compare every picture against the master's timeline, holding frame zero
    # during the missing tail. Check each local wrap on its own timeline.
    expected = [f if f.number < REJOIN_COPY else f._replace(number=0) for f in active]
    shorter = {"replacement": resumed}
    if sound or both:
        shorter["node1"] = other
    else:
        check_loop_samples("node1", other, start, last.ms, length, False, max_gap=100)
        compare("node1", "rejoined", active, other, length)
    releases = []
    for label, part in shorter.items():
        check_samples(label, part, start, last.ms, max_gap=100)
        require(max(f.number for f in part) == REJOIN_COPY - 1, f"{label} did not play its shorter copy")
        require(all((b.number - a.number) % REJOIN_COPY <= 4 for a, b in zip(part, part[1:])),
                f"{label}: unexpected rewind or jump")
        local = loop_boundaries(label, part, REJOIN_COPY, count)
        check_shorter_waits(label, part, local, REJOIN_COPY - 1)
        compare(label, "rejoined", part, expected, REJOIN_COPY, max_drift=3, coverage=1.)
        if one_frame:
            check_speed(f"{label} between restarts", part[local[0]:local[1]], missing=1)
            continue
        tail_ms = (length - REJOIN_COPY) * 1000 / FPS
        held = [f for f in part if restart - tail_ms + 200 <= f.ms < restart - 100]
        require(held and all(f.paused and f.number == 0 for f in held), f"{label} played into the next turn")
        after = [f for f in part if f.ms > held[-1].ms and not f.paused]
        # With sound the master can hold its first picture during audio startup.
        require(after and after[0].ms <= restart + (500 if sound else 100), f"{label} did not go on with the master")
        releases.append(after[0].ms)
        require(all(not f.paused for f in part if f.ms >= after[0].ms), f"{label} paused again after the master restarted")
        check_speed(f"{label} after restart", after)
    if len(releases) == 2:
        delta = abs(releases[0] - releases[1])
        print(f"Node releases {delta} ms apart")
        require(delta < 1000 / FPS, "nodes released a picture apart")
    aligned = resumed if one_frame else [f for f in resumed if f.ms >= max(restart + 100, releases[0])]
    compare("restarted to node1", "rejoined", aligned, other, length, max_drift=3, coverage=1.)
    check_rejoin_finish(streams, last, length)


def check_slide_section(streams):
    # Nodes may seek to undo the injected offset before the boundary. Only a
    # jump across the whole section counts as a restart.
    window = phase_frames(streams["master"], "follow")
    start, end = window[0].ms, window[-1].ms
    restarts = {}
    for role in ROLES:
        part = [f for f in streams[role] if start <= f.ms <= end]
        check_samples(role, part, start, end, max_gap=100)
        require(all(FPS <= f.number < 5 * FPS for f in part), f"{role}: outside slide section")
        wraps = [i for i in range(1, len(part)) if part[i-1].number - part[i].number > 2 * FPS]
        require(len(wraps) == 1, f"{role}: expected one slide section restart, saw {len(wraps)}")
        i = wraps[0]
        require(part[i-1].number >= 5 * FPS - 4 and part[i].number <= FPS + 3,
                f"{role}: wrong slide section boundary")
        restarts[role] = part[i].ms
        last = i - 1
        while last and part[last-1].number == part[i-1].number:
            last -= 1
        following = next((f for f in part[i+1:] if f.number != part[i].number), None)
        require(following is not None, f"{role}: did not resume the slide section")
        before, after = part[i].ms - part[last].ms, following.ms - part[i].ms
        offset = restarts[role] - restarts["master"]
        print(f"{role} slide restart relative to master: {offset:+d} ms, last/first holds {before}/{after} ms")
        require(abs(offset) <= MAX_LOOP_SKEW_MS, f"{role}: excessive slide restart skew")
        require(max(before, after) <= 150, f"{role}: held a slide boundary frame too long")
        require(all(not f.paused for f in part), f"{role}: paused during slide section")


def check_group_rates(speeds):
    """Compare actual mpv commands at the same master timestamps, including resets."""
    first, second = (speeds[role] for role in ROLES[1:])
    require(first == second, f"Independent node speed commands: {speeds}")
    rates = [rate for _, rate in first]
    require(rates and .97 <= min(rates) < 1. < max(rates) <= 1.03 and rates[-1] == 1.,
            f"Missing or unbounded group correction: {rates}")
    print(f"Identical node rates at matching master positions: {rates}")


def check_continuous(streams, seeks):
    """Track a three-frame lead and then remove it, without a seek in either direction."""
    master = streams["master"]
    start = phase_frames(master, "play")[0].ms + 350
    end = phase_frames(master, "aligned")[-1].ms
    for role, stream in streams.items():
        part = [f for f in stream if start <= f.ms <= end]
        check_samples(role, part, start, end, max_gap=120)
        require(all(not f.paused for f in part), f"{role}: paused during correction")
        require(all(0 <= b.number - a.number <= 2 + (b.ms - a.ms) * FPS / 1000
                    for a, b in zip(part, part[1:])), f"{role}: jumped during correction")
        check_speed(role, part)
        if role != "master":
            require(not any(start <= ms <= end for ms in seeks[role]), f"{role}: mpv sought during playback")
            # A slow texture readback can itself prevent real-time 8K playback.
            span = part[-1].number - part[0].number + 1
            require(len({f.number for f in part}) >= .9 * span, f"{role}: missed over 10% of pictures")

    for phase, target in (("lead", 3), ("aligned", 0)):
        window = phase_frames(master, phase)
        refs = [f for f in window if f.ms >= window[-1].ms - 1000]
        offsets = {}
        for role in ROLES[1:]:
            pairs = sorted(min(streams[role], key=lambda f: abs(f.ms - ref.ms)).number - ref.number
                           for ref in refs)
            median = pairs[len(pairs) // 2]
            offsets[role] = median
            print(f"{role} {phase}: {median:+d} frames relative to master (target {target:+d})")
            require(abs(median - target) <= 1 and max(abs(p - target) for p in pairs) <= 3,
                    f"{role}: missed {phase} target")
        require(abs(offsets["node1"] - offsets["node2"]) <= 1, f"Nodes diverged during {phase}")


def check_follow(streams, scenario, limit):
    """The nodes are put ahead and behind, and must come back to the master."""
    def ahead(role, phase):
        window = phase_frames(streams["master"], phase)[-20:]
        part = [f for f in streams[role] if window[0].ms <= f.ms <= window[-1].ms]
        check_samples(f"{role} {phase}", part, window[0].ms, window[-1].ms, max_gap=100)
        pairs = sorted(min(part, key=lambda f: abs(f.ms - ref.ms)).number - ref.number for ref in window)
        return pairs[len(pairs) // 2]

    for role, sign in zip(ROLES[1:], (1, -1)):
        before, after = ahead(role, "apart"), ahead(role, "together")
        print(f"{role}: {before:+d} frames from the master before the correction, {after:+d} after it")
        require(abs(before - sign * OFFSET_MS[scenario] * FPS / 1000) <= limit, f"{role}: was not put off")
        require(abs(after) <= limit, f"{role}: did not come back to the master")
    if scenario == "slide-section":
        check_slide_section(streams)
    elif scenario == "frame-sync":
        # Include both edges. A seek right at a phase change must also fail.
        start = phase_frames(streams["master"], "apart")[-1].ms - 80
        end = phase_frames(streams["master"], "together")[0].ms + 80
        advance = {}
        for role, stream in streams.items():
            part = [f for f in stream if start <= f.ms <= end]
            check_samples(f"{role} follow", part, start, end, max_gap=100)
            require(all(not f.paused for f in part), f"{role}: paused during speed correction")
            require(all(0 <= b.number - a.number <= 3 for a, b in zip(part, part[1:])),
                    f"{role}: jumped to the master")
            advance[role] = part[-1].number - part[0].number
        require(advance["node1"] < advance["master"] < advance["node2"],
                f"Expected slower and faster playback during correction, got {advance}")


def check_pauses(streams, phases):
    """All players must stop at the master's picture and resume there."""
    for phase in phases:
        window = phase_frames(streams["master"], phase)
        previous = phase_frames(streams["master"], "apart" if phase == "pause" else "together")[-1]
        start, end = window[0].ms + 150, window[-1].ms - 35
        held = {}
        for role, stream in streams.items():
            part = [f for f in stream if start <= f.ms <= end]
            check_samples(f"{role} {phase}", part, start, end, max_gap=100)
            require(all(f.paused for f in part), f"{role}: playing during slide {phase}")
            held[role] = sorted({f.number for f in part if f.ms >= end - 400})
        print(f"{phase}: {held}")
        require(all(len(numbers) == 1 and numbers == held["master"] for numbers in held.values()),
                f"{phase}: paused on different pictures")
        target = held["master"][0]
        require(abs(target - previous.number) <= 2, f"{phase}: paused at wrong position")
        if phase == "pause":
            resumed = phase_frames(streams["master"], "together")
            for role, stream in streams.items():
                part = [f for f in stream if resumed[0].ms + 150 <= f.ms <= resumed[0].ms + 400]
                check_samples(f"{role} slide resume", part, resumed[0].ms + 150, resumed[0].ms + 400, max_gap=100)
                expected = target + (part[0].ms - resumed[0].ms) * FPS / 1000
                require(all(not f.paused for f in part) and abs(part[0].number - expected) <= 3,
                        f"{role}: resumed slide at wrong position")


def verify(root, scenario):
    load = json.loads((root / "master/load.json").read_text())
    failed = ["127.0.0.3"] if scenario == "load-failure" else []
    require(load["nodes"] == 2 and load["ready"] and not load["timedOut"]
            and not load["waiting"] and load["failed"] == failed, f"Unexpected load result: {load}")
    warnings = []
    if scenario in SHORTER_BY or scenario in BOTH_SHORTER:
        warnings = ["127.0.0.2", "127.0.0.3"]
    elif scenario.startswith("rejoin-shorter") or scenario == "timing-mismatch":
        warnings = ["127.0.0.3"]
    require(load["timingWarnings"] == warnings, f"Unexpected main video timing warnings: {load}")
    if scenario in ("load-failure", "timing-mismatch", "rapid"):
        retry = json.loads((root / "master/retry.json").read_text())
        require(retry["id"] > load["id"] and retry["nodes"] == 2 and retry["ready"]
                and not retry["timedOut"] and not retry["failed"] and not retry["waiting"]
                and not retry["timingWarnings"],
                f"Replacement load failed: {retry}")
        print(f"Load {load['id']} failed nodes: {failed}. Load {retry['id']} ready on both nodes.")
    streams = {role: frames(root, role) for role in ROLES}
    if scenario == "continuous-sync":
        seeks = {role: [int(ms) for ms in (root / role / "seeks.csv").read_text().splitlines()]
                 for role in ROLES[1:]}
        speeds = {}
        for role in ROLES[1:]:
            with (root / role / "speeds.csv").open(newline="") as stream:
                speeds[role] = [(float(pos), float(rate)) for pos, rate in csv.reader(stream)]
        check_group_rates(speeds)
        check_continuous(streams, seeks)
        window = phase_frames(streams["master"], "finish")
        for role, stream in streams.items():
            start, end = window[-1].ms - 400, window[-1].ms - 35
            part = [f for f in stream if start <= f.ms <= end]
            check_samples(role, part, start, end)
            require(all(f.paused and abs(f.number - window[-1].number) <= 1 for f in part),
                    f"{role}: did not settle on the paused picture")
        return
    if scenario == "loop-sync":
        check_loops(streams, "play", 6)
        return
    if scenario in SHORTER_BY:
        check_shorter_loops(streams, SHORTER_BY[scenario])
        return
    if scenario.startswith("rejoin-shorter") and scenario not in SOUND:
        streams["restarted"] = frames(root, "restarted")
        check_rejoin_shorter(streams, both=scenario in BOTH_SHORTER, one_frame=scenario == "rejoin-shorter-frame")
        return
    if scenario in SOUND:
        log = (root / "master/console.log").read_text(encoding="utf-8", errors="replace")
        require("AO: [null]" in log, "The master did not play the sound")
        if scenario == "rejoin-shorter-sound":
            streams["restarted"] = frames(root, "restarted")
            check_rejoin_shorter(streams, sound=True)
        elif scenario == "rejoin-loop":
            streams["restarted"] = frames(root, "restarted")
            check_rejoin_loop(streams)
        elif scenario == "frame-offset":
            check_loops(streams, "play", 2, waits=True, offset_ms=200, length=FRAME_COUNT)
        else:
            check_loops(streams, "play", 6, waits=True)
        return
    if scenario == "section-loop":
        for phase in ("end-pause", "end-continue", "end-loop"):
            check_loops(streams, phase, 2, first=2 * FPS)
        return
    # Nodes only seek when they are 100 ms or more away.
    limit = 4 if scenario in ("loop-check", "slide-section") else 3
    if scenario in OFFSET_MS:
        check_follow(streams, scenario, limit)
    if scenario == "slide-pause":
        check_pauses(streams, ("pause", "finish"))
    if scenario == "load-failure":
        end = phase_frames(streams["master"], "play")[-1].ms
        broken = [f for f in streams["node2"] if f.ms < end]
        require(broken and all(f.number == -1 for f in broken), "Failed node rendered unexpected video")
    if scenario == "timing-mismatch":
        play = phase_frames(streams["master"], "play")
        moving = {f.number for f in streams["node2"] if play[0].ms <= f.ms <= play[-1].ms and f.number >= 0}
        require(len(moving) >= 25, "The timing warning prevented playback")
    if scenario == "rapid":
        burst = phase_frames(streams["master"], "burst")
        require(retry["id"] == load["id"] + 3, "Missing a load in the rapid replacement sequence")
        require({f.paused for f in burst} == {True, False}, "Rapid commands did not toggle playback")
    if scenario == "rejoin":
        streams["restarted"] = frames(root, "restarted")
        check_rejoin(streams)
    if scenario == "transition":
        check_transition(streams)
    phases = {
        "playback": ("pause", "seek", "back", "loop", "finish"),
        "frame-sync": ("together", "finish"),
        "loop-check": ("together", "finish"),
        "slide-section": ("together",),
        "slide-pause": ("together",),
        "load-failure": ("recovered",),
        "timing-mismatch": ("recovered",),
        "rejoin": ("rejoined", "finish", "resync"),
        "transition": ("prepare", "taken"),
        "rapid": ("settled", "resume"),
    }
    previous = streams["master"][0]
    # The video in the slide does not start at 0.
    first = () if scenario.startswith("slide-") else ("ready", "play")
    for phase in (*first, *phases[scenario]):
        roles = ROLES
        if (failed or scenario == "timing-mismatch") and phase != "recovered":
            roles = ("master", "node1")
        if scenario == "rejoin" and phase in ("rejoined", "finish", "resync"):
            roles = ("master", "node1", "restarted")
        window = phase_frames(streams["master"], phase)
        # Allow asynchronous commands and decoder seeks to settle.
        start = window[0].ms + (150 if phase == "ready" else 350)
        end = window[-1].ms - 35
        parts = {role: [f for f in streams[role] if start <= f.ms <= end] for role in roles}
        wraps = {role: check_phase(role, phase, part, start, end, previous)
                 for role, part in parts.items()}
        previous = window[-1]
        for role in roles[1:]:
            compare(role, phase, parts["master"], parts[role], FRAME_COUNT if phase == "loop" else None, limit)
            if phase == "loop":
                delta = wraps[role] - wraps["master"]
                print(f"{role} loop restart relative to master: {delta:+d} ms")
                require(abs(delta) <= MAX_LOOP_SKEW_MS,
                        f"{role}: loop restart exceeds {MAX_LOOP_SKEW_MS} ms limit")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("player", type=Path)
    parser.add_argument("runtime", type=Path)
    parser.add_argument("--nvdec-8k", metavar="FFMPEG", type=Path,
                        help="Generate 8K HEVC node copies with this NVENC-enabled FFmpeg for continuous-sync")
    parser.add_argument("scenario", choices=("playback", "loop-sync", "loop-sound", *SHORTER_BY, "section-loop",
                                             "frame-sync", "continuous-sync", "frame-offset", "loop-check", "slide-section", "slide-pause",
                                             "load-failure", "timing-mismatch", "transition", "rapid", "rejoin", "rejoin-loop",
                                             "rejoin-shorter", "rejoin-shorter-frame", *BOTH_SHORTER))
    args = parser.parse_args()
    if args.nvdec_8k and args.scenario != "continuous-sync":
        parser.error("--nvdec-8k requires continuous-sync")
    with tempfile.TemporaryDirectory(prefix="cplay-playback-") as directory:
        root = Path(directory)
        try:
            launch(args.player.resolve(), args.runtime.resolve(), root, args.scenario, args.nvdec_8k)
            if args.nvdec_8k:
                check_decoder(root, "master", "no")
                for role in ROLES[1:]:
                    check_decoder(root, role, "nvdec", "hevc")
            elif "CPLAY_PLAYBACK_HWDEC" in os.environ:
                for role in ROLES:
                    check_decoder(root, role)
                if args.scenario.startswith("rejoin"):
                    check_decoder(root, "restarted")
            verify(root, args.scenario)
        finally:
            # Keep diagnostics in the build tree even when CTest reports a failure.
            results = Path.cwd() / f"{args.scenario}-traces"
            results.mkdir(exist_ok=True)
            for role in (*ROLES, "restarted"):
                for name in ("frames.csv", "seeks.csv", "speeds.csv", "load.json", "retry.json", "console.log", "data/log/player.log"):
                    source = root / role / name
                    destination = results / f"{role}-{source.name}"
                    if source.exists():
                        shutil.copyfile(source, destination)
                    else:
                        destination.unlink(missing_ok=True)
            print(f"Playback traces: {results}")


if __name__ == "__main__":
    try:
        main()
    except RuntimeError as error:
        raise SystemExit(str(error))
