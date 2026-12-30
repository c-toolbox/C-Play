/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

pragma ComponentBehavior: Bound

import QtQuick
import QtQml.Models
import QtQuick.Controls
import QtQuick.Layouts

import org.ctoolbox.cplay

import "Components/WindowHelpers.js" as WindowHelpers

// The whole presentation as a multi-layer timeline.
// Time runs left to right through the slides. Each slide is its intro (to scale), a hold
// of fixed width (the slide stays until it is left; to scale for a slide that advances on
// its own after a hold time) and its outro, which plays while the next slide's intro
// starts, so the outro of a slide overlaps the start of the next one.
// On-click steps in an intro add a small break, since the time after them starts at a click.
// One lane per layer shows its visibility: fading in where it enters, kept through the
// slides it stays visible in, fading out in the outro of the last one.
// Editing: drag the ends of a fade (or its middle) to time it, drag a keyframe, drag the
// grip at the end of a lane's hold to keep the layer visible over more or fewer slides.
// Right-click a fade for its easing, trigger and reset. Drag the grip at the start of a
// lane to give the layer to another slide. Right-click a lane's header for the media in/out
// points and moving the layer; a slide header for its auto-advance hold, whose end can be
// dragged in the ruler. Edits are committed on release and each one can be undone (Ctrl+Z).
// Playback: click a slide header to select it, double-click to trigger it (as in the slide
// list), right-click for more. Drag in the ruler under the live slide's header to scrub its
// intro; Play from marker continues from there. Previous/Next step like the presenter keys.
Window {
    id: root

    required property Actions playerActions
    required property Slides timing

    // The undo button was clicked. Ctrl+Z is handled by the undo action of the main window.
    signal undoRequested()

    title: qsTr("Presentation Timeline")
    width: 1100
    height: 560
    minimumWidth: 600
    minimumHeight: 300
    flags: Qt.Window | Qt.WindowTitleHint | Qt.WindowCloseButtonHint | Qt.WindowMinMaxButtonsHint
    color: Qt.rgba(0.12, 0.12, 0.12, 1)

    readonly property var tlModel: CPlay.slides.timelineModel

    // -----------------------------------------------------------------------
    // Layout constants
    // -----------------------------------------------------------------------
    readonly property int headerWidth: 220
    readonly property int rulerHeight: 40
    readonly property int laneHeight: 34
    readonly property real stepPx: stepWidth(pxPerMs)
    readonly property int endPad: 80

    readonly property color colorSlideFade: "#9aa5b1"
    readonly property color colorEffects: "#ffa040"
    readonly property color colorKeyframes: "#40d0ff"
    readonly property color colorMove: "#7cd67c"
    readonly property color colorPlayhead: "#ff4060"
    readonly property color colorScrub: "#ffd060"

    // -----------------------------------------------------------------------
    // State
    // -----------------------------------------------------------------------
    property real pxPerMs: 0.05
    property real hScroll: 0
    // Copy of tlModel.slides, refreshed with the layout.
    property var slideInfo: []
    // Start of each slide's intro, plus one entry for the end of the last hold.
    property var slideStartX: []
    property real totalWidth: 0
    // Bumped whenever lanes and the ruler must repaint.
    property int paintRevision: 0
    // The trigger index stays set after a slide has faded to black.
    property int liveSlide: -1
    // Playhead position in content pixels, -1 when nothing is live.
    property real playheadX: -1
    property string hoverText: ""
    // The edit being dragged: { lane, hit, start, end, t, a, last, pressMs }, null when none.
    property var drag: null
    property int dragRevision: 0
    // Scrub marker in the live slide's intro: slide -1 when there is none.
    property int scrubSlide: -1
    property int scrubMs: 0
    // Hold being dragged in the ruler: { slide, ms, pressX }, null when none.
    property var holdDrag: null
    // Ms before the live slide advances on its own, -1 when it does not.
    property int autoLeftMs: -1
    readonly property real scrubX: scrubSlide >= 0 && scrubSlide < slideInfo.length && slideStartX.length > scrubSlide + 1
                                   ? introX(scrubSlide, scrubMs) : -1

    // -----------------------------------------------------------------------
    // Layout helpers
    // -----------------------------------------------------------------------
    // At overview scales the fixed breaks alone can be wider than the window.
    function breakScale(scale) {
        return Math.min(1, scale / 0.01);
    }

    function stepWidth(scale) {
        return 16 * breakScale(scale);
    }

    function introWidth(s, scale) {
        var info = slideInfo[s];
        return info ? info.introMs * scale + info.steps.length * stepWidth(scale) : 0;
    }

    function holdWidth(ms, scale) {
        return ms > 0 ? Math.max(12 * breakScale(scale), ms * scale) : 56 * breakScale(scale);
    }

    // Playhead in slide s's hold: it runs through the hold while the slide counts down.
    function holdPlayX(s) {
        var info = slideInfo[s];
        var width = holdWidth(info.autoAdvanceMs, pxPerMs);
        if (info.autoAdvanceMs > 0 && autoLeftMs >= 0)
            return holdStartX(s) + width * (1 - autoLeftMs / info.autoAdvanceMs);
        return holdStartX(s) + width / 2;
    }

    // A long exit can extend beyond the end of one or more following slides.
    function layoutWidth(scale, starts) {
        var x = 0;
        var end = 0;
        for (let s = 0; s < slideInfo.length; ++s) {
            if (starts)
                starts.push(x);
            x += introWidth(s, scale) + holdWidth(slideInfo[s].autoAdvanceMs, scale);
            end = Math.max(end, x + slideInfo[s].outroMs * scale);
        }
        if (starts)
            starts.push(x);
        return end + endPad;
    }

    function relayout() {
        slideInfo = tlModel ? tlModel.slides : [];
        if (scrubSlide >= 0 && (scrubSlide !== CPlay.slides.triggeredSlideIdx || !slideInfo[scrubSlide]
                || !slideInfo[scrubSlide].animated || scrubMs > slideInfo[scrubSlide].introMs))
            scrubSlide = -1;
        var xs = [];
        var width = layoutWidth(pxPerMs, xs);
        slideStartX = xs;
        totalWidth = width;
        clampScroll();
        updatePlayhead();
        paintRevision++;
    }

    // Content x of time t (ms) in slide s's intro.
    function introX(s, t) {
        var info = slideInfo[s];
        if (!info)
            return 0;
        var breaks = 0;
        for (let i = 0; i < info.steps.length; ++i) {
            if (info.steps[i] < t)
                breaks++;
        }
        return slideStartX[s] + t * pxPerMs + breaks * stepPx;
    }

    function holdStartX(s) {
        return slideStartX[s] + introWidth(s, pxPerMs);
    }

    // Content x of time t (ms) in slide s's outro, which starts where the next slide starts.
    function outroX(s, t) {
        return slideStartX[s + 1] + t * pxPerMs;
    }

    // Intro time (ms) at content x in slide s; inside a step break, the step's time.
    function introTimeAtX(s, x) {
        var info = slideInfo[s];
        if (!info)
            return 0;
        var local = x - slideStartX[s];
        var breaks = 0;
        for (let i = 0; i < info.steps.length; ++i) {
            let bx = info.steps[i] * pxPerMs + i * stepPx;
            if (local <= bx)
                break;
            if (local <= bx + stepPx)
                return info.steps[i];
            breaks++;
        }
        return Math.max(0, (local - breaks * stepPx) / pxPerMs);
    }

    // Time (ms, rounded to 10 ms) at content x in slide s's intro (phase 0) or outro (phase 1).
    function timeAtX(s, phase, x) {
        var t = phase === 0 ? introTimeAtX(s, x) : (x - slideStartX[s + 1]) / pxPerMs;
        return Math.max(0, Math.round(t / 10) * 10);
    }

    // Slide whose intro or hold contains content x, -1 if none.
    function slideAtX(x) {
        for (let s = 0; s < slideInfo.length; ++s) {
            if (x >= slideStartX[s] && x < slideStartX[s + 1])
                return s;
        }
        return -1;
    }

    function viewportWidth() {
        return Math.max(1, body.width - headerWidth - vbar.width);
    }

    function clampScroll() {
        hScroll = Math.max(0, Math.min(hScroll, totalWidth - viewportWidth()));
    }

    function zoomBy(factor, anchorViewX) {
        var anchor = anchorViewX !== undefined ? anchorViewX : viewportWidth() / 2;
        // Keep the time under the anchor in place (holds do not scale, so this is approximate).
        var contentX = hScroll + anchor;
        var ratio = totalWidth > 0 ? contentX / totalWidth : 0;
        pxPerMs = Math.max(0.000001, Math.min(1.0, pxPerMs * factor));
        hScroll = ratio * totalWidth - anchor;
        clampScroll();
    }

    function fitAll() {
        if (!slideInfo.length)
            return;
        // Find the largest scale that fits, using the same break and hold widths as the ruler.
        var lo = 0, hi = 1;
        var available = viewportWidth();
        for (let i = 0; i < 32; ++i) {
            let mid = (lo + hi) / 2;
            if (layoutWidth(mid) <= available)
                lo = mid;
            else
                hi = mid;
        }
        pxPerMs = Math.max(0.000001, lo);
        hScroll = 0;
    }

    function sourceText(src) {
        switch (src) {
        case "slideFade": return qsTr("slide fade");
        case "transition": return qsTr("slide transition");
        case "effects": return qsTr("effects");
        case "keyframes": return qsTr("keyframes");
        case "carried": return qsTr("already visible");
        }
        return "";
    }

    function sourceColor(src, fallback) {
        switch (src) {
        case "slideFade": return colorSlideFade;
        case "transition": return colorEffects;
        case "effects": return colorEffects;
        case "keyframes": return colorKeyframes;
        }
        return fallback;
    }

    function laneColor(ownerSlide) {
        if (ownerSlide < 0)
            return Qt.hsla(0.78, 0.35, 0.45, 1);
        return Qt.hsla((ownerSlide * 0.137) % 1.0, 0.45, 0.45, 1);
    }

    function cssColor(c, alpha) {
        return "rgba(" + Math.round(c.r * 255) + "," + Math.round(c.g * 255) + ","
                + Math.round(c.b * 255) + "," + alpha + ")";
    }

    function msText(ms) {
        return ms >= 1000 ? (ms / 1000).toFixed(ms % 1000 === 0 ? 0 : 1) + " s" : ms + " ms";
    }

    // Where the live slide is: within its intro, its hold or (when it is left) its outro.
    function updatePlayhead() {
        var t = CPlay.slides.triggeredSlideIdx;
        if (!visible || t < 0 || t >= slideInfo.length || slideStartX.length <= t + 1
                || (CPlay.slides.triggeredSlideVisibility <= 0 && !CPlay.slides.timelineRunning(t) && !CPlay.slides.outroRunning(t))) {
            liveSlide = -1;
            autoLeftMs = -1;
            playheadX = -1;
            return;
        }
        liveSlide = t;
        autoLeftMs = CPlay.slides.autoAdvanceRemainingMs();
        var info = slideInfo[t];
        var x;
        if (info.animated) {
            let pos = CPlay.slides.timelinePositionMs(t);
            if (CPlay.slides.outroRunning(t))
                x = outroX(t, Math.max(0, pos - info.introMs));
            else if (pos < info.introMs && (pos > 0 || CPlay.slides.timelineRunning(t)))
                x = introX(t, pos);
            else if (pos <= 0)
                x = slideStartX[t];
            else
                x = holdPlayX(t);
        } else {
            let vis = CPlay.slides.triggeredSlideVisibility;
            x = vis >= 100 ? holdPlayX(t) : introX(t, vis / 100 * info.introMs);
        }
        // Follow only while the playhead moves, so the view can be scrolled away from a slide on hold.
        var moved = x !== playheadX;
        playheadX = x;
        if (followCheck.checked && moved) {
            let vw = viewportWidth();
            if (x < hScroll + 20 || x > hScroll + vw - 20) {
                hScroll = x - vw / 3;
                clampScroll();
            }
        }
    }

    // Ctrl+wheel zooms around the mouse, Shift+wheel or a horizontal wheel scrolls in time.
    // Returns false for a plain vertical wheel, which then scrolls the lanes.
    function handleWheel(wheel, viewX) {
        if (wheel.modifiers & Qt.ControlModifier) {
            zoomBy(wheel.angleDelta.y > 0 ? 1.25 : 0.8, viewX);
            return true;
        }
        var d = 0;
        if (wheel.modifiers & Qt.ShiftModifier)
            d = wheel.angleDelta.y !== 0 ? wheel.angleDelta.y : wheel.angleDelta.x;
        else if (wheel.angleDelta.x !== 0 && Math.abs(wheel.angleDelta.x) > Math.abs(wheel.angleDelta.y))
            d = wheel.angleDelta.x;
        if (d === 0)
            return false;
        hScroll -= d;
        clampScroll();
        return true;
    }

    function openEffects(slideIdx, row, phase) {
        effectsLoader.active = false;
        effectsLoader.slideIdx = slideIdx;
        effectsLoader.layerRow = row;
        effectsLoader.phase = phase;
        effectsLoader.active = true;
        if (effectsLoader.item) {
            WindowHelpers.showWindow(effectsLoader.item);
        }
    }

    // Commits the dragged edit and shows the result at once.
    function commitDrag() {
        var d = drag;
        drag = null;
        dragRevision++;
        if (!d || !tlModel)
            return;
        var h = d.hit;
        var changed = false;
        if (h.type === "ramp" && (d.start !== h.startMs || d.end !== h.endMs))
            changed = tlModel.setFade(h.slide, h.row, h.phase, d.start, d.end);
        else if (h.type === "kf" && (d.t !== h.t || Math.abs(d.a - h.a) > 0.001))
            changed = tlModel.moveKeyframe(h.slide, h.row, h.kfIdx, d.t, d.a, h.outro);
        else if (h.type === "span" && d.last !== h.last)
            changed = tlModel.setSpan(h.owner, h.ownerRow, d.last);
        else if (h.type === "owner" && d.to !== h.owner)
            changed = tlModel.moveToSlide(h.owner, h.ownerRow, d.to);
        if (changed)
            tlModel.rebuild();
    }

    // As double-clicking the slide in the slide list.
    function triggerSlide(s) {
        if (s < 0 || s >= slideInfo.length)
            return;
        CPlay.slides.selectedSlideIdx = s;
        CPlay.slides.slideFadeTime = PresentationSettings.fadeDurationToNextSlide;
        CPlay.slides.triggeredSlideIdx = s;
    }

    function canScrub(s) {
        return s >= 0 && s === liveSlide && s === CPlay.slides.triggeredSlideIdx && s < slideInfo.length
                && slideInfo[s].animated && !CPlay.slides.timelineRunning(s) && !CPlay.slides.outroRunning(s);
    }

    function scrubTo(s, x) {
        var t = Math.min(slideInfo[s].introMs, timeAtX(s, 0, x));
        scrubSlide = s;
        scrubMs = t;
        CPlay.slides.slide(s).applyTimelineAt(t);
        hoverText = qsTr("Slide %1 at %2").arg(s + 1).arg(msText(t));
    }

    function playFromScrub() {
        if (!canScrub(scrubSlide))
            return;
        CPlay.slides.startTimelineFrom(scrubSlide, scrubMs);
        scrubSlide = -1;
    }

    function openSlideTimeline(s) {
        if (s < 0 || s >= slideInfo.length)
            return;
        slideTimelineWin.slideIndex = s;
        slideTimelineWin.rebuildAllTracks();
        WindowHelpers.showWindow(slideTimelineWin);
    }

    onVisibleChanged: {
        if (tlModel)
            tlModel.active = visible;
        if (visible)
            relayout();
        else
            rehearsal.close();
    }
    ShowRehearsal {
        id: rehearsal
        timeline: root.tlModel
        timing: root.timing
        transientParent: root
    }
    onPxPerMsChanged: relayout()
    onScrubXChanged: ruler.requestPaint()
    onLiveSlideChanged: ruler.requestPaint()
    onHScrollChanged: {
        if (!hbar.pressed)
            hbar.position = totalWidth > 0 ? hScroll / totalWidth : 0;
        paintRevision++;
    }
    onTotalWidthChanged: {
        if (!hbar.pressed)
            hbar.position = totalWidth > 0 ? hScroll / totalWidth : 0;
    }

    Connections {
        target: root.tlModel
        function onSlidesChanged() { root.relayout(); }
    }
    Connections {
        target: CPlay.slides
        function onTriggeredSlideChanged() {
            root.scrubSlide = -1;
            root.paintRevision++;
        }
        function onSelectedSlideChanged() { root.paintRevision++; }
        function onAutoAdvanceEnabledChanged() { ruler.requestPaint(); }
    }

    // The live slide's position: polled while shown, it moves with timers in C++ and QML.
    Timer {
        interval: 40
        repeat: true
        running: root.visible
        onTriggered: root.updatePlayhead()
    }

    SlideTimeline {
        id: slideTimelineWin
        slideIndex: -1
    }

    // Effects of one layer, opened from a fade's context menu.
    Loader {
        id: effectsLoader
        property int slideIdx: -1
        property int layerRow: -1
        property int phase: 0
        active: false
        sourceComponent: LayerEffectsPane {
            tab: effectsLoader.phase
            slideIndex: effectsLoader.slideIdx
            layerFilter: effectsLoader.layerRow
            slideTimeline: slideTimelineWin
        }
    }


    SlideTransitionDialog {
        id: transitionDialog
    }

    // Context menu of a slide header.
    Menu {
        id: slideMenu
        property int slide: -1
        property int localMs: 0
        property real holdFraction: -1
        MenuItem {
            enabled: false
            text: slideMenu.slide >= 0 && slideMenu.slide < root.slideInfo.length
                  ? (slideMenu.slide + 1) + ". " + root.slideInfo[slideMenu.slide].name : ""
        }
        MenuSeparator {}
        MenuItem {
            text: qsTr("Rehearse here…")
            enabled: !!root.slideInfo[slideMenu.slide] && !root.slideInfo[slideMenu.slide].skipped
            onTriggered: rehearsal.showFor(slideMenu.slide, slideMenu.localMs, slideMenu.holdFraction)
        }
        MenuItem {
            text: slideMenu.slide >= 0 && slideMenu.slide === root.liveSlide ? qsTr("Fade out slide") : qsTr("Trigger slide")
            icon.name: "media-playback-start"
            onTriggered: root.triggerSlide(slideMenu.slide)
        }
        MenuItem {
            text: qsTr("Select slide")
            onTriggered: CPlay.slides.selectedSlideIdx = slideMenu.slide
        }
        MenuItem {
            text: qsTr("Default slide transition…")
            onTriggered: transitionDialog.openFor(CPlay.slides.slide(slideMenu.slide))
        }
        Menu {
            id: autoAdvanceMenu
            title: qsTr("Advance automatically")
            readonly property int current: slideMenu.slide >= 0 && slideMenu.slide < root.slideInfo.length
                                           ? root.slideInfo[slideMenu.slide].autoAdvanceMs : 0
            Instantiator {
                model: [0, 1000, 2000, 3000, 5000, 10000, 15000, 30000, 60000]
                delegate: MenuItem {
                    required property int index
                    required property var modelData
                    text: modelData === 0 ? qsTr("Off (cue by hand)") : qsTr("After %1").arg(root.msText(modelData))
                    checkable: true
                    checked: autoAdvanceMenu.current === modelData
                    onTriggered: if (root.tlModel.setAutoAdvance(slideMenu.slide, modelData)) root.tlModel.rebuild()
                }
                onObjectAdded: (index, object) => autoAdvanceMenu.insertItem(index, object)
                onObjectRemoved: (index, object) => autoAdvanceMenu.removeItem(object)
            }
        }
        MenuSeparator {}
        MenuItem {
            text: qsTr("Open slide timeline\u2026")
            icon.name: "chronometer"
            onTriggered: root.openSlideTimeline(slideMenu.slide)
        }
        MenuItem {
            text: qsTr("Animation effects\u2026")
            onTriggered: root.openEffects(slideMenu.slide, -1, 0)
        }
    }

    // Context menu of a fade: { slide, row, phase, kind, easing, trigger }
    Menu {
        id: rampMenu
        property var target: null
        readonly property bool isEffect: target !== null && target.kind === 1
        readonly property bool isIntro: target !== null && target.phase === 0

        function apply(ok) {
            if (ok)
                root.tlModel.rebuild();
        }

        MenuItem {
            enabled: false
            text: rampMenu.target === null ? ""
                  : (rampMenu.target.phase === 0 ? qsTr("Fade-in") : qsTr("Fade-out"))
                    + " \u2013 " + (rampMenu.target.kind === 2 ? qsTr("keyframes")
                                    : rampMenu.target.kind === 1 ? qsTr("effect") : qsTr("slide fade"))
        }
        MenuSeparator {}
        Menu {
            id: easingMenu
            title: qsTr("Easing")
            Instantiator {
                model: root.tlModel ? root.tlModel.easingNames() : []
                delegate: MenuItem {
                    required property int index
                    required property var modelData
                    text: modelData
                    checkable: true
                    checked: rampMenu.target !== null && rampMenu.target.kind !== 0 && rampMenu.target.easing === index
                    onTriggered: rampMenu.apply(root.tlModel.setFadeEasing(rampMenu.target.slide, rampMenu.target.row,
                                                                           rampMenu.target.phase, index))
                }
                onObjectAdded: (index, object) => easingMenu.insertItem(index, object)
                onObjectRemoved: (index, object) => easingMenu.removeItem(object)
            }
        }
        Menu {
            id: triggerMenu
            title: qsTr("Start")
            enabled: rampMenu.isIntro && (rampMenu.target.kind !== 2)
            MenuItem {
                text: qsTr("On click")
                checkable: true
                checked: rampMenu.isEffect && rampMenu.target.trigger === 0
                onTriggered: rampMenu.apply(root.tlModel.setFadeTrigger(rampMenu.target.slide, rampMenu.target.row,
                                                                        rampMenu.target.phase, 0))
            }
            MenuItem {
                text: qsTr("With previous")
                checkable: true
                checked: rampMenu.isEffect && rampMenu.target.trigger === 1
                onTriggered: rampMenu.apply(root.tlModel.setFadeTrigger(rampMenu.target.slide, rampMenu.target.row,
                                                                        rampMenu.target.phase, 1))
            }
            MenuItem {
                text: qsTr("After previous")
                checkable: true
                checked: rampMenu.isEffect && rampMenu.target.trigger === 2
                onTriggered: rampMenu.apply(root.tlModel.setFadeTrigger(rampMenu.target.slide, rampMenu.target.row,
                                                                        rampMenu.target.phase, 2))
            }
        }
        MenuItem {
            text: qsTr("Reset to slide fade")
            enabled: rampMenu.isEffect
            onTriggered: rampMenu.apply(root.tlModel.resetFade(rampMenu.target.slide, rampMenu.target.row, rampMenu.target.phase))
        }
        MenuSeparator {}
        MenuItem {
            text: qsTr("Edit effects of this layer\u2026")
            onTriggered: root.openEffects(rampMenu.target.slide, rampMenu.target.row, rampMenu.target.phase)
        }
    }

    // Context menu of a lane: { owner, ownerRow, title, master, media }
    Menu {
        id: laneMenu
        property var target: null

        MenuItem {
            enabled: false
            text: laneMenu.target ? laneMenu.target.title : ""
        }
        MenuSeparator {}
        MenuItem {
            text: qsTr("Media in/out points\u2026")
            enabled: laneMenu.target !== null && laneMenu.target.media !== undefined && laneMenu.target.media.available === true
            onTriggered: mediaDialog.openFor(laneMenu.target.owner, laneMenu.target.ownerRow, laneMenu.target.title)
        }
        Menu {
            id: moveMenu
            title: qsTr("Move to slide")
            enabled: laneMenu.target !== null && !laneMenu.target.master
            Instantiator {
                model: root.slideInfo.length
                delegate: MenuItem {
                    required property int index
                    text: (index + 1) + ". " + (index < root.slideInfo.length ? root.slideInfo[index].name : "")
                    enabled: laneMenu.target !== null && index !== laneMenu.target.owner
                    checkable: true
                    checked: laneMenu.target !== null && index === laneMenu.target.owner
                    onTriggered: if (root.tlModel.moveToSlide(laneMenu.target.owner, laneMenu.target.ownerRow, index)) root.tlModel.rebuild()
                }
                onObjectAdded: (index, object) => moveMenu.insertItem(index, object)
                onObjectRemoved: (index, object) => moveMenu.removeItem(object)
            }
        }
        MenuSeparator {}
        MenuItem {
            text: qsTr("Open slide timeline\u2026")
            icon.name: "chronometer"
            enabled: laneMenu.target !== null && !laneMenu.target.master
            onTriggered: root.openSlideTimeline(laneMenu.target.owner)
        }
    }

    // Media in/out points (the section) of a video layer.
    Dialog {
        id: mediaDialog
        property int owner: -1
        property int ownerRow: -1
        property string layerTitle: ""
        property var info: ({})
        readonly property real inValue: parseFloat(inField.text.replace(",", "."))
        readonly property real outValue: parseFloat(outField.text.replace(",", "."))
        readonly property bool valid: !enabledCheck.checked
                                      || (!isNaN(inValue) && !isNaN(outValue) && outValue > inValue)

        title: qsTr("Media in/out points")
        modal: true
        anchors.centerIn: Overlay.overlay
        standardButtons: Dialog.Ok | Dialog.Cancel

        function secondsText(v) { return (Math.round(v * 100) / 100).toString(); }

        function openFor(owner, row, title) {
            mediaDialog.owner = owner;
            ownerRow = row;
            layerTitle = title;
            info = root.tlModel.mediaSection(owner, row);
            enabledCheck.checked = info.enabled === true;
            inField.text = secondsText(info.start || 0);
            outField.text = secondsText(info.end || 0);
            open();
        }

        function currentPosition() {
            var m = root.tlModel.mediaSection(owner, ownerRow);
            return m.position || 0;
        }

        onOpened: standardButton(Dialog.Ok).enabled = Qt.binding(() => mediaDialog.valid)
        onAccepted: {
            var start = isNaN(inValue) ? 0 : inValue;
            var end = isNaN(outValue) ? start : outValue;
            if (root.tlModel.setMediaSection(owner, ownerRow, enabledCheck.checked, start, end))
                root.tlModel.rebuild();
        }

        ColumnLayout {
            spacing: 8
            Label {
                text: mediaDialog.layerTitle
                font.bold: true
            }
            CheckBox {
                id: enabledCheck
                text: qsTr("Play only a section of the media")
            }
            GridLayout {
                columns: 3
                enabled: enabledCheck.checked
                Label { text: qsTr("In (s)") }
                TextField {
                    id: inField
                    Layout.preferredWidth: 110
                    validator: RegularExpressionValidator { regularExpression: /[0-9]*([.,][0-9]*)?/ }
                }
                Button {
                    text: qsTr("Current position")
                    onClicked: inField.text = mediaDialog.secondsText(mediaDialog.currentPosition())
                }
                Label { text: qsTr("Out (s)") }
                TextField {
                    id: outField
                    Layout.preferredWidth: 110
                    validator: RegularExpressionValidator { regularExpression: /[0-9]*([.,][0-9]*)?/ }
                }
                Button {
                    text: qsTr("Current position")
                    onClicked: outField.text = mediaDialog.secondsText(mediaDialog.currentPosition())
                }
            }
            Label {
                Layout.maximumWidth: 360
                wrapMode: Text.WordWrap
                color: mediaDialog.valid ? "#aaa" : "#ff8080"
                text: !mediaDialog.valid ? qsTr("Out must be after in.")
                      : (mediaDialog.info.duration > 0 ? qsTr("Media length: %1 s.").arg(mediaDialog.secondsText(mediaDialog.info.duration))
                                                       : qsTr("Media length unknown (not playing on this computer)."))
                        + " " + (mediaDialog.info.loop ? qsTr("Plays from in and loops back at out.")
                                                       : qsTr("Plays from in and pauses at out."))
            }
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // -------------------------------------------------------------------
        // Toolbar
        // -------------------------------------------------------------------
        RowLayout {
            Layout.fillWidth: true
            Layout.margins: 4
            spacing: 6

            ToolButton {
                icon.name: "zoom-out"
                onClicked: root.zoomBy(1 / 1.5)
                ToolTip.visible: hovered
                ToolTip.text: qsTr("Zoom out (Ctrl+wheel)")
            }
            ToolButton {
                icon.name: "zoom-in"
                onClicked: root.zoomBy(1.5)
                ToolTip.visible: hovered
                ToolTip.text: qsTr("Zoom in (Ctrl+wheel)")
            }
            ToolButton {
                icon.name: "zoom-fit-width"
                onClicked: root.fitAll()
                ToolTip.visible: hovered
                ToolTip.text: qsTr("Fit the whole presentation")
            }
            CheckBox {
                id: followCheck
                text: qsTr("Follow live slide")
                checked: true
            }
            ToolButton {
                icon.name: "edit-undo"
                enabled: root.tlModel && root.tlModel.canUndo
                onClicked: root.undoRequested()
                ToolTip.visible: hovered
                ToolTip.text: qsTr("Undo the last timeline edit")
            }
            ToolButton {
                icon.name: "view-refresh"
                onClicked: if (root.tlModel) root.tlModel.rebuild()
                ToolTip.visible: hovered
                ToolTip.text: qsTr("Refresh")
            }
            ToolButton {
                text: qsTr("Rehearse…")
                enabled: root.slideInfo.some(s => !s.skipped)
                onClicked: rehearsal.showFor(CPlay.slides.selectedSlideIdx, 0, -1)
                ToolTip.visible: hovered
                ToolTip.text: qsTr("Inspect the expected state at any show time without triggering cues")
            }

            ToolSeparator {}

            ToolButton {
                icon.name: "go-previous"
                enabled: root.playerActions.slidePreviousAction.enabled
                onClicked: root.playerActions.slidePreviousAction.trigger()
                ToolTip.visible: hovered
                ToolTip.text: qsTr("Previous step or slide")
            }
            ToolButton {
                icon.name: "go-next"
                enabled: root.playerActions.slideNextAction.enabled
                onClicked: root.playerActions.slideNextAction.trigger()
                ToolTip.visible: hovered
                ToolTip.text: qsTr("Next step or slide")
            }
            CheckBox {
                text: qsTr("Auto-advance")
                checked: CPlay.slides.autoAdvanceEnabled
                onToggled: CPlay.slides.autoAdvanceEnabled = checked
                ToolTip.visible: hovered
                ToolTip.text: qsTr("Slides with a hold time advance on their own (right-click a slide header to set it)")
            }
            ToolButton {
                icon.name: "media-playback-start"
                enabled: root.canScrub(root.scrubSlide)
                onClicked: root.playFromScrub()
                ToolTip.visible: hovered
                ToolTip.text: qsTr("Play the live slide from the scrub marker")
            }
            Label {
                id: liveLabel
                Layout.minimumWidth: 0
                Layout.maximumWidth: 260
                elide: Text.ElideRight
                font.pointSize: 8
                color: "#ccc"
                text: {
                    var _r = root.paintRevision;
                    var t = root.liveSlide;
                    if (t < 0 || t >= root.slideInfo.length)
                        return qsTr("No live slide");
                    var steps = CPlay.slides.remainingAnimationSteps;
                    return qsTr("Live: %1. %2").arg(t + 1).arg(root.slideInfo[t].name)
                            + (steps > 0 ? qsTr(" \u00B7 %n click(s) left", "", steps) : "")
                            + (root.autoLeftMs >= 0 ? qsTr(" \u00B7 next in %1 s").arg((root.autoLeftMs / 1000).toFixed(1)) : "");
                }
            }

            Item { Layout.fillWidth: true }

            Repeater {
                model: [
                    { label: qsTr("Slide fade"), color: root.colorSlideFade },
                    { label: qsTr("Effects"), color: root.colorEffects },
                    { label: qsTr("Keyframes"), color: root.colorKeyframes },
                    { label: qsTr("Move"), color: root.colorMove }
                ]
                delegate: RowLayout {
                    id: rowDelegate
                    visible: root.width >= 1050
                    required property var modelData
                    spacing: 3
                    Rectangle {
                        Layout.preferredWidth: 14; Layout.preferredHeight: 4
                        color: rowDelegate.modelData.color
                    }
                    Label {
                        text: rowDelegate.modelData.label
                        font.pointSize: 8
                        color: "#bbb"
                    }
                }
            }
        }

        // -------------------------------------------------------------------
        // Ruler + lanes
        // -------------------------------------------------------------------
        Item {
            id: body
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true

            onWidthChanged: { root.clampScroll(); root.paintRevision++; }

            // Corner above the lane headers
            Rectangle {
                x: 0; y: 0
                width: root.headerWidth
                height: root.rulerHeight
                color: Qt.rgba(0.10, 0.10, 0.10, 1)
                Label {
                    anchors.fill: parent
                    anchors.leftMargin: 8
                    verticalAlignment: Text.AlignVCenter
                    text: qsTr("Layers  ↓ | Slides →")
                    color: "#888"
                    font.pointSize: 8
                }
            }

            Canvas {
                id: ruler
                x: root.headerWidth
                y: 0
                width: root.viewportWidth()
                height: root.rulerHeight

                property int revision: root.paintRevision
                onRevisionChanged: requestPaint()
                onWidthChanged: requestPaint()

                onPaint: {
                    var ctx = getContext("2d");
                    ctx.reset();
                    ctx.fillStyle = "#1a1a1a";
                    ctx.fillRect(0, 0, width, height);
                    var off = root.hScroll;
                    var n = root.slideInfo.length;
                    var live = root.liveSlide;
                    var selected = CPlay.slides.selectedSlideIdx;
                    ctx.font = "11px sans-serif";
                    for (let s = 0; s < n; ++s) {
                        let info = root.slideInfo[s];
                        let x0 = root.slideStartX[s] - off;
                        let x1 = root.slideStartX[s + 1] - off;
                        if (x1 < 0 || x0 > width)
                            continue;
                        // Slide header block
                        ctx.fillStyle = s === live ? "#3a2a30" : (s % 2 === 0 ? "#262626" : "#2c2c2c");
                        ctx.fillRect(x0, 0, x1 - x0, 20);
                        ctx.fillStyle = info.skipped ? "#666" : (info.animated ? "#e0e0e0" : "#c8c8c8");
                        ctx.save();
                        ctx.beginPath();
                        ctx.rect(x0 + 2, 0, Math.max(0, x1 - x0 - 4), 20);
                        ctx.clip();
                        let label = (s + 1) + ". " + info.name + (info.hasTimeline ? "  ⏱" : "")
                                + (info.autoAdvanceMs > 0 ? "  \u21A6 " + root.msText(info.autoAdvanceMs) : "")
                                + (info.skipped ? "  " + qsTr("(skipped)") : "");
                        ctx.fillText(label, x0 + 5, 14);
                        ctx.restore();
                        if (s === selected) {
                            ctx.strokeStyle = "#5a9bd8";
                            ctx.lineWidth = 1;
                            ctx.strokeRect(x0 + 0.5, 0.5, x1 - x0 - 1, 19);
                        }

                        let hx = root.holdStartX(s) - off;
                        if (info.autoAdvanceMs > 0) {
                            // Hold to scale, then the slide advances on its own; its end can be dragged.
                            let holdMs = root.holdDrag && root.holdDrag.slide === s ? root.holdDrag.ms : info.autoAdvanceMs;
                            let hw = root.holdWidth(holdMs, root.pxPerMs);
                            ctx.fillStyle = CPlay.slides.autoAdvanceEnabled ? "#3c6a46" : "#4a4a4a";
                            ctx.fillRect(hx, 25, hw, 8);
                            ctx.fillStyle = "#e8e8e8";
                            ctx.fillRect(hx + hw - 3, 22, 3, 14);
                            ctx.font = "9px sans-serif";
                            let holdLabel = "\u21A6 " + root.msText(holdMs);
                            if (ctx.measureText(holdLabel).width + 6 <= hw)
                                ctx.fillText(holdLabel, hx + 3, 32);
                            ctx.font = "11px sans-serif";
                        } else {
                            // Hold: zig-zag break
                            ctx.strokeStyle = "#777";
                            ctx.lineWidth = 1;
                            ctx.beginPath();
                            let zy = 30;
                            ctx.moveTo(hx, zy);
                            for (let z = 0; z <= 8; ++z)
                                ctx.lineTo(hx + z * (x1 - hx) / 8, zy + (z % 2 === 0 ? -4 : 4));
                            ctx.stroke();
                        }

                        // Time ticks over the intro
                        let stepMs = 100;
                        let steps = [100, 250, 500, 1000, 2000, 5000, 10000, 30000, 60000];
                        for (let k = 0; k < steps.length; ++k) {
                            stepMs = steps[k];
                            if (stepMs * root.pxPerMs >= 40)
                                break;
                        }
                        ctx.strokeStyle = "#555";
                        ctx.fillStyle = "#888";
                        ctx.font = "9px sans-serif";
                        for (let t = 0; t <= info.introMs; t += stepMs) {
                            let tx = root.introX(s, t) - off;
                            ctx.beginPath();
                            ctx.moveTo(tx, 22);
                            ctx.lineTo(tx, t === 0 ? root.rulerHeight : 27);
                            ctx.stroke();
                            if (t > 0 && tx > x0 + 2)
                                ctx.fillText(root.msText(t), tx + 2, 36);
                        }
                        // On-click step markers
                        ctx.fillStyle = "#ffd060";
                        for (let i = 0; i < info.steps.length; ++i) {
                            let sx = root.introX(s, info.steps[i]) - off;
                            ctx.fillRect(sx, 22, root.stepPx, 6);
                        }
                        ctx.font = "11px sans-serif";
                    }
                    // Outro of the last slide, after its hold
                    if (n > 0) {
                        let ox = root.slideStartX[n] - off;
                        ctx.fillStyle = "#222";
                        ctx.fillRect(ox, 0, root.slideInfo[n - 1].outroMs * root.pxPerMs, 20);
                        ctx.fillStyle = "#888";
                        ctx.fillText(qsTr("End"), ox + 5, 14);
                    }
                    ctx.strokeStyle = "#444";
                    ctx.beginPath();
                    ctx.moveTo(0, height - 0.5);
                    ctx.lineTo(width, height - 0.5);
                    ctx.stroke();
                    // Scrub marker
                    if (root.scrubX >= 0) {
                        let mx = root.scrubX - off;
                        ctx.fillStyle = root.colorScrub;
                        ctx.beginPath();
                        ctx.moveTo(mx - 5, 21);
                        ctx.lineTo(mx + 5, 21);
                        ctx.lineTo(mx, 28);
                        ctx.closePath();
                        ctx.fill();
                    }
                }

                MouseArea {
                    id: rulerMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    acceptedButtons: Qt.LeftButton | Qt.RightButton
                    preventStealing: true
                    // Slide being scrubbed by this press, -1 when the press does not scrub.
                    property int scrubbing: -1

                    // Slide whose auto-advance hold ends at content x (within a few pixels), -1 for none.
                    function holdEndAt(cx) {
                        for (let s = 0; s < root.slideInfo.length; ++s) {
                            if (root.slideInfo[s].autoAdvanceMs > 0 && Math.abs(cx - root.slideStartX[s + 1]) <= 5)
                                return s;
                        }
                        return -1;
                    }

                    onPressed: (mouse) => {
                        var cx = mouse.x + root.hScroll;
                        scrubbing = -1;
                        root.holdDrag = null;
                        var he = mouse.y >= 20 && mouse.button === Qt.LeftButton ? holdEndAt(cx) : -1;
                        if (he >= 0) {
                            root.holdDrag = { slide: he, ms: root.slideInfo[he].autoAdvanceMs, pressX: cx };
                            return;
                        }
                        var s = root.slideAtX(cx);
                        if (s < 0)
                            return;
                        if (mouse.button === Qt.RightButton) {
                            slideMenu.slide = s;
                            const hold = root.holdStartX(s);
                            slideMenu.localMs = mouse.y < 20 ? 0 : Math.min(root.slideInfo[s].introMs, root.timeAtX(s, 0, cx));
                            slideMenu.holdFraction = mouse.y >= 20 && cx >= hold
                                    ? (cx - hold) / Math.max(1, root.slideStartX[s + 1] - hold) : -1;
                            slideMenu.popup();
                            return;
                        }
                        if (mouse.y < 20) {
                            CPlay.slides.selectedSlideIdx = s;
                            return;
                        }
                        if (root.canScrub(s)) {
                            scrubbing = s;
                            root.scrubTo(s, cx);
                        } else {
                            root.hoverText = s === root.liveSlide
                                    ? qsTr("Slide %1 is playing or has nothing to scrub").arg(s + 1)
                                    : qsTr("Trigger slide %1 (double-click its header) to scrub it").arg(s + 1);
                        }
                    }
                    onReleased: {
                        scrubbing = -1;
                        var hd = root.holdDrag;
                        root.holdDrag = null;
                        if (hd && hd.ms !== root.slideInfo[hd.slide].autoAdvanceMs && root.tlModel.setAutoAdvance(hd.slide, hd.ms))
                            root.tlModel.rebuild();
                        else if (hd)
                            root.paintRevision++;
                    }
                    onCanceled: {
                        scrubbing = -1;
                        root.holdDrag = null;
                        root.paintRevision++;
                    }
                    onDoubleClicked: (mouse) => {
                        if (mouse.button === Qt.LeftButton && mouse.y < 20)
                            root.triggerSlide(root.slideAtX(mouse.x + root.hScroll));
                    }
                    onPositionChanged: (mouse) => {
                        var cx = mouse.x + root.hScroll;
                        if (root.holdDrag && pressed) {
                            let hs = root.holdDrag.slide;
                            // Short holds have a minimum screen width, so use the drag distance.
                            let pressX = root.holdDrag.pressX;
                            let duration = root.slideInfo[hs].autoAdvanceMs + (cx - pressX) / root.pxPerMs;
                            let ms = Math.max(100, Math.round(duration / 100) * 100);
                            root.holdDrag = { slide: hs, ms: ms, pressX: pressX };
                            root.hoverText = qsTr("Slide %1 advances %2 after its intro").arg(hs + 1).arg(root.msText(ms));
                            root.paintRevision++;
                            return;
                        }
                        cursorShape = mouse.y >= 20 && holdEndAt(cx) >= 0 ? Qt.SizeHorCursor : Qt.ArrowCursor;
                        if (scrubbing >= 0 && pressed) {
                            if (root.canScrub(scrubbing))
                                root.scrubTo(scrubbing, Math.max(root.slideStartX[scrubbing], Math.min(cx, root.holdStartX(scrubbing))));
                            return;
                        }
                        var s = root.slideAtX(cx);
                        if (s < 0) {
                            root.hoverText = "";
                            return;
                        }
                        var info = root.slideInfo[s];
                        if (mouse.y >= 20 && holdEndAt(cx) >= 0) {
                            root.hoverText = qsTr("Drag to change how long slide %1 holds before it advances").arg(holdEndAt(cx) + 1);
                            return;
                        }
                        var hint = mouse.y < 20 ? qsTr("Click to select, double-click to trigger, right-click for more.")
                                 : (root.canScrub(s) ? qsTr("Drag to scrub the live slide.")
                                                     : qsTr("Scrubbing needs the slide to be live and not playing."));
                        root.hoverText = qsTr("Slide %1 \u2013 %2: intro %3, outro %4%5. %6")
                            .arg(s + 1).arg(info.name).arg(root.msText(info.introMs)).arg(root.msText(info.outroMs))
                            .arg(info.steps.length > 0 ? qsTr(", %n on-click step(s)", "", info.steps.length) : "")
                            .arg(hint);
                    }
                    onExited: root.hoverText = ""
                    onWheel: (wheel) => { wheel.accepted = root.handleWheel(wheel, wheel.x); }
                }
            }

            ListView {
                id: lanesView
                x: 0
                y: root.rulerHeight
                width: body.width
                height: body.height - root.rulerHeight - hbar.height
                clip: true
                model: root.tlModel
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: ScrollBar { id: vbar }

                delegate: Item {
                    id: lane
                    width: lanesView.width
                    height: root.laneHeight

                    required property int index
                    required property var model

                    readonly property var segments: model.segments
                    readonly property bool isMaster: model.master
                    readonly property int ownerSlide: model.ownerSlide
                    readonly property color baseColor: root.laneColor(ownerSlide)
                    readonly property bool dragged: root.drag !== null && root.drag.lane === index

                    // Vertical placement of the envelope inside the lane canvas.
                    function yOf(a) { return (laneCanvas.height - 9) - a * (laneCanvas.height - 13); }
                    function alphaAt(y) { return Math.max(0, Math.min(1, ((laneCanvas.height - 9) - y) / (laneCanvas.height - 13))); }

                    // What an edit at (mx, my) in the lane canvas grabs, null for nothing.
                    function hitTest(mx, my) {
                        if (isMaster || !segments)
                            return null;
                        var cx = mx + root.hScroll;
                        var segs = segments;
                        // Keyframes first: they sit on the ends of keyframe fades.
                        for (let i = 0; i < segs.length; ++i) {
                            let seg = segs[i];
                            let leaves = seg.outro.length > 0;
                            for (let k = 0; k < seg.keyframes.length; ++k) {
                                let kf = seg.keyframes[k];
                                if (kf.outro && !leaves)
                                    continue;
                                let kx = kf.outro ? root.outroX(seg.slide, kf.t) : root.introX(seg.slide, kf.t);
                                if (Math.abs(cx - kx) <= 6 && Math.abs(my - yOf(kf.a)) <= 6)
                                    return { type: "kf", slide: seg.slide, row: seg.row, kfIdx: kf.idx,
                                             outro: kf.outro, t: kf.t, a: kf.a };
                            }
                        }
                        // The span grip at the end of the last slide's hold.
                        var last = segs[segs.length - 1];
                        var gx = root.slideStartX[last.slide + 1];
                        if (lane.ownerSlide >= 0 && cx >= gx - 14 && cx <= gx - 3)
                            return { type: "span", owner: lane.ownerSlide, ownerRow: lane.model.ownerRow,
                                     last: lane.model.lastSlide };
                        // The owner grip at the top of the start of the owner slide.
                        var ox = root.slideStartX[lane.ownerSlide];
                        if (lane.ownerSlide >= 0 && cx >= ox + 3 && cx <= ox + 14 && my <= laneCanvas.height / 2)
                            return { type: "owner", owner: lane.ownerSlide, ownerRow: lane.model.ownerRow,
                                     last: lane.model.lastSlide, to: lane.ownerSlide };
                        // Fade ends and bodies
                        for (let j = 0; j < segs.length; ++j) {
                            let sg = segs[j];
                            let ramps = [];
                            if (sg.inRamp !== undefined)
                                ramps.push({ phase: 0, r: sg.inRamp });
                            if (sg.outRamp !== undefined)
                                ramps.push({ phase: 1, r: sg.outRamp });
                            for (let q = 0; q < ramps.length; ++q) {
                                let r = ramps[q].r;
                                let ph = ramps[q].phase;
                                let sx = ph === 0 ? root.introX(sg.slide, r.startMs) : root.outroX(sg.slide, r.startMs);
                                let ex = ph === 0 ? root.introX(sg.slide, r.endMs) : root.outroX(sg.slide, r.endMs);
                                let part = "";
                                if (Math.abs(cx - ex) <= 5)
                                    part = "end";
                                else if (Math.abs(cx - sx) <= 5)
                                    part = "start";
                                else if (cx > sx && cx < ex)
                                    part = "move";
                                if (part !== "")
                                    return { type: "ramp", part: part, slide: sg.slide, row: sg.row, phase: ph,
                                             kind: r.kind, startMs: r.startMs, endMs: r.endMs,
                                             easing: r.easing, trigger: r.trigger };
                            }
                        }
                        return null;
                    }

                    function hitText(h) {
                        if (h.type === "kf")
                            return qsTr("Keyframe at %1, %2% \u2013 drag to move it").arg(root.msText(h.t)).arg(Math.round(h.a * 100));
                        if (h.type === "span")
                            return qsTr("Visible up to slide %1 \u2013 drag to keep it over more or fewer slides").arg(h.last + 1);
                        if (h.type === "owner")
                            return qsTr("Owned by slide %1 \u2013 drag to give the layer to another slide (it is loaded anew there)").arg(h.owner + 1);
                        var what = h.phase === 0 ? qsTr("Fade-in") : qsTr("Fade-out");
                        var by = h.kind === 2 ? qsTr("keyframes") : h.kind === 1 ? qsTr("effect") : qsTr("slide fade");
                        return qsTr("%1 by %2, %3\u2013%4 \u2013 drag the ends or the middle, right-click for more")
                            .arg(what).arg(by).arg(root.msText(h.startMs)).arg(root.msText(h.endMs));
                    }

                    function openMenu() {
                        laneMenu.target = { owner: lane.ownerSlide, ownerRow: lane.model.ownerRow, title: lane.model.title,
                                            master: lane.isMaster, media: lane.model.media };
                        laneMenu.popup();
                    }

                    // Lane header
                    Rectangle {
                        width: root.headerWidth
                        height: parent.height
                        MouseArea {
                            anchors.fill: parent
                            acceptedButtons: Qt.RightButton
                            onClicked: lane.openMenu()
                        }
                        color: lane.index === root.tlModel.masterLaneCount ? Qt.rgba(0.2, 0.2, 0.2, 1)
                                                                            : Qt.rgba(0.17, 0.17, 0.17, 1)
                        Rectangle {
                            width: 4
                            height: parent.height
                            color: lane.baseColor
                        }
                        Column {
                            anchors.left: parent.left
                            anchors.leftMargin: 10
                            anchors.right: parent.right
                            anchors.rightMargin: 4
                            anchors.verticalCenter: parent.verticalCenter
                            Label {
                                width: parent.width
                                text: lane.model.title
                                elide: Text.ElideRight
                                color: "#e0e0e0"
                                font.pointSize: 8
                            }
                            Label {
                                width: parent.width
                                text: (lane.isMaster ? qsTr("%1 · Master").arg(lane.model.layerType)
                                                    : (lane.model.lastSlide > lane.model.firstSlide
                                                       ? qsTr("%1 · slides %2–%3").arg(lane.model.layerType)
                                                         .arg(lane.model.firstSlide + 1).arg(lane.model.lastSlide + 1)
                                                       : qsTr("%1 · slide %2").arg(lane.model.layerType)
                                                         .arg(lane.model.firstSlide + 1)))
                                      + (lane.model.media && lane.model.media.enabled
                                         ? qsTr(" · in/out %1–%2 s").arg(lane.model.media.start.toFixed(1)).arg(lane.model.media.end.toFixed(1))
                                         : "")
                                elide: Text.ElideRight
                                color: "#8a8a8a"
                                font.pointSize: 7
                            }
                        }
                    }

                    Canvas {
                        id: laneCanvas
                        x: root.headerWidth
                        width: root.viewportWidth()
                        height: parent.height

                        property int revision: root.paintRevision
                        property int dragRevision: lane.dragged ? root.dragRevision : -1
                        onRevisionChanged: requestPaint()
                        onDragRevisionChanged: requestPaint()
                        onWidthChanged: requestPaint()

                        onPaint: {
                            var ctx = getContext("2d");
                            ctx.reset();
                            var off = root.hScroll;
                            var w = width;
                            var h = height;
                            var n = root.slideInfo.length;
                            if (n === 0 || root.slideStartX.length < n + 1)
                                return;
                            paintLane(ctx, off, w, h, n);
                            if (!lane.isMaster && lane.segments && lane.segments.length > 0)
                                paintHandles(ctx, off, h);
                            if (lane.dragged)
                                paintDrag(ctx, off, h);
                        }

                        // Small grips on the editable fade ends and at the end of the last hold.
                        function paintHandles(ctx, off, h) {
                            var segs = lane.segments;
                            ctx.fillStyle = "rgba(255,255,255,0.75)";
                            for (let i = 0; i < segs.length; ++i) {
                                let sg = segs[i];
                                if (sg.inRamp !== undefined) {
                                    ctx.fillRect(root.introX(sg.slide, sg.inRamp.startMs) - off - 1, lane.yOf(0) - 3, 3, 6);
                                    ctx.fillRect(root.introX(sg.slide, sg.inRamp.endMs) - off - 1, lane.yOf(1) - 3, 3, 6);
                                }
                                if (sg.outRamp !== undefined) {
                                    ctx.fillRect(root.outroX(sg.slide, sg.outRamp.startMs) - off - 1, lane.yOf(1) - 3, 3, 6);
                                    ctx.fillRect(root.outroX(sg.slide, sg.outRamp.endMs) - off - 1, lane.yOf(0) - 3, 3, 6);
                                }
                            }
                            if (lane.ownerSlide >= 0) {
                                let gx = root.slideStartX[segs[segs.length - 1].slide + 1] - off;
                                ctx.fillStyle = "rgba(255,255,255,0.45)";
                                ctx.fillRect(gx - 10, 6, 2, h - 16);
                                ctx.fillRect(gx - 6, 6, 2, h - 16);
                                let ox = root.slideStartX[lane.ownerSlide] - off;
                                ctx.fillRect(ox + 5, 4, 2, h / 2 - 6);
                                ctx.fillRect(ox + 9, 4, 2, h / 2 - 6);
                            }
                        }

                        // The edit being dragged, drawn over the lane until it is committed.
                        function paintDrag(ctx, off, h) {
                            var d = root.drag;
                            var hit = d.hit;
                            ctx.strokeStyle = "#ffffff";
                            ctx.fillStyle = "#ffffff";
                            ctx.lineWidth = 2;
                            ctx.font = "9px sans-serif";
                            if (hit.type === "ramp") {
                                let xs = (hit.phase === 0 ? root.introX(hit.slide, d.start) : root.outroX(hit.slide, d.start)) - off;
                                let xe = (hit.phase === 0 ? root.introX(hit.slide, d.end) : root.outroX(hit.slide, d.end)) - off;
                                let a0 = hit.phase === 0 ? 0 : 1;
                                ctx.beginPath();
                                ctx.moveTo(xs, lane.yOf(a0));
                                ctx.lineTo(xe, lane.yOf(1 - a0));
                                ctx.stroke();
                                ctx.fillStyle = "rgba(255,255,255,0.12)";
                                ctx.fillRect(xs, 0, Math.max(1, xe - xs), h);
                                ctx.fillStyle = "#ffffff";
                                ctx.fillText(root.msText(d.start) + " \u2013 " + root.msText(d.end), xe + 4, 10);
                            } else if (hit.type === "kf") {
                                let kx = (hit.outro ? root.outroX(hit.slide, d.t) : root.introX(hit.slide, d.t)) - off;
                                let ky = lane.yOf(d.a);
                                ctx.beginPath();
                                ctx.moveTo(kx, ky - 5);
                                ctx.lineTo(kx + 5, ky);
                                ctx.lineTo(kx, ky + 5);
                                ctx.lineTo(kx - 5, ky);
                                ctx.closePath();
                                ctx.fill();
                                ctx.fillText(root.msText(d.t) + ", " + Math.round(d.a * 100) + "%", kx + 7, 10);
                            } else if (hit.type === "span") {
                                let x0 = root.slideStartX[hit.owner] - off;
                                let x1 = root.slideStartX[d.last + 1] - off;
                                ctx.fillStyle = "rgba(255,255,255,0.15)";
                                ctx.fillRect(x0, 2, x1 - x0, h - 4);
                                ctx.strokeRect(x0, 2, x1 - x0, h - 4);
                                ctx.fillStyle = "#ffffff";
                                ctx.fillText(qsTr("up to slide %1").arg(d.last + 1), x1 + 4, 10);
                            } else if (hit.type === "owner") {
                                let ox0 = root.slideStartX[d.to] - off;
                                let ox1 = root.slideStartX[Math.max(d.to, hit.last) + 1] - off;
                                ctx.fillStyle = "rgba(255,255,255,0.15)";
                                ctx.fillRect(ox0, 2, ox1 - ox0, h - 4);
                                ctx.strokeRect(ox0, 2, ox1 - ox0, h - 4);
                                ctx.fillStyle = "#ffffff";
                                ctx.fillText(qsTr("owned by slide %1").arg(d.to + 1), ox0 + 4, 10);
                            }
                        }

                        function paintLane(ctx, off, w, h, n) {

                            // Background: alternating slides, holds slightly darker
                            for (let s = 0; s < n; ++s) {
                                let x0 = root.slideStartX[s] - off;
                                let x1 = root.slideStartX[s + 1] - off;
                                if (x1 < 0 || x0 > w)
                                    continue;
                                ctx.fillStyle = s % 2 === 0 ? "#1d1d1d" : "#222222";
                                ctx.fillRect(x0, 0, x1 - x0, h);
                                ctx.fillStyle = "rgba(0,0,0,0.25)";
                                ctx.fillRect(root.holdStartX(s) - off, 0, root.holdWidth(root.slideInfo[s].autoAdvanceMs, root.pxPerMs), h);
                                ctx.strokeStyle = "#333";
                                ctx.beginPath();
                                ctx.moveTo(x0 + 0.5, 0);
                                ctx.lineTo(x0 + 0.5, h);
                                ctx.stroke();
                            }
                            ctx.strokeStyle = "#2a2a2a";
                            ctx.beginPath();
                            ctx.moveTo(0, h - 0.5);
                            ctx.lineTo(w, h - 0.5);
                            ctx.stroke();

                            var top = 4;
                            var bottom = h - 9;
                            var bh = bottom - top;
                            function yOf(a) { return lane.yOf(a); }

                            if (lane.isMaster) {
                                // Master layers are shown over every slide (media visibility aside).
                                ctx.fillStyle = root.cssColor(lane.baseColor, 0.35);
                                ctx.fillRect(-off, top, root.slideStartX[n] + root.slideInfo[n - 1].outroMs * root.pxPerMs, bh);
                                return;
                            }

                            var segs = lane.segments;
                            if (!segs || segs.length === 0)
                                return;

                            // The visibility envelope over all segments as one polyline.
                            var pts = [];
                            var introRanges = [];
                            var outroRange = null;
                            for (let i = 0; i < segs.length; ++i) {
                                let seg = segs[i];
                                let sl = seg.slide;
                                let startIdx = pts.length;
                                let lastA = 1;
                                for (let p = 0; p < seg.intro.length; ++p) {
                                    pts.push({ x: root.introX(sl, seg.intro[p].t) - off, a: seg.intro[p].a });
                                    lastA = seg.intro[p].a;
                                }
                                introRanges.push({ from: startIdx, to: pts.length - 1, src: seg.inSource });
                                // Hold until the slide is left
                                pts.push({ x: root.slideStartX[sl + 1] - off, a: lastA });
                                if (seg.outro.length > 0) {
                                    let oStart = pts.length;
                                    for (let q = 0; q < seg.outro.length; ++q)
                                        pts.push({ x: root.outroX(sl, seg.outro[q].t) - off, a: seg.outro[q].a });
                                    outroRange = { from: oStart, to: pts.length - 1, src: seg.outSource };
                                }
                            }
                            if (pts.length < 2)
                                return;

                            // Fill under the envelope
                            ctx.fillStyle = root.cssColor(lane.baseColor, 0.55);
                            ctx.beginPath();
                            ctx.moveTo(pts[0].x, bottom);
                            for (let j = 0; j < pts.length; ++j)
                                ctx.lineTo(pts[j].x, yOf(pts[j].a));
                            ctx.lineTo(pts[pts.length - 1].x, bottom);
                            ctx.closePath();
                            ctx.fill();

                            // Envelope line, in the base colour
                            ctx.lineWidth = 1.5;
                            ctx.strokeStyle = root.cssColor(lane.baseColor, 1);
                            ctx.beginPath();
                            ctx.moveTo(pts[0].x, yOf(pts[0].a));
                            for (let m = 1; m < pts.length; ++m)
                                ctx.lineTo(pts[m].x, yOf(pts[m].a));
                            ctx.stroke();

                            // Fade-in / fade-out ramps coloured by what drives them
                            ctx.lineWidth = 2.5;
                            function strokeRange(r) {
                                if (!r || r.src === "carried" || r.to <= r.from)
                                    return;
                                ctx.strokeStyle = root.sourceColor(r.src, lane.baseColor);
                                var dashed = r.src === "slideFade" && ctx.setLineDash;
                                if (dashed)
                                    ctx.setLineDash([4, 3]);
                                ctx.beginPath();
                                ctx.moveTo(pts[r.from].x, yOf(pts[r.from].a));
                                for (let k = r.from + 1; k <= r.to; ++k)
                                    ctx.lineTo(pts[k].x, yOf(pts[k].a));
                                ctx.stroke();
                                if (dashed)
                                    ctx.setLineDash([]);
                            }
                            for (let r = 0; r < introRanges.length; ++r)
                                strokeRange(introRanges[r]);
                            strokeRange(outroRange);

                            // Effects as blocks along the bottom, keyframes as diamonds
                            ctx.font = "8px sans-serif";
                            for (let e = 0; e < segs.length; ++e) {
                                let sg = segs[e];
                                let leaves = sg.outro.length > 0;
                                for (let f = 0; f < sg.effects.length; ++f) {
                                    let eff = sg.effects[f];
                                    // Exits of a layer that continues do not play.
                                    if (eff.phase === 1 && !leaves)
                                        continue;
                                    let ex0 = eff.phase === 0 ? root.introX(sg.slide, eff.startMs) : root.outroX(sg.slide, eff.startMs);
                                    let ex1 = eff.phase === 0 ? root.introX(sg.slide, eff.endMs) : root.outroX(sg.slide, eff.endMs);
                                    ex0 -= off;
                                    ex1 -= off;
                                    if (ex1 < 0 || ex0 > w)
                                        continue;
                                    ctx.fillStyle = eff.move ? root.colorMove : root.colorEffects;
                                    ctx.fillRect(ex0, h - 7, Math.max(2, ex1 - ex0), 5);
                                    if (ex1 - ex0 > 36) {
                                        ctx.fillStyle = "#111";
                                        ctx.fillText(eff.name, ex0 + 2, h - 2.5);
                                    }
                                }
                                ctx.fillStyle = root.colorKeyframes;
                                for (let g = 0; g < sg.keyframes.length; ++g) {
                                    let kf = sg.keyframes[g];
                                    if (kf.outro && !leaves)
                                        continue;
                                    let kx = (kf.outro ? root.outroX(sg.slide, kf.t) : root.introX(sg.slide, kf.t)) - off;
                                    let ky = yOf(kf.a);
                                    ctx.beginPath();
                                    ctx.moveTo(kx, ky - 4);
                                    ctx.lineTo(kx + 4, ky);
                                    ctx.lineTo(kx, ky + 4);
                                    ctx.lineTo(kx - 4, ky);
                                    ctx.closePath();
                                    ctx.fill();
                                }
                            }
                        }

                        MouseArea {
                            id: laneMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            acceptedButtons: Qt.LeftButton | Qt.RightButton
                            // Keep the lanes from scrolling while an edit is dragged.
                            preventStealing: true

                            function describeAt(mx) {
                                var cx = mx + root.hScroll;
                                var title = lane.model.title;
                                if (lane.isMaster) {
                                    root.hoverText = qsTr("%1: master layer, shown over all slides").arg(title);
                                    return;
                                }
                                var segs = lane.segments;
                                var s = root.slideAtX(cx);
                                for (let i = 0; segs && i < segs.length; ++i) {
                                    let seg = segs[i];
                                    // The outro of the last slide reaches into the next slide's intro.
                                    let outroEnd = seg.outro.length > 0
                                            ? root.outroX(seg.slide, seg.outro[seg.outro.length - 1].t) : -1;
                                    if (seg.slide === s || (cx >= root.slideStartX[seg.slide + 1] && cx <= outroEnd)) {
                                        let text = qsTr("%1 – slide %2: ").arg(title).arg(seg.slide + 1);
                                        text += seg.inSource === "carried" ? qsTr("already visible")
                                                                          : qsTr("fades in by %1").arg(root.sourceText(seg.inSource));
                                        if (seg.outro.length > 0)
                                            text += qsTr(", fades out by %1").arg(root.sourceText(seg.outSource));
                                        else
                                            text += qsTr(", stays visible into slide %1").arg(seg.slide + 2);
                                        if (seg.effects.length > 0)
                                            text += qsTr(" · %n effect(s)", "", seg.effects.length);
                                        if (seg.keyframes.length > 0)
                                            text += qsTr(" · %n keyframe(s)", "", seg.keyframes.length);
                                        root.hoverText = text;
                                        return;
                                    }
                                }
                                root.hoverText = title;
                            }

                            onPressed: (mouse) => {
                                var hit = lane.hitTest(mouse.x, mouse.y);
                                if (mouse.button === Qt.RightButton) {
                                    if (hit && hit.type === "ramp") {
                                        rampMenu.target = hit;
                                        rampMenu.popup();
                                    } else {
                                        lane.openMenu();
                                    }
                                    return;
                                }
                                if (!hit)
                                    return;
                                var cx = mouse.x + root.hScroll;
                                root.drag = {
                                    lane: lane.index, hit: hit,
                                    start: hit.startMs, end: hit.endMs, t: hit.t, a: hit.a, last: hit.last, to: hit.to,
                                    pressMs: hit.type === "ramp" ? root.timeAtX(hit.slide, hit.phase, cx) : 0
                                };
                                root.dragRevision++;
                            }
                            onReleased: (mouse) => {
                                if (lane.dragged)
                                    root.commitDrag();
                            }
                            onCanceled: {
                                root.drag = null;
                                root.dragRevision++;
                            }
                            onDoubleClicked: (mouse) => {
                                if (lane.hitTest(mouse.x, mouse.y))
                                    return;
                                var s = root.slideAtX(mouse.x + root.hScroll);
                                root.openSlideTimeline(s >= 0 ? s : lane.ownerSlide);
                            }
                            onPositionChanged: (mouse) => {
                                var cx = mouse.x + root.hScroll;
                                if (lane.dragged) {
                                    let d = root.drag;
                                    let h = d.hit;
                                    if (h.type === "ramp") {
                                        let t = root.timeAtX(h.slide, h.phase, cx);
                                        if (h.part === "start") {
                                            d.start = Math.min(t, d.end - 10);
                                        } else if (h.part === "end") {
                                            d.end = Math.max(t, d.start + 10);
                                        } else {
                                            let len = h.endMs - h.startMs;
                                            d.start = Math.max(0, h.startMs + t - d.pressMs);
                                            d.end = d.start + len;
                                        }
                                        root.hoverText = qsTr("%1: %2 \u2013 %3").arg(h.phase === 0 ? qsTr("Fade-in") : qsTr("Fade-out"))
                                            .arg(root.msText(d.start)).arg(root.msText(d.end));
                                    } else if (h.type === "kf") {
                                        d.t = root.timeAtX(h.slide, h.outro ? 1 : 0, cx);
                                        d.a = lane.alphaAt(mouse.y);
                                        root.hoverText = qsTr("Keyframe: %1, %2%").arg(root.msText(d.t)).arg(Math.round(d.a * 100));
                                    } else if (h.type === "span") {
                                        let n = root.slideInfo.length;
                                        let s = root.slideAtX(cx);
                                        if (s < 0)
                                            s = cx >= root.slideStartX[n] ? n - 1 : h.owner;
                                        d.last = Math.max(h.owner, Math.min(n - 1, s));
                                        root.hoverText = qsTr("Visible in slides %1\u2013%2").arg(h.owner + 1).arg(d.last + 1);
                                    } else if (h.type === "owner") {
                                        let on = root.slideInfo.length;
                                        let os = root.slideAtX(cx);
                                        if (os < 0)
                                            os = cx >= root.slideStartX[on] ? on - 1 : 0;
                                        d.to = os;
                                        root.hoverText = os === h.owner ? qsTr("Owned by slide %1").arg(os + 1)
                                                : qsTr("Give the layer to slide %1, visible up to slide %2").arg(os + 1).arg(Math.max(os, h.last) + 1);
                                    }
                                    root.dragRevision++;
                                    return;
                                }
                                var hit = lane.hitTest(mouse.x, mouse.y);
                                if (hit) {
                                    cursorShape = hit.type === "kf" ? Qt.SizeAllCursor
                                                : (hit.type === "ramp" && hit.part === "move") ? Qt.OpenHandCursor
                                                : Qt.SizeHorCursor;
                                    root.hoverText = lane.hitText(hit);
                                } else {
                                    cursorShape = Qt.ArrowCursor;
                                    describeAt(mouse.x);
                                }
                            }
                            onExited: root.hoverText = ""
                            onWheel: (wheel) => { wheel.accepted = root.handleWheel(wheel, wheel.x); }
                        }
                    }
                }
            }

            // Scrub marker over the lanes
            Rectangle {
                visible: root.scrubX >= 0 && x >= root.headerWidth && x <= root.headerWidth + root.viewportWidth()
                x: root.headerWidth + root.scrubX - root.hScroll
                y: root.rulerHeight - 12
                width: 1
                height: body.height - hbar.height - y
                color: root.colorScrub
                opacity: 0.8
                z: 5
            }

            // Playhead over ruler and lanes
            Rectangle {
                visible: root.playheadX >= 0 && x >= root.headerWidth && x <= root.headerWidth + root.viewportWidth()
                x: root.headerWidth + root.playheadX - root.hScroll
                y: 0
                width: 2
                height: body.height - hbar.height
                color: root.colorPlayhead
                z: 5
            }

            ScrollBar {
                id: hbar
                x: root.headerWidth
                anchors.bottom: parent.bottom
                width: root.viewportWidth()
                orientation: Qt.Horizontal
                policy: ScrollBar.AlwaysOn
                size: root.totalWidth > 0 ? Math.min(1, root.viewportWidth() / root.totalWidth) : 1
                // Set from hScroll (onHScrollChanged) so dragging does not break a binding.
                onPositionChanged: {
                    if (pressed)
                        root.hScroll = position * root.totalWidth;
                }
            }

        }

        // -------------------------------------------------------------------
        // Status line
        // -------------------------------------------------------------------
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 22
            color: Qt.rgba(0.09, 0.09, 0.09, 1)
            Label {
                anchors.fill: parent
                anchors.leftMargin: 8
                verticalAlignment: Text.AlignVCenter
                elide: Text.ElideRight
                text: root.hoverText !== "" ? root.hoverText
                                            : qsTr("Double-click a slide header to trigger it or an empty spot in a lane to open its timeline.")
                color: "#aaa"
                font.pointSize: 8
            }
        }
    }
}
