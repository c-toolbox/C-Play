/*
 * SPDX-FileCopyrightText: 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "utils/showrehearsal.h"
#ifdef CLUX_SUPPORT
#include "clux/cluxpreviewrenderer.h"
#endif

#include <QCoreApplication>
#include <cmath>
#include <iostream>

using namespace Qt::StringLiterals;
using namespace cplay::rehearsal;

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    int failures = 0;
    const auto check = [&](bool pass, const char *description) {
        if (!pass) {
            std::cerr << "Failed: " << description << '\n';
            ++failures;
        }
    };
    const QVariantMap skipped{{u"skipped"_s, true}, {u"introMs"_s, 8000}};
    const QVariantMap first{{u"introMs"_s, 3000}, {u"autoAdvanceMs"_s, 500},
                            {u"steps"_s, QVariantList{1000, 2000}}};
    const QVariantMap second{{u"introMs"_s, 1000}};
    const auto clocks = schedule({skipped, first, skipped, second}, 4000, 2000);
    check(clocks.size() == 2 && clocks[0].slide == 1 && clocks[1].slide == 3, "skip hidden slides");
    check(clocks[0].holdStart() == 7000 && clocks[1].start == 7500 && clocks[1].end() == 12500,
          "automatic hold, manual hold and overlapping outro");
    int waiting = 0;
    check(clocks[0].animationTime(2999, &waiting) == 1000 && waiting == 1, "animation held at a click");
    check(clocks[0].timeOf(1000, false) == 1000 && clocks[0].timeOf(1000) == 3000,
          "keyframe arrival and departure at a click");
    check(clocks[0].animationTime(3000, &waiting) == 1000 && !waiting, "click boundary");
    check(clocks[0].animationTime(5100, &waiting) == 2000 && waiting == 2, "second click");
    check(clocks[0].animationTime(7300) == 3000 && clocks[0].animationTime(250) == 250, "seek backwards");
    check(clocks[0].timeOf(2250) == 6250 && clocks[0].animationTime(6250) == 2250, "wall clock conversion");
    check(schedule({skipped}, 3000, 0).isEmpty(), "empty show");
    check(schedule({first, second}, 0, 0).last().start == 3500, "no operator delay");
    check(schedule({second, second}, 1500000000, 0).last().end() == 3000002000LL, "long show");

    check(mediaTime(12500, 50, 5, 10, true).seconds == 7.5, "in/out loop");
    check(mediaTime(5000, 50, 5, 10, true).seconds == 5, "exact loop boundary");
    check(mediaTime(300, 50, 1.1, 1.2, true).seconds == 1.1, "fractional in/out points");
    check(mediaTime(100, 50, 1.0, 1.1, false).paused, "pause at a fractional out point");
    const auto end = mediaTime(6000, 10, 5, 20, false);
    check(end.paused && end.seconds == 10, "pause at media end");
    check(!mediaTime(8000, 0, 2, 0, true).lengthKnown, "no invented duration");

    Cues cues;
    cues.control(u"Play"_s, {}, 0);
    cues.control(u"SetSpeed"_s, u"2"_s, 2000);
    cues.control(u"Pause"_s, {}, 4500);
    check(cues.positionAt(7000) == 7 && !cues.playing, "player speed and pause");
    cues.control(u"Seek"_s, u"-3"_s, 8000);
    check(cues.positionAt(10000) == 4, "relative seek");
    cues.control(u"Stop"_s, {}, 10000);
    check(cues.positionAt(12000) == 0, "stop");
    cues.control(u"LoadFromPlaylist"_s, u"Orbit"_s, 11000);
    cues.control(u"LoadFromSections"_s, u"Arrival"_s, 12000);
    cues.control(u"Play"_s, {}, 13000);
    check(cues.source == u"Orbit" && cues.section == u"Arrival" && !cues.positionKnown
          && cues.positionAt(14500) == 3, "section position relative to the correct playlist item");
    cues.control(u"LoadFromPlaylist"_s, u"1"_s, 15000);
    check(cues.section.isEmpty() && cues.positionKnown && !cues.playing, "another item clears the previous section");

    const QString api = u"http://localhost:8787/api/scenes/"_s;
    cues.rest(1, api + u"Blue%20sky/apply"_s, 200);
    cues.rest(1, api + u"Blue%20sky/apply"_s, 300);
    cues.rest(1, api + u"Phase%2F2/apply"_s, 400);
    check(cues.scenes.value(u"Blue sky"_s) == 200 && cues.scenes.contains(u"Phase/2"_s), "additive scenes and escaped names");
    cues.rest(1, api + u"Phase%2F2/unapply"_s, 450);
    check(cues.scenes.size() == 1, "unapply");
    cues.rest(1, api + u"Amber/replace"_s, 500);
    cues.rest(1, api + u"Amber/replace"_s, 1000);
    cues.rest(0, api + u"Red/apply"_s, 1200);
    cues.rest(1, u"http://localhost/something/else"_s, 1200);
    check(cues.scenes.size() == 1 && cues.scenes.value(u"Amber"_s) == 1000 && cues.unmodelled == 2,
          "replace restarts the only scene, unrelated commands are counted");
    check(cues.sceneNames.size() == 3 && cues.replacedScenes
          && cues.servers == QSet<QString>{u"http://localhost:8787"_s}, "only addressed scenes and servers participate in restore");

#ifdef CLUX_SUPPORT
    const QVariantMap color{{u"r"_s, 200}, {u"g"_s, 80}, {u"b"_s, 10}};
    const QVariantMap pattern{{u"name"_s, u"A"_s}, {u"type"_s, u"StaticPattern"_s}, {u"color"_s, color}};
    const QVariantMap clip{{u"start"_s, 0}, {u"end"_s, 2}, {u"fadeIn"_s, 1}};
    const QVariantMap tracks{{u"A"_s, QVariantList{clip}}};
    const QVariantMap timeline{{u"duration"_s, 4}, {u"loop"_s, true}, {u"tracks"_s, tracks}};
    const QVariantList library{QVariantMap{{u"name"_s, u"Amber"_s}, {u"patterns"_s, QVariantList{pattern}},
                                           {u"timeline"_s, timeline}}};
    const auto sample = [&](int t) {
        return CLuxPreviewRenderer::sceneSnapshot(library, cues.scenes, t, 3).value(u"frame"_s).toList();
    };
    check(sample(4000).first().toInt() == 0, "timeline gate closed");
    check(sample(1500).first().toInt() == 100 && sample(1500) == sample(5500), "lighting fade and loop");
    check(sample(2000).size() == 9 && sample(2000).first().toInt() == 200, "static scene color");
    const QVariantMap rainbow{{u"name"_s, u"A"_s}, {u"type"_s, u"Rainbow"_s}, {u"speed"_s, 60}};
    auto scene = library.first().toMap();
    scene[u"patterns"_s] = QVariantList{rainbow};
    const auto colors = [&](int t) {
        return CLuxPreviewRenderer::sceneSnapshot({scene}, cues.scenes, t, 3).value(u"frame"_s).toList();
    };
    const auto afterGap = colors(6000); // Five seconds of scene time, three seconds lit.
    scene.remove(u"timeline"_s);
    check(colors(4000) == afterGap && colors(6000) != afterGap, "pattern clocks pause in timeline gaps");
#endif
    return failures ? 1 : 0;
}
