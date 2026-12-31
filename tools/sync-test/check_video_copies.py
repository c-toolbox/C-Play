#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Verify the actual master and node files before a show. Decodes every video frame."""

import argparse
from fractions import Fraction
import json
from pathlib import Path
import subprocess
import sys
from typing import NamedTuple


class Timing(NamedTuple):
    frames: int
    video_seconds: Fraction
    file_seconds: Fraction


def timing(report):
    try:
        stream = report["streams"][0]
        result = Timing(int(stream["nb_read_frames"]),
                        int(stream["duration_ts"]) * Fraction(stream["time_base"]),
                        Fraction(report["format"]["duration"]))
    except (KeyError, IndexError, TypeError, ValueError, ZeroDivisionError) as error:
        raise ValueError("missing video, decoded frame count or duration") from error
    if min(result) <= 0:
        raise ValueError("invalid frame count or duration")
    return result


def probe(path, ffprobe):
    result = subprocess.run(
        [ffprobe, "-v", "error", "-select_streams", "V:0", "-count_frames",
         "-show_entries", "stream=nb_read_frames,duration_ts,time_base:format=duration",
         "-of", "json", str(path.resolve(strict=True))],
        capture_output=True, text=True, encoding="utf-8", errors="replace")
    if result.returncode or result.stderr.strip():
        raise ValueError(result.stderr.strip() or f"ffprobe exited with {result.returncode}")
    return timing(json.loads(result.stdout))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("master", type=Path)
    parser.add_argument("copies", type=Path, nargs="+")
    parser.add_argument("--ffprobe", default="ffprobe", help="Path to ffprobe")
    args = parser.parse_args()
    failed = False
    for index, path in enumerate([args.master, *args.copies]):
        try:
            current = probe(path, args.ffprobe)
        except (OSError, ValueError) as error:
            print(f"Cannot verify {path} - {error}", file=sys.stderr)
            if index == 0:
                return 1
            failed = True
            continue
        if index == 0:
            reference = current
        status = "Master" if index == 0 else "Match" if current == reference else "Mismatch"
        print(f"{status} - {path} - {current.frames} frames, "
              f"video {current.video_seconds} s, file {current.file_seconds} s")
        failed |= current != reference
    return int(failed)


if __name__ == "__main__":
    sys.exit(main())
