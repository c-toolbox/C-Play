// SPDX-License-Identifier: GPL-3.0-or-later

#include "check.h"
#include "utils/controlnumbers.h"
#include "utils/framesynccontroller.h"
#include "utils/groupspeed.h"
#include "utils/loopdistance.h"
#include "utils/loopwait.h"
#include "utils/pausedpicture.h"
#include "utils/rowmove.h"
#include "utils/videotiming.h"
#include "vkengine/framepacing.h"

#include <QList>
#include <algorithm>
#include <cmath>
#include <deque>

// A looping clip, drawn 60 times a second. Like mpv, it reports its position
// in steps of a frame. Sound keeps the first frame for longer.
struct Clip {
    int frames = 60;
    double first = 0.;  // What the sound adds to the first picture of a turn,
    double second = 0.; // and to the second.
    double varies = 0.; // Up to this much more, different in every turn.
    bool silent = false;
    int rate = 30;
    int delay = 1; // Drawn frames until the other side knows the position.
    int frame = 0;
    int turn = 0;
    double left = 1. / rate;

    double position() const { return double(frame) / rate; }
    void draw() {
        left -= 1. / 60.;
        if (left > 1e-9)
            return;
        frame = (frame + 1) % frames;
        turn += frame == 0;
        left += 1. / rate + (frame == 0 ? first + varies * (turn * 7 % 10) / 9. : frame == 1 ? second : 0.);
    }
};

struct Turns {
    int turns = 0;
    int waits = 0;
    int repeated = 0; // A second pause after resuming in the same local turn.
    int late = 0;     // Pauses after frame two.
    int moving = 0;   // Waits on another picture than the first.
    double lead = 0.; // The largest one in the middle of a turn.
    int ahead = 0;    // Pictures over the threshold of 0.1 s, from 0.5 s into a turn on.
    int back = 0;     // Those of the whole turn with which the node would seek back.
};

// A minute of the clip on the master and on a node, whose copy may be shorter.
static Turns playTurns(Clip master, Clip node, bool wait = true) {
    Turns result;
    cplay::sync::LoopWait hold;
    // The player reports the local duration in whole microseconds.
    const double end = std::round(1e6 * node.frames / node.rate) / 1e6;
    double received = 0.;
    std::deque<double> sent(master.delay - 1, 0.);
    int lastWait = -1;
    for (int i = 0; i < 60 * 60; ++i) {
        const auto ref = cplay::sync::loopReference(received, end, 1. / node.rate);
        const double lead = cplay::sync::loopLead(ref.position, node.position(), 0., end);
        const bool waited = hold.waiting();
        if (wait)
            hold.step({.lead = lead, .position = node.position(), .master = received, .length = end,
                       .frame = 1. / node.rate, .now = i / 60., .sound = !master.silent, .pastEnd = ref.pastEnd,
                       .masterLength = double(master.frames) / master.rate});
        if (!waited && hold.waiting()) {
            ++result.waits;
            result.repeated += lastWait == node.turn;
            lastWait = node.turn;
            result.late += node.frame > 2;
            result.moving += node.frame != 0;
        } else if (waited && !hold.waiting()) {
            node.left += 0.01; // A player needs a moment to go on.
        }
        const int shown = node.frame;
        if (!hold.waiting())
            node.draw();
        // A player reports every new picture, and the node then compares it with the master.
        const double now = cplay::sync::loopLead(received, node.position(), 0., end);
        if (node.frame != shown && !ref.pastEnd && now > .099) {
            result.ahead += node.position() > .5;
            result.back += !wait || !cplay::sync::LoopWait::applies(now, node.position(), end, 1. / node.rate,
                                                                    !master.silent);
        }
        if (node.position() > .5 && node.position() < 1.5)
            result.lead = std::max(result.lead, std::abs(lead));
        // Reaches the node with the next frame, from a master that varies sometimes one later.
        sent.push_back(master.position());
        if (master.varies == 0. || i % 7)
            received = sent.front();
        sent.pop_front();
        master.draw();
    }
    result.turns = node.turn;
    return result;
}

static int testLoopWait() {
    // Without sound both need the same time, and nothing has to wait.
    CHECK(playTurns({}, {}).waits == 0);
    // With it, the node would get ahead by a third of a second in 10 turns.
    // Once it knows, it starts every turn together with the master.
    for (const Clip master : {Clip{.first = 0.05}, {.first = 0.1}, {.first = 0.05, .second = 0.05}, {.second = 0.07}}) {
        CHECK(playTurns(master, {}, false).lead > 0.3);
        const Turns turns = playTurns(master, {});
        CHECK(turns.waits > 25 && turns.moving <= 2 && turns.lead < 0.07);
    }
    // A short delay, too, must not add up.
    CHECK(playTurns({.first = 0.034}, {}, false).lead > 0.3 && playTurns({.first = 0.034}, {}).lead < 0.07);
    // Sound that is longer than the picture, by 0.3 s: wait for all of it.
    const Turns longer = playTurns({.frames = 69, .first = 0.05}, {});
    CHECK(longer.waits > 20 && longer.moving <= 1 && longer.lead < 0.07);

    // The sound does not always take the same time. The node waits for as long as the last time,
    // so it can be ahead for a turn. It must not seek back for that.
    const Turns varying = playTurns({.first = 0.04, .varies = 0.05}, {});
    CHECK(varying.waits > 20 && varying.ahead > 20 && varying.back == 0);

    // Without sound, a master can also be slower than a node, e.g. with a larger file. The node
    // must not get ahead until it seeks back either. A short wait every few turns is enough.
    for (const int rate : {12, 24, 25, 30, 50, 60}) {
        const Clip node{.frames = 2 * rate, .rate = rate};
        for (const double late : {0.017, 0.034, 0.05, 0.1}) {
            const Clip master{.frames = 2 * rate, .first = late, .silent = true, .rate = rate};
            CHECK(playTurns(master, node, false).back > 0);
            const Turns turns = playTurns(master, node);
            CHECK(turns.waits > 0 && turns.back == 0);
        }
        // Nor does it wait when its first picture takes as long, e.g. in a hardware decoder.
        for (const double late : {0., .05, .075, .1, .15}) {
            for (const double varies : {0., .05, .1}) {
                const Clip slow{.frames = 2 * rate, .first = late, .varies = varies, .silent = true, .rate = rate};
                CHECK(playTurns(slow, slow).waits == 0);
            }
        }
    }
    // The position of the master can take longer to arrive. At 60 fps, a node then looks two or
    // three pictures ahead, but it is not.
    for (const int rate : {24, 25, 30, 50, 60}) {
        for (const int delay : {1, 2, 3}) {
            for (const double late : {0., .017, .05, .075, .1, .15}) {
                for (const double varies : {0., .05, .1}) {
                    const Clip master{.frames = 2 * rate, .first = late, .varies = varies, .silent = true,
                                      .rate = rate, .delay = delay};
                    CHECK(playTurns(master, master).waits == 0);
                    // A shorter copy may wait once per turn, even if the only
                    // report beyond the local end is lost between draws.
                    for (const int missing : {1, 2, 3}) {
                        const Turns shorter = playTurns(master, {.frames = master.frames - missing, .rate = rate});
                        CHECK(shorter.repeated == 0 && shorter.late == 0);
                        CHECK(shorter.waits > shorter.turns / 2 && shorter.waits <= shorter.turns);
                        CHECK(shorter.back == 0 && shorter.lead < .1);
                    }
                }
            }
        }
    }

    using cplay::sync::LoopWait;
    // An extra draw of delivery delay just as the first turn ends must neither
    // pause frame two nor cause a pause the next time around.
    LoopWait jitter;
    for (int i = 0; i < 360; ++i) {
        const int delay = i == 121 || i == 122 ? 2 : 1;
        const double master = std::max(0, i - delay) % 120 / 60.;
        const double position = i % 120 / 60.;
        CHECK(!jitter.step({.lead = cplay::sync::loopLead(master, position, 0., 2.), .position = position,
                            .master = master, .length = 2., .frame = 1. / 60., .now = i / 60., .sound = false}));
    }

    LoopWait fast;
    CHECK(fast.step({.lead = 1. / 240., .master = 2., .length = 2., .frame = 1. / 240., .pastEnd = true}));
    CHECK(fast.step({.master = 0., .length = 2., .frame = 1. / 240., .now = .1}));
    CHECK(!fast.step({.lead = -1. / 240., .master = 1. / 240., .length = 2., .frame = 1. / 240., .now = .2}));

    // At the end of the shorter file the lead is certain, even on the first turn.
    // The previous turn cannot predict how long the master will stay on frame zero.
    LoopWait tailWait;
    CHECK(tailWait.step({.lead = 1. / 30., .position = 0., .master = 58. / 30., .length = 58. / 30.,
                         .sound = false, .pastEnd = true}));
    CHECK(tailWait.step({.lead = 0., .position = 0., .master = 0., .length = 58. / 30.,
                         .now = 1. / 30., .sound = false}));
    CHECK(tailWait.step({.lead = 0., .position = 0., .master = 0., .length = 58. / 30.,
                         .now = 3. / 60., .sound = false}));
    CHECK(!tailWait.step({.lead = -1. / 30., .position = 0., .master = 1. / 30., .length = 58. / 30.,
                          .now = .1, .sound = false}));
    // No second wait if a delayed sample makes the lead look large again.
    CHECK(!tailWait.step({.lead = .2, .position = .25, .master = .05, .length = 58. / 30.,
                          .now = .3, .sound = false}));
    CHECK(!tailWait.step({.lead = .18, .position = .23, .master = .05, .length = 58. / 30.,
                          .now = .32, .sound = false}));
    // The next turn can wait again, including a long tail, but a stalled master must time out.
    CHECK(!tailWait.step({.position = 1.9, .master = 1.9, .length = 58. / 30., .now = 1.9, .sound = false}));
    for (int i = 0; i < 90; ++i)
        CHECK(tailWait.step({.lead = 1. / 30., .position = 0., .master = 2. + i / 30., .length = 58. / 30.,
                             .now = 2. + i / 30., .sound = false, .pastEnd = true}));
    CHECK(!tailWait.step({.lead = 1. / 30., .position = 0., .master = 2. + 89. / 30., .length = 58. / 30.,
                          .now = 6.1, .sound = false, .pastEnd = true}));

    const auto stays = [](double lead, double position, bool sound = true) {
        return LoopWait::applies(lead, position, 10., 1. / 30., sound);
    };
    CHECK(stays(0.2, 0.1) && stays(0.2, -0.003) && stays(0.2, 9.8) && stays(0.1, 5.));
    CHECK(!stays(0.2, 1.) && !stays(0.2, 9.) && !stays(-0.2, 0.1) && !stays(-0.2, 9.8));
    // It would have to wait for too long.
    CHECK(stays(2., 0.1) && !stays(5., 0.1) && !stays(2., 9.8));
    // Without sound, only a small lead comes from the restarts.
    CHECK(stays(0.2, 0.1, false) && stays(0.2, 9.8, false) && stays(0.1, 5., false));
    CHECK(!stays(0.3, 0.1, false) && !stays(0.3, 9.8, false) && !stays(0.2, 5., false));
    // A master that does not come does not stop the node for long, and only once.
    LoopWait wait;
    double held = 0.;
    for (int i = 0; i < 60 * 10; ++i)
        held += wait.step({.lead = 0.2, .position = 0.1, .master = 1.9, .length = 2., .now = i / 60.}) ? 1. / 60. : 0.;
    CHECK(std::abs(held - 1.2) < 0.05 && !wait.waiting());
    // A seek to the start takes longer. That says nothing about the restarts after it.
    LoopWait sought;
    int drawn = 0;
    const auto play = [&](int frames, int first) {
        bool waited = false;
        for (int i = 0; i < first + 2 * frames; ++i) {
            const double position = std::max(0, i - first) / 2 / 30.;
            waited |= sought.step({.position = position, .master = position, .length = 2., .now = drawn++ / 60.});
        }
        return !waited;
    };
    CHECK(play(30, 0) && play(60, 12) && play(60, 0));
    return 0;
}

// Draws at 60 fps. Returns how often the node seeks, which brings it to the master.
static int drawPaused(cplay::sync::PausedPicture &paused, double master, double &node, double &now, int frames = 60) {
    int seeks = 0;
    for (int i = 0; i < frames; ++i, now += 1. / 60.) {
        if (!paused.step(master, node, now))
            continue;
        ++seeks;
        node = master;
    }
    return seeks;
}

static int testPausedPicture() {
    cplay::sync::PausedPicture paused;
    double now = 0.;
    double node = 2.0333;
    CHECK(!paused.corrected());
    CHECK(drawPaused(paused, 2., node, now) == 1 && drawPaused(paused, 2., node, now) == 0);
    CHECK(paused.corrected());
    node = 2.;
    CHECK(drawPaused(paused, 2., node, now) == 0);
    CHECK(drawPaused(paused, 2.0333, node, now) == 1); // The master has moved on by a picture.

    // Not in a short pause, and not while the master still moves.
    paused.cancel();
    for (int i = 0; i < 29; ++i)
        CHECK(!paused.step(3., 1., now + i / 60.));
    for (int i = 29; i < 120; ++i)
        CHECK(!paused.step(3. + i / 60., 1., now + i / 60.));

    // A file that is shorter on the node has no such picture. It does not seek again and again.
    paused.cancel();
    int seeks = 0;
    for (int i = 0; i < 300; ++i)
        seeks += paused.step(9., 8., now + i / 60.);
    CHECK(seeks == 1);

    // The master seeks to a time between two pictures. It reports its old position, then that
    // time, and the picture only when it is done. This node was faster.
    paused.sought(5.01);
    node = 5.0333;
    CHECK(drawPaused(paused, 2., node, now, 18) == 0 && drawPaused(paused, 5.01, node, now) == 0);
    CHECK(drawPaused(paused, 5.0333, node, now) == 0 && !paused.corrected());
    return 0;
}

static int testGroupSpeed() {
    using cplay::sync::GroupSpeedController;
    GroupSpeedController group;
    const auto tick = [&](double t, bool restart = false, double base = 1.) {
        return group.update(true, restart, t, t, base, .015, .03);
    };
    CHECK(tick(0.));
    const auto run = group.command().run;
    CHECK(run && group.command().rate == 1.);
    group.receive({1, run, .5, .08}, .51);
    CHECK(!tick(.52)); // do not act on the first arrival alone
    group.receive({2, run, .5, -.08}, .53);
    CHECK(!tick(.57) && group.command().rate == 1.);
    group.receive({1, run, 1., 1.5}, 1.01); // one stalled node
    group.receive({2, run, 1., .01}, 1.02);
    CHECK(!tick(1.08));
    group.receive({1, run, 1.5, 1.5}, 1.51);
    group.receive({2, run, 1.5, -.07}, 1.51);
    group.receive({3, run, 1.5, -.06}, 1.52);
    CHECK(tick(1.58) && group.command().rate == .97);
    CHECK(!tick(1.7)); // keep the rate between decisions
    group.receive({1, run, 1., .05}, 2.01); // delayed feedback
    CHECK(!tick(2.1));
    CHECK(tick(2.6) && group.command().rate == 1.); // feedback stopped
    group.receive({1, run, 3., .06}, 3.01);
    CHECK(tick(3.08) && group.command().rate == 1.03);
    CHECK(tick(3.1, true) && group.command().rate == 1. && group.command().run != run);
    group.receive({1, run, 3.2, -.06}, 3.21);
    CHECK(!tick(3.3) && group.command().rate == 1.); // last run
    CHECK(tick(3.4, false, 1.25) && group.command().rate == 1.25);
    CHECK(group.update(false, false, 3.5, 3.5, 1.25, .015, .03));
    CHECK(!group.command().run && group.command().rate == 1.25);
    CHECK(group.update(true, false, 4., 4., 1., .03, .03));
    const auto adjust = [&](double t, double error) {
        group.receive({1, group.command().run, t, error}, t);
        group.update(true, false, t + .06, t + .06, 1., .03, .03);
        return group.command().rate;
    };
    CHECK(adjust(4.5, .025) == 1.);
    CHECK(adjust(5., .04) == 1.03);
    CHECK(adjust(5.5, .025) == 1.025);
    CHECK(adjust(6., .014) == 1.);
    CHECK(adjust(6.5, .025) == 1.);
    return 0;
}

static int testContinuousSync() {
    using Action = FrameSyncController::Action;
    FrameSyncController sync;
    CHECK(sync.seekThreshold() == 0. && sync.initialOffset() == 0.);
    CHECK(sync.speedAdjustThreshold() == .025 && sync.maxSpeedAdjust() == .03);
    for (double base : {.5, 1., 1.25, 2.}) {
        CHECK(sync.decide(10., 10.01, base).action == Action::None);
        for (double sign : {-1., 1.}) {
            const auto distant = sync.decide(10., 10. - sign * 9., base);
            CHECK(distant.action == Action::SpeedAdjust);
            CHECK(std::abs(distant.speed - base * (1. + sign * .03)) < 1e-9);
        }
    }

    FrameSyncWindow window;
    // Both sides of a loop boundary and one stale timestamp in a window.
    for (int i = 0; i < 30; ++i) {
        const double t = i / 60.;
        double node = 4.5 + t + .1;
        if (node >= 5.)
            node -= 4.;
        CHECK(!window.sample(4.5 + t, i == 8 ? 2. : node, t, 1., .5, .1, 1., 5.));
    }
    CHECK(window.sample(1., 1., .5, 1., .5, .1, 1., 5.) == 0.);
    for (int i = 1; i < 30; ++i) {
        const double t = i / 60.;
        CHECK(!window.sample(1. + t, i == 7 ? 2. : 1. + t, .5 + t, 1., .5, .1, 1., 5.));
    }
    const auto mean = window.sample(1.5, 1.5, 1., 1., .5, .1, 1., 5.);
    CHECK(mean && std::abs(*mean - .1) < 1e-9);
    // Never start correcting again at the next window while a clock is frozen.
    for (int i = 16; i < 120; ++i) {
        const double t = i / 60.;
        CHECK(window.sample(1.5 + t, 1.5, 1. + t, 1., .5, .1, 1., 5.) == 0.);
    }
    CHECK(window.sample(3.5, 3.5, 3., 1., .5, .1, 1., 5.) == 0.);
    CHECK(window.sample(3.5, 3.8, 3.3, 1., .5, .1, 1., 5.) == 0.);
    window.reset();
    CHECK(!window.sample(5., 4.9, 2., 1., .5, 0., 0., 0.));
    CHECK(window.sample(5.1, 5., 2.1, 1., .5, .1, 0., 0.) == 0.); // target changed
    CHECK(window.sample(5.2, 5.1, 2.2, 1.5, .5, .1, 0., 0.) == 0.);

    // Independent master clock, quantized video positions, +/-100 ms startup
    // error. The nodes render together and receive the same master timestamps.
    for (double fps : {24., 25., 30000. / 1001., 30., 50., 60000. / 1001., 60.}) {
        for (double sign : {-1., 1.}) {
            FrameSyncWindow a, b;
            double posA = 1. + .1 * sign, posB = posA + .001;
            cplay::sync::GroupSpeedController group;
            group.update(true, true, 0., 1., 1., .025, .03);
            for (int i = 0; i < 60 * 90; ++i) {
                const double t = i / 60.;
                const double master = 1. + t * (1. + sign * .001);
                const auto tick = [&](FrameSyncWindow &samples, double pos, int node) {
                    const auto error = samples.sample(std::floor(master * fps) / fps,
                        std::floor(pos * fps) / fps, t, 1., .5, 0., 0., 0.);
                    if (error)
                        group.receive({node, group.command().run, master, *error}, t);
                };
                tick(a, posA, 1);
                tick(b, posB, 2);
                group.update(true, false, t, master, 1., .025, .03);
                const double rate = group.command().rate;
                CHECK(rate >= .97 && rate <= 1.03);
                CHECK(std::abs(posB - posA - .001) < 1e-9);
                if (t >= 5.) {
                    CHECK(std::abs(posA - master) * fps <= 2.);
                    CHECK(std::abs(posB - master) * fps <= 2.);
                    CHECK(std::abs(std::floor(posA * fps) - std::floor(posB * fps)) <= 1.);
                }
                posA += rate / 60.;
                posB += rate / 60.;
            }
        }
    }
    return 0;
}

static int testVulkanFramePacing() {
    using cplay::vkengine::keepEarlierFrame;
    constexpr double frame = 1001. / 60000.;
    // At 59.94 fps a poll 1.1 ms early repeats the previous picture. The next
    // poll sees both pictures due. Show the missed one before its successor.
    constexpr double first = 41 * frame;
    constexpr double next = 42 * frame;
    CHECK(keepEarlierFrame(next - .0009, first - .0011, frame, first, next));
    CHECK(keepEarlierFrame(next + .003, first - .0011, frame, first, next));
    // A delayed poll can still arrive just before the second picture is due.
    CHECK(keepEarlierFrame(next - .0009, next - .0298, frame, first, next));
    // A 22 ms tick followed by an 11 ms tick can show both pictures.
    CHECK(keepEarlierFrame(next + .0043, next - .0179, frame, first, next));
    CHECK(!keepEarlierFrame(next + .009, next - .018, frame, first, next));

    // Genuine lateness, a slower render loop and timeline resets still catch up.
    CHECK(!keepEarlierFrame(next + .005, first + .005, frame, first, next));
    CHECK(!keepEarlierFrame(next, first - frame, frame, first, next));
    CHECK(!keepEarlierFrame(next, -1., frame, first, next));
    CHECK(!keepEarlierFrame(next, next, frame, first, next));
    CHECK(!keepEarlierFrame(next, first, frame, first - frame, next));
    CHECK(!keepEarlierFrame(next, first, frame, next, next));
    CHECK(!keepEarlierFrame(.106, .006, .1, 0., .1)); // 5 ms cap at 10 fps
    return 0;
}

int main() {
    if (testVulkanFramePacing())
        return 1;
    if (testGroupSpeed())
        return 1;
    if (testContinuousSync())
        return 1;
    // Ready reports carry media timing, never a playback-rate or guessed 30 fps fallback.
    const cplay::sync::VideoTiming movie{ 6., 30. };
    CHECK(!movie.differsFrom(movie));
    CHECK(movie.differsFrom({ 6. - 1. / 30., 30. }));
    CHECK(movie.differsFrom({ 6. + 1. / 240., 30. }));
    CHECK(movie.differsFrom({ 6., 25. }));
    CHECK(movie.differsFrom({ 6., 30000. / 1001. }));
    CHECK(movie.differsFrom({ 6.001, 0. }));
    CHECK(!movie.differsFrom({ 6., 0. }));
    CHECK(!movie.differsFrom({}));
    CHECK(!movie.differsFrom({ 0., 25. }));
    CHECK(!movie.differsFrom({ 6. + 1e-10, 30. }));

    if (testPausedPicture())
        return 1;
    if (testLoopWait())
        return 1;

    using Action = FrameSyncController::Action;
    FrameSyncController sync;

    // Either player can cross the boundary first. A full file and an A/B
    // section both wrap, but an out-of-range position still needs correction.
    using cplay::sync::loopLead;
    CHECK(std::abs(loopLead(5.9667, 0., 0., 6.) - .0333) < 1e-9);
    CHECK(std::abs(loopLead(0., 5.9667, 0., 6.) + .0333) < 1e-9);
    // The first picture of a section can be a little before its start.
    CHECK(std::abs(loopLead(3.9667, 2., 2.003, 4.) - .0303) < 1e-9);
    CHECK(loopLead(12.03125, 16.96875, 12., 17.) == -.0625);
    CHECK(loopLead(16.875, 12.25, 12., 17.) == .375);
    CHECK(loopLead(14., 14.5, 12., 17.) == .5);
    CHECK(loopLead(0., 17., 12., 17.) == 17.);
    CHECK(loopLead(12., 18., 12., 17.) == 6.);
    CHECK(loopLead(18., 12., 12., 17.) == -6.);
    CHECK(loopLead(0., 6., 0., 0.) == 6.);

    // A two-second master is on frame 59, but the node only has frames 0..57.
    // A seek to 1.9667 would show 57 again immediately after the restart.
    using cplay::sync::loopReference;
    const auto tail = loopReference(59. / 30., 58. / 30., 1. / 30.);
    CHECK(tail.pastEnd && std::abs(tail.position - 57. / 30.) < 1e-9);
    CHECK(loopLead(tail.position, 0., 0., 58. / 30.) > 0.);
    CHECK(loopReference(58. / 30., 58. / 30., 1. / 30.).pastEnd);
    CHECK(!loopReference(0., 58. / 30., 1. / 30.).pastEnd);
    CHECK(!loopReference(59. / 30., 2., 1. / 30.).pastEnd);
    CHECK(!loopReference(2., 0., 1. / 30.).pastEnd);
    // The duration is rounded, up or down. The first missing frame must count in both cases,
    // and the last one that the node has must not.
    for (const double fps : {24., 25., 30000. / 1001., 30., 50., 60000. / 1001., 60., 120., 240.}) {
        for (int frames = 100; frames < 110; ++frames) {
            for (const double unit : {1e3, 1e6}) {
                const double end = std::round(unit * frames / fps) / unit;
                CHECK(loopReference(frames / fps, end, 1. / fps).pastEnd);
                CHECK(!loopReference((frames - 1) / fps, end, 1. / fps).pastEnd);
            }
        }
    }

    // In the opposite case the master has wrapped while the node is still
    // showing its extra frames. It is behind and must not wait.
    for (int extra : {1, 2, 3}) {
        const double end = (60 + extra) / 30.;
        const auto master = loopReference(0., end, 1. / 30.);
        const double lead = loopLead(master.position, 2., 0., end);
        CHECK(!master.pastEnd && std::abs(lead + extra / 30.) < 1e-9);
        CHECK(!cplay::sync::LoopWait::applies(lead, 2., end, 1. / 30., false));
    }

    // Around the restart of a file, and of a section: also before the section.
    using cplay::sync::nearRestart;
    CHECK(nearRestart(.4, 0., 6., .5) && nearRestart(5.6, 0., 6., .5) && !nearRestart(3., 0., 6., .5));
    CHECK(nearRestart(12.4, 12., 17., .5) && nearRestart(16.6, 12., 17., .5) && nearRestart(3., 12., 17., .5));
    CHECK(!nearRestart(13., 12., 17., .5) && nearRestart(13., 12., 17., 1.5));
    // The length can be unknown, and 0 turns the check off.
    CHECK(nearRestart(.4, 0., 0., .5) && !nearRestart(3., 0., 0., .5));
    CHECK(!nearRestart(0., 0., 6., 0.) && !nearRestart(6., 0., 6., 0.));
    CHECK(!nearRestart(2., 2.003, 4., 0.) && !nearRestart(1.5, 2.003, 4., 0.));
    CHECK(!nearRestart(4.01, 2.003, 4., 0.));

    // Both the speed controller and the loop wait must respect a deliberate lead.
    FrameSyncController offsetSync;
    offsetSync.setInitialOffset(.2);
    cplay::sync::LoopWait wait;
    for (int i = -60; i <= 60; ++i) {
        const double node = std::fmod(10. + std::floor(i / 2.) / 30., 10.);
        const double master = std::fmod(node + 10. - .2, 10.);
        const double target = cplay::sync::loopTarget(master, .2, 0., 10.);
        const double lead = loopLead(target, node, 0., 10.);
        CHECK(std::abs(lead) < 1e-9);
        CHECK(!wait.step({.lead = lead, .position = node, .master = target, .length = 10., .now = 100. + i / 60.}));
        CHECK(offsetSync.decide(master, node, 1., 0., 10.).action == Action::None);
    }
    CHECK(std::abs(cplay::sync::loopTarget(4.9, .2, 1., 5.) - 1.1) < 1e-9);
    CHECK(std::abs(cplay::sync::loopTarget(1.1, -.2, 1., 5.) - 4.9) < 1e-9);
    CHECK(cplay::sync::loopTarget(.5, .2, 1., 5.) == .7);
    CHECK(cplay::sync::loopTarget(3., .25, 1., 5.) == 3.25);
    CHECK(cplay::sync::loopTarget(4.75, .25, 1., 5.) == 1.);
    CHECK(cplay::sync::loopTarget(1.25, -.25, 1., 5.) == 1.);
    CHECK(cplay::sync::loopTarget(3., -8.25, 1., 5.) == 2.75);
    offsetSync.setSeekThreshold(1.);
    const auto wrappedSeek = offsetSync.decide(4.9, 3., 1., 1., 5.);
    CHECK(wrappedSeek.action == Action::HardSeek && std::abs(wrappedSeek.seekTarget - 1.1) < 1e-9);

    // The manual offset applies both to the dead band and to the seek destination.
    sync.configure(2.0, 0.125, 0.25, 0.5);
    auto decision = sync.decide(10, 10.5, 1.25);
    CHECK(decision.action == Action::None && decision.speed == 1.25);
    for (double sign : {-1., 1.}) {
        CHECK(sync.decide(10, 10.5 + sign * 0.0625, 1).action == Action::None);
        CHECK(sync.decide(10, 10.5 + sign * 0.125, 1).action == Action::SpeedAdjust);
        decision = sync.decide(10, 10.5 + sign * 2, 1.25);
        CHECK(decision.action == Action::SpeedAdjust && decision.speed == 1.25 - sign * 0.25);
        decision = sync.decide(10, 10.5 + sign * 2.125, 1.25);
        CHECK(decision.action == Action::HardSeek && decision.seekTarget == 10.5);
    }

    // Follow the master at a non-unit speed, then return to it after catching up.
    sync.configure(5, 0.02, 0.5, 0);
    struct Correction { double drift, speed; };
    for (const Correction c : {Correction{0.03, 1.28}, {0.1, 1.325}, {0.5, 1.45}, {1.5, 1.75}}) {
        decision = sync.decide(10, 10 - c.drift, 1.25);
        CHECK(decision.action == Action::SpeedAdjust && std::abs(decision.speed - c.speed) < 1e-9);
    }
    CHECK(sync.decide(10, 8, 1.9).speed == 2);
    CHECK(sync.decide(10, 12, 0.6).speed == 0.5);
    decision = sync.decide(10, 10.01, 1.25);
    CHECK(decision.action == Action::None && decision.speed == 1.25);

    // Moving a playlist item, section or slide must keep the same content selected.
    const QList<int> original{0, 1, 2, 3, 4};
    for (int from : original) {
        for (int to : original) {
            auto reordered = original;
            reordered.move(from, to);
            for (int playing : original)
                CHECK(ModelUtils::rowAfterMove(playing, from, to) == reordered.indexOf(playing));
            CHECK(ModelUtils::rowAfterMove(-1, from, to) == -1);
        }
    }

    // HTTP control parameters must parse completely or leave the caller's default intact.
    int cue = 7;
    for (const auto *invalid : {"", "2s", "1.5", "2147483648"})
        CHECK(!ControlNumbers::stringToInt(invalid, cue) && cue == 7);
    CHECK(ControlNumbers::stringToInt("-3", cue) && cue == -3);
    double seconds = 12.5;
    for (const auto *invalid : {"", "3.25s", "1,5", "nan", "-inf", "1e999"})
        CHECK(!ControlNumbers::stringToDouble(invalid, seconds) && seconds == 12.5);
    CHECK(ControlNumbers::stringToDouble("-0.125", seconds) && seconds == -0.125);
}
