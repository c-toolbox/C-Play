# SPDX-License-Identifier: GPL-3.0-or-later
"""Offline video timing checks, without requiring ffprobe in the build environment."""

from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools/sync-test"))
from check_video_copies import timing


def report(frames="180", ticks=90000, base="1/15000", duration="6.000000"):
    return {"streams": [{"nb_read_frames": frames, "duration_ts": ticks, "time_base": base}],
            "format": {"duration": duration}}


class VideoCopies(unittest.TestCase):
    def test_equivalent_time_bases(self):
        self.assertEqual(timing(report()), timing(report(ticks=540000, base="1/90000")))
        self.assertEqual(timing(report(ticks=90090, duration="6.006")),
                         timing(report(ticks=180180, base="1/30000", duration="6.006000")))

    def test_independent_mismatches(self):
        for copy in (report(frames="179"), report(ticks=90001), report(duration="6.001")):
            with self.subTest(copy=copy):
                self.assertNotEqual(timing(report()), timing(copy))

    def test_unknown_or_invalid_cannot_pass(self):
        header_only = report()
        stream = header_only["streams"][0]
        stream["nb_frames"] = stream.pop("nb_read_frames")
        for copy in (header_only, {"streams": []}, report(frames="N/A"), report(frames="0"),
                     report(ticks=0), report(base="1/0"), report(duration="N/A")):
            with self.subTest(copy=copy), self.assertRaises(ValueError):
                timing(copy)


if __name__ == "__main__":
    unittest.main()
