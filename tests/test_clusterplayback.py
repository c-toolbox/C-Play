#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Replay small traces through the same checks as the live cluster."""

import unittest

import clusterplayback as playback


def frame(ms, phase, number, paused=False):
    return playback.Frame(ms, phase, number, paused, 0, 65, 40)


def picture(ms):
    return ms * playback.FPS // 1000


def rejoin_clip(length):
    clip = []
    for phase, duration in (("play", 2300), ("offline", 800), ("restart", 5000), ("rejoined", 1600)):
        start = len(clip) * 20
        clip += [frame(t, phase, picture(t) % length) for t in range(start, start + duration, 20)]
    return clip + [frame(t, "finish", clip[-1].number, True) for t in range(9700, 10600, 20)]


class TraceChecks(unittest.TestCase):
    def test_loop_comparison_rejects_invalid_pictures(self):
        first = [frame(0, "play", 0)]
        for number in (-1, playback.REJOIN_COPY, playback.REJOIN_MASTER - 1):
            bad = [frame(0, "play", number)]
            for master, node in ((first, bad), (bad, first)):
                with self.subTest(number=number), self.assertRaisesRegex(RuntimeError, "outside the loop"):
                    playback.compare("node1", "play", master, node, playback.REJOIN_COPY)

    def test_slide_restart(self):
        def section(offset):
            return [frame(t, "follow", 30 + picture(t + 3000 + offset) % 120)
                    for t in range(0, 2000, 20)]

        streams = {role: section(0) for role in playback.ROLES}
        playback.check_slide_section(streams)
        streams["node1"] = section(340)
        with self.assertRaisesRegex(RuntimeError, "restart skew"):
            playback.check_slide_section(streams)
        streams["node1"] = [f._replace(number=120) for f in section(0)]
        with self.assertRaisesRegex(RuntimeError, "expected one"):
            playback.check_slide_section(streams)
        streams["node1"] = [f._replace(number=30) if 1000 <= f.ms < 1400 else f for f in section(0)]
        with self.assertRaisesRegex(RuntimeError, "held"):
            playback.check_slide_section(streams)

    def test_continuous_speed_correction(self):
        def run(sign):
            result = []
            for t in range(0, 5000, 20):
                phase = "apart" if t < 1000 else "follow" if t < 4000 else "together"
                offset = sign * min(250, max(0, (4000 - t) // 12))
                result.append(frame(t, phase, picture(t + 1000 + offset)))
            return result

        streams = dict(master=run(0), node1=run(1), node2=run(-1))
        playback.check_follow(streams, "frame-sync", 3)
        streams["node1"] = [f for f in run(1) if f.phase != "follow"]
        with self.assertRaisesRegex(RuntimeError, "without a frame sample"):
            playback.check_follow(streams, "frame-sync", 3)
        streams["node1"] = [f._replace(number=f.number + 6) if f.ms == 1000 else f for f in run(1)]
        with self.assertRaisesRegex(RuntimeError, "jumped"):
            playback.check_follow(streams, "frame-sync", 3)

    def test_group_speed_commands(self):
        rates = [(1., 1.03), (4., 1.), (6., .97), (9., 1.)]
        playback.check_group_rates(dict(node1=rates, node2=rates))
        for first in [(1., 1.02), (1.033, 1.03)]:
            with self.assertRaisesRegex(RuntimeError, "Independent"):
                playback.check_group_rates(dict(node1=rates, node2=[first, *rates[1:]]))
        for bad in ([], rates[:-1], [(1., 1.05), *rates[1:]]):
            with self.assertRaisesRegex(RuntimeError, "unbounded"):
                playback.check_group_rates(dict(node1=bad, node2=bad))

    def test_continuous_sync_rejects_seek_and_drift(self):
        master, node = [], []
        for t in range(0, 13000, 20):
            phase = "play" if t < 1000 else "lead" if t < 7000 else "aligned"
            master.append(frame(t, phase, picture(t)))
            offset = min(100, max(0, min(t - 1000, 11000 - t) // 40))
            node.append(frame(t, phase, picture(t + offset)))
        streams = dict(master=master, node1=node, node2=node)
        seeks = {"node1": [0, 13000], "node2": [0, 13000]}
        playback.check_continuous(streams, seeks)
        with self.assertRaisesRegex(RuntimeError, "missed lead"):
            playback.check_continuous(dict(streams, node2=master), seeks)
        with self.assertRaisesRegex(RuntimeError, "mpv sought"):
            playback.check_continuous(streams, dict(seeks, node1=[7000]))

    def test_slide_pause_and_resume(self):
        clip = [frame(t, "apart", picture(t + 1000)) for t in range(0, 1000, 20)]
        clip += [frame(t, "pause", 60, True) for t in range(1000, 2500, 20)]
        clip += [frame(t, "together", 60 + picture(t - 2500)) for t in range(2500, 4000, 20)]
        streams = {role: clip for role in playback.ROLES}
        playback.check_pauses(streams, ("pause",))
        for change, reason in [({"paused": False}, "playing"), ({"number": 0}, "wrong position"),
                               ({"number": -1}, "missing video")]:
            bad = [f._replace(**change) if f.paused else f for f in clip]
            with self.assertRaisesRegex(RuntimeError, reason):
                playback.check_pauses({role: bad for role in playback.ROLES}, ("pause",))
        streams["node1"] = [f._replace(number=0) if f.phase == "together" else f for f in clip]
        with self.assertRaisesRegex(RuntimeError, "resumed slide"):
            playback.check_pauses(streams, ("pause",))

    def test_rejoin_including_first_moving_frame(self):
        clip = []
        for phase in ("play", "offline", "restart", "rejoined"):
            start = len(clip) * 20
            clip += [frame(t, phase, picture(t)) for t in range(start, start + 1000, 20)]
        resumed = clip[115:]
        streams = dict(master=clip, node1=clip, node2=clip[:50], restarted=resumed)
        playback.check_rejoin(streams)
        for i in (0, 55):
            bad = resumed.copy()
            bad[i] = bad[i]._replace(number=bad[i].number + 5)
            streams["restarted"] = bad
            with self.assertRaisesRegex(RuntimeError, "out of sync"):
                playback.check_rejoin(streams)

    def test_nodes_ahead_in_a_silent_loop(self):
        def loops(ahead):
            return [frame(t, "play", (picture(t) + ahead(t)) % 60) for t in range(0, 13200, 20)]

        def run(ahead):
            playback.check_loops(dict(master=loops(lambda t: 0), node1=loops(ahead), node2=loops(ahead)),
                                 "play", 6, waits=True, slack=2)

        run(lambda t: 4)
        with self.assertRaisesRegex(RuntimeError, "excessive loop skew"):
            run(lambda t: t // 1000)
        # Seeks back to the master once it is four frames ahead.
        with self.assertRaisesRegex(RuntimeError, "unexpected rewind"):
            run(lambda t: t // 2000 if t < 8400 else t // 2000 - 4)

    def test_shorter_copy_restarts_once(self):
        master = [frame(t, "play", picture(t) % 60) for t in range(0, 13200, 20)]
        for missing in (1, 2, 3):
            with self.subTest(missing=missing):
                last = 59 - missing
                node = [f if f.number <= last else f._replace(number=0, paused=True) for f in master]
                streams = dict(master=master, node1=node, node2=node)
                playback.check_shorter_loops(streams, missing)
                # The old correction showed the last picture again after wrapping to zero.
                duplicate = [f._replace(number=last) if f.ms == 2000 else f for f in node]
                with self.assertRaisesRegex(RuntimeError, "expected 6 loops, saw 7"):
                    playback.check_shorter_loops(streams | {"node2": duplicate}, missing)
                with self.assertRaisesRegex(RuntimeError, "expected a copy"):
                    playback.check_shorter_loops(streams | {"node1": master}, missing)
                # A node that waits with a later frame has not noticed the end of its copy.
                late = [f._replace(paused=f.number == 4) for f in node]
                with self.assertRaisesRegex(RuntimeError, "waited too late, with frame 4"):
                    playback.check_shorter_loops(streams | {"node2": late}, missing)
                # The last picture may still be visible as the pause starts.
                spanning = [f._replace(paused=True) if f.number == last else f for f in node]
                playback.check_shorter_loops(streams | {"node2": spanning}, missing)
                # One wait crosses the boundary and ends. Another starts on
                # frame one. The total count can still look normal if a later
                # turn needs no pause at all.
                twice = [f._replace(paused=f.number == 1) if 2000 <= f.ms < 4000 else f for f in spanning]
                with self.assertRaisesRegex(RuntimeError, "multiple waits on turn 1"):
                    playback.check_shorter_loops(streams | {"node2": twice}, missing)
                # The two pauses need not even have different picture numbers.
                same = [f._replace(paused=True) if f.ms == 2020 else f for f in node]
                with self.assertRaisesRegex(RuntimeError, r"multiple waits on turn 1, frames \[0, 0\]"):
                    playback.check_shorter_loops(streams | {"node2": same}, missing)

    def test_shorter_copy_wait_budget(self):
        def delayed(wait, paused):
            return [frame(t, "play", picture(max(0, t - wait)), paused and t < wait)
                    for t in range(0, 1800, 20)]

        playback.check_speed("shorter", delayed(180, True), missing=3)
        # A freeze without a pause and a pause longer than the budget must still fail.
        for clip in (delayed(180, False), delayed(300, True)):
            with self.assertRaisesRegex(RuntimeError, "distinct frames"):
                playback.check_speed("shorter", clip, missing=3)

    def test_rejoin_in_a_short_loop(self):
        clip = []
        for phase, length in (("play", 1600), ("offline", 800), ("restart", 5000), ("rejoined", 4000)):
            start = len(clip) * 20
            clip += [frame(t, phase, picture(t) % 30) for t in range(start, start + length, 20)]
        clip += [frame(t, "finish", clip[-1].number, True) for t in range(11400, 12300, 20)]
        resumed = clip[200:]
        streams = dict(master=clip, node1=clip, node2=clip[:70], restarted=resumed)
        playback.check_rejoin_loop(streams)
        for ahead, reason in ((lambda t: 10, "excessive loop skew"), (lambda t: 3 * (t < 10300), "unexpected rewind")):
            streams["restarted"] = [f._replace(number=(f.number + ahead(f.ms)) % 30) for f in resumed]
            with self.assertRaisesRegex(RuntimeError, reason):
                playback.check_rejoin_loop(streams)

        # Failures outside the two turns previously checked in the rejoined phase.
        cases = {
            "late start": [f for f in resumed if f.ms >= 7600],
            "first picture": [resumed[0]._replace(number=10)] + resumed[1:],
            "freeze after release": [f._replace(number=0) if f.ms < 5000 else f for f in resumed],
            "gap before pause": [f for f in resumed if not 10900 < f.ms < 11200],
            "rewind near pause": [f._replace(number=f.number - 1) if f.ms == 11220 else f for f in resumed],
            "late jump": [f._replace(number=(f.number + 10) % 30) if 11100 <= f.ms < 11400 else f for f in resumed],
            "missing layers": [f._replace(visibility=100, foreground=0) for f in resumed],
            "ignored pause": [f._replace(paused=False) for f in resumed],
            "wrong stopped picture": [f._replace(number=0) if f.paused else f for f in resumed],
        }
        for fault, bad in cases.items():
            with self.subTest(fault=fault), self.assertRaises(RuntimeError):
                playback.check_rejoin_loop(streams | {"restarted": bad})

    def test_rejoin_shorter_copy(self):
        clip = rejoin_clip(playback.REJOIN_MASTER)
        resumed = [f if f.number < playback.REJOIN_COPY else f._replace(number=0, paused=True)
                   for f in clip if f.ms >= 4000]
        streams = dict(master=clip, node1=clip, node2=clip[:75], restarted=resumed)
        playback.check_rejoin_shorter(streams)
        # Reject a node playing into the next turn, seeking back to picture 30
        # and holding it until the master arrives.
        rewind = [f._replace(number=picture(f.ms - 4500), paused=False) if 4500 <= f.ms < 7500
                  else f._replace(number=30, paused=True) if 7500 <= f.ms < 8500 else f for f in resumed]
        with self.assertRaisesRegex(RuntimeError, "unexpected rewind"):
            playback.check_rejoin_shorter(streams | {"restarted": rewind})
        delayed = [f._replace(number=0, paused=True) if 7500 <= f.ms < 7900 else f for f in resumed]
        with self.assertRaises(RuntimeError):
            playback.check_rejoin_shorter(streams | {"restarted": delayed})
        peer = [f if f.number < playback.REJOIN_COPY else f._replace(number=0, paused=True) for f in clip]
        playback.check_rejoin_shorter(streams | {"node1": peer}, both=True)
        early = [f._replace(paused=False) if 7460 <= f.ms < 7500 else f for f in resumed]
        with self.assertRaisesRegex(RuntimeError, "released a picture apart"):
            playback.check_rejoin_shorter(streams | {"node1": peer, "restarted": early}, both=True)

        # With sound, the master stays on its first picture for 150 ms. Both nodes wait for it.
        # After the restart, all are 150 ms later than without.
        def late(f):
            return f._replace(number=max(0, picture(f.ms - 7650)), paused=False) if 7500 <= f.ms < 9700 else f
        sound = [late(f) for f in clip]
        sound = [f._replace(number=sound[484].number) if f.phase == "finish" else f for f in sound]
        waited = [f if f.number < playback.REJOIN_COPY else f._replace(number=0, paused=True) for f in sound]
        waited = [f._replace(paused=True) if 7500 <= f.ms < 7660 else f for f in waited]
        resumed = [f for f in waited if f.ms >= 4000]
        streams = dict(master=sound, node1=waited, node2=waited[:75], restarted=resumed)
        playback.check_rejoin_shorter(streams, sound=True)
        faults = {
            "full file": sound,
            "no wait": [f._replace(paused=False) if f.ms < 9700 else f for f in waited],
            "split wait": [f._replace(paused=False) if f.ms == 6000 else f for f in waited],
            "wrong picture": [f._replace(number=1) if 6000 <= f.ms < 6040 else f for f in waited],
        }
        for fault, bad in faults.items():
            with self.subTest(fault=fault), self.assertRaises(RuntimeError):
                playback.check_rejoin_shorter(streams | {"node1": bad}, sound=True)
        # Reject a second pause after starting on the master's first picture.
        twice = [f._replace(number=min(4, picture(f.ms - 7500)), paused=f.ms >= 7640)
                 if 7500 <= f.ms < 7800 else f for f in resumed]
        with self.assertRaisesRegex(RuntimeError, "multiple waits|paused again|waited too late"):
            playback.check_rejoin_shorter(streams | {"restarted": twice}, sound=True)

    def test_rejoin_one_picture_short(self):
        clip = rejoin_clip(playback.REJOIN_COPY + 1)
        resumed = [f if f.number < playback.REJOIN_COPY else f._replace(number=0, paused=True)
                   for f in clip if f.ms >= 4000]
        streams = dict(master=clip, node1=clip, node2=clip[:75], restarted=resumed)
        playback.check_rejoin_shorter(streams, one_frame=True)
        # Reject skipping the first second and then holding picture 30.
        skipped = [f._replace(number=30, paused=True) if 4500 <= f.ms < 5540 else f for f in resumed]
        with self.assertRaisesRegex(RuntimeError, "unexpected rewind or jump"):
            playback.check_rejoin_shorter(streams | {"restarted": skipped}, one_frame=True)


if __name__ == "__main__":
    unittest.main()
