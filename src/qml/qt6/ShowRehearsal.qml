/*
 * SPDX-FileCopyrightText: 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

import "Components/WindowHelpers.js" as WindowHelpers

Window {
    id: root

    required property var timeline
    property var timing: null
    title: qsTr("Show rehearsal")
    width: 970
    height: 610
    minimumWidth: 790
    minimumHeight: 480
    color: "#1d2024"
    flags: Qt.Window | Qt.WindowTitleHint | Qt.WindowCloseButtonHint | Qt.WindowMinMaxButtonsHint

    property var result: ({})
    property var plan: []
    readonly property bool available: plan.length > 0
    readonly property var cue: available ? plan[result.current] : null
    readonly property real now: result.now ?? 0
    readonly property var light: result.lights ?? ({})
    readonly property color accent: "#79d7ce"
    readonly property color muted: "#bac3ce"

    function stamp(ms) {
        const t = Math.max(0, Math.round(ms));
        const minutes = Math.floor(t / 60000);
        const pad = n => String(n).padStart(2, "0");
        return (minutes >= 60 ? Math.floor(minutes / 60) + ":" : "") + pad(minutes % 60)
                + ":" + pad(Math.floor(t / 1000) % 60) + "." + String(t % 1000).padStart(3, "0");
    }

    function seek(ms, rebuild = false) {
        const next = timeline.rehearsalState(Math.round(ms), manual.value * 1000, click.value * 1000, hidden.checked);
        const keepScroll = result.current === next.current && !rebuild;
        const scroll = rows.contentY;
        result = next;
        if (rebuild)
            plan = next.plan ?? [];
        if (keepScroll)
            rows.contentY = Math.max(0, Math.min(scroll, rows.contentHeight - rows.height));
        slides.currentIndex = next.current ?? -1;
        when.text = stamp(now);
        lights.requestPaint();
    }

    function enterTime() {
        const parts = when.text.trim().split(":");
        let seconds = 0;
        for (const part of parts) {
            if (parts.length > 3 || !/^\d+(\.\d+)?$/.test(part)) {
                when.text = stamp(now);
                return;
            }
            seconds = seconds * 60 + Number(part);
        }
        seek(Math.min(result.duration ?? 0, seconds * 1000));
    }

    function showFor(slide, localMs, holdFraction) {
        if (timing) {
            manual.value = timing.manualHoldSeconds;
            click.value = timing.clickWaitSeconds;
        }
        seek(0, true);
        const selected = plan.find(item => item.slide === slide);
        if (selected) {
            const delay = selected.steps.filter(t => t < localMs).length * click.value * 1000;
            seek(holdFraction >= 0 ? selected.holdStart + holdFraction * (selected.end - selected.holdStart)
                                   : selected.start + localMs + delay);
        }
        WindowHelpers.showWindow(root);
    }

    function changeTiming() {
        if (timing) {
            timing.manualHoldSeconds = manual.value;
            timing.clickWaitSeconds = click.value;
        }
        if (!cue)
            return;
        const slide = cue.slide;
        const offset = now - cue.start;
        seek(now, true);
        const updated = plan.find(item => item.slide === slide);
        if (updated)
            seek(Math.min(updated.end - 1, updated.start + offset));
    }

    function animation(layer) {
        const parts = [];
        const vector = v => v.map(n => n.toFixed(1)).join(", ");
        if (!layer.inSpan)
            return qsTr("Hidden");
        if (layer.exiting)
            parts.push(qsTr("Exit"));
        if (layer.keyframes)
            parts.push(qsTr("Keyframes"));
        parts.push(...layer.effects);
        if (layer.scale !== undefined)
            parts.push(qsTr("Scale %1%").arg(Math.round(layer.scale * 100)));
        if (layer.spin !== undefined)
            parts.push(qsTr("Spin %1°").arg(layer.spin.toFixed(1)));
        if (layer.mask !== undefined)
            parts.push((layer.maskInverted ? qsTr("Conceal %1%") : qsTr("Reveal %1%")).arg(Math.round(layer.mask * 100)));
        if (layer.particles !== undefined)
            parts.push(qsTr("Assembled %1%").arg(Math.round(layer.particles * 100)));
        if (layer.move)
            parts.push(qsTr("Offset %1").arg(vector(layer.move)));
        if (layer.angles) {
            parts.push(qsTr("Az / El / Roll %1°").arg(vector(layer.angles)));
            parts.push(qsTr("H %1%2 / V %3 cm / Distance %4 cm").arg(layer.plane[0].toFixed(1))
                       .arg(layer.circular ? "°" : " cm").arg(layer.plane[1].toFixed(1)).arg(layer.plane[2].toFixed(1)));
        }
        if (layer.rotation)
            parts.push(qsTr("Rotation %1°").arg(vector(layer.rotation)));
        if (layer.translation)
            parts.push(qsTr("Translation %1").arg(vector(layer.translation)));
        return parts.length ? parts.join("  ·  ") : "—";
    }

    Connections {
        target: root.timeline
        function onSlidesChanged() {
            if (root.visible)
                root.seek(root.now, true);
        }
    }

    component Caption: Label {
        color: root.muted
        font.pixelSize: 12
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 16
        spacing: 9

        RowLayout {
            spacing: 14
            Label {
                text: qsTr("Show rehearsal")
                color: "white"
                font.pixelSize: 20
                font.bold: true
            }
            Caption {
                Layout.fillWidth: true
                color: root.accent
                text: qsTr("Local preview only. Playback and outputs stay unchanged.")
                wrapMode: Text.Wrap
            }
            Button {
                text: qsTr("Refresh")
                onClicked: root.seek(root.now, true)
            }
        }

        RowLayout {
            Layout.fillWidth: true
            enabled: root.available
            spacing: 6
            Caption { text: qsTr("Show time") }
            TextField {
                id: when
                objectName: "rehearsalTime"
                Layout.preferredWidth: 126
                horizontalAlignment: TextInput.AlignHCenter
                selectByMouse: true
                onEditingFinished: root.enterTime()
                ToolTip.visible: hovered
                ToolTip.text: qsTr("Enter seconds or hh:mm:ss.sss")
            }
            Caption { text: "/ " + root.stamp(root.result.duration ?? 0) }
            Button {
                text: "−1 s"
                onClicked: root.seek(root.now - 1000)
            }
            Button {
                text: "+1 s"
                onClicked: root.seek(root.now + 1000)
            }
            ComboBox {
                id: slides
                objectName: "rehearsalSlides"
                Layout.fillWidth: true
                Layout.minimumWidth: 130
                model: root.plan
                textRole: "label"
                onActivated: index => root.seek(root.plan[index].start)
            }
        }
        Slider {
            id: scrubber
            objectName: "rehearsalScrubber"
            Layout.fillWidth: true
            enabled: root.available
            from: 0
            to: Math.max(1, root.result.duration ?? 0)
            value: root.now
            onMoved: root.seek(value)
            background: Rectangle {
                x: scrubber.leftPadding
                y: scrubber.topPadding + (scrubber.availableHeight - height) / 2
                width: scrubber.availableWidth
                height: 7
                radius: 3
                color: "#505b66"
                Rectangle {
                    width: parent.width * scrubber.visualPosition
                    height: parent.height
                    color: root.accent
                    radius: 3
                }
                Repeater {
                    model: root.plan
                    delegate: Rectangle {
                        required property var modelData
                        x: scrubber.availableWidth * modelData.start / scrubber.to
                        width: 1
                        height: 13
                        y: -3
                        color: "#e1e7eb"
                    }
                }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            Caption {
                Layout.fillWidth: true
                color: root.accent
                font.bold: true
                text: {
                    if (!root.cue)
                        return qsTr("No slides to rehearse");
                    const state = root.result.finalExit ? qsTr("Final exit")
                        : root.result.waiting ? qsTr("Waiting for click %1").arg(root.result.waiting)
                        : root.now >= root.cue.holdStart ? qsTr("Hold") : qsTr("Intro");
                    return qsTr("Slide %1  +%2  ·  %3").arg(root.cue.slide + 1)
                        .arg(root.stamp(root.now - root.cue.start)).arg(state);
                }
            }
            Caption { text: qsTr("Manual hold (s)") }
            SpinBox {
                id: manual
                editable: true
                from: 0
                to: 86400
                value: 5
                onValueModified: root.changeTiming()
            }
            Caption { text: qsTr("Click wait (s)") }
            SpinBox {
                id: click
                editable: true
                from: 0
                to: 86400
                value: 0
                onValueModified: root.changeTiming()
            }
            CheckBox {
                id: hidden
                palette.windowText: root.muted
                text: qsTr("All layers")
                onToggled: root.seek(root.now)
            }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 30
            color: "#353b43"
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 10
                spacing: 12
                Caption { Layout.preferredWidth: 192; text: qsTr("Layer") }
                Caption { Layout.preferredWidth: 120; text: qsTr("Visibility") }
                Caption { Layout.preferredWidth: 132; text: qsTr("Media position") }
                Caption { Layout.fillWidth: true; text: qsTr("Animation and placement") }
            }
        }
        ListView {
            id: rows
            objectName: "rehearsalLayers"
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: 60
            clip: true
            model: root.result.layers ?? []
            ScrollBar.vertical: ScrollBar {}
            Caption {
                anchors.centerIn: parent
                visible: !rows.count
                text: root.available ? qsTr("No layers in this cue") : qsTr("Add a slide or unskip one to begin.")
            }
            delegate: Rectangle {
                id: row
                required property int index
                required property var modelData
                width: rows.width
                height: Math.max(51, details.implicitHeight + 12)
                color: index % 2 === 0 ? "#272c32" : "#22272d"
                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 10
                    anchors.rightMargin: 18
                    spacing: 12
                    ColumnLayout {
                        Layout.preferredWidth: 192
                        Layout.maximumWidth: 192
                        spacing: 2
                        Label {
                            Layout.fillWidth: true
                            elide: Text.ElideRight
                            color: "white"
                            textFormat: Text.PlainText
                            text: row.modelData.title
                        }
                        Caption {
                            text: (row.modelData.owner < 0 ? qsTr("Master") : qsTr("Slide %1").arg(row.modelData.owner + 1))
                                  + "  ·  " + row.modelData.type
                        }
                    }
                    RowLayout {
                        Layout.preferredWidth: 120
                        Rectangle {
                            width: 68
                            height: 6
                            radius: 3
                            color: "#505b66"
                            Rectangle {
                                width: parent.width * row.modelData.visibility
                                height: parent.height
                                radius: 3
                                color: row.modelData.exiting ? "#ffc278" : root.accent
                            }
                        }
                        Caption {
                            color: "white"
                            text: Math.round(100 * row.modelData.visibility) + "%"
                        }
                    }
                    ColumnLayout {
                        Layout.preferredWidth: 132
                        spacing: 2
                        Caption {
                            color: "white"
                            text: row.modelData.position !== undefined ? root.stamp(row.modelData.position * 1000) : "—"
                        }
                        Caption {
                            visible: row.modelData.playing !== undefined
                            text: !row.modelData.playing ? qsTr("Paused") : row.modelData.elapsedOnly
                                  ? qsTr("Estimated · no length") : qsTr("Playing")
                        }
                    }
                    Caption {
                        id: details
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        text: root.animation(row.modelData)
                    }
                }
            }
        }
        Caption {
            Layout.fillWidth: true
            visible: !!root.result.player
            textFormat: Text.PlainText
            text: {
                const p = root.result.player;
                if (!p)
                    return "";
                return qsTr("Main player  ·  %1  ·  %2  ·  %3×").arg(p.playing ? qsTr("Playing") : qsTr("Paused"))
                    .arg(p.known ? root.stamp(p.position * 1000) : qsTr("Unknown section offset")).arg(p.speed)
                    + (p.source ? "  ·  " + p.source : "") + (p.section ? "  ·  " + p.section : "");
            }
        }
        Caption {
            Layout.fillWidth: true
            color: "white"
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            text: {
                const scenes = root.result.scenes ?? [];
                if (!scenes.length)
                    return root.result.lightingCues ? qsTr("C-Lux  ·  No active scenes") : qsTr("C-Lux  ·  No scene cues yet");
                const lit = root.light.lit ?? [];
                return qsTr("C-Lux  ·  %1").arg(scenes.join(", "))
                    + (lit.length ? qsTr("    Lit patterns  ·  %1").arg(lit.join(", ")) : "");
            }
        }
        Canvas {
            id: lights
            Layout.fillWidth: true
            Layout.preferredHeight: 18
            visible: !!root.light.frame
            onWidthChanged: requestPaint()
            onPaint: {
                const ctx = getContext("2d");
                ctx.clearRect(0, 0, width, height);
                const frame = root.light.frame ?? [];
                const w = width * 3 / frame.length;
                for (let i = 0; i < frame.length; i += 3) {
                    ctx.fillStyle = Qt.rgba(frame[i] / 255, frame[i + 1] / 255, frame[i + 2] / 255, 1);
                    ctx.fillRect(Math.floor(w * i / 3), 0, Math.ceil(w), height);
                }
            }
        }
        Caption {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
            text: {
                const notes = [];
                if (root.result.scenes?.length && !root.light.frame)
                    notes.push(qsTr("No local light data. Scene names only."));
                if (root.light.missing?.length)
                    notes.push(qsTr("Missing from cache · %1").arg(root.light.missing.join(", ")));
                if (root.light.unsupported?.length)
                    notes.push(qsTr("Unsupported patterns · %1").arg(root.light.unsupported.join(", ")));
                if (root.result.unmodelled)
                    notes.push(qsTr("%n other cue(s) omitted.", "", root.result.unmodelled));
                return notes.join("  ");
            }
            visible: text !== ""
            color: "#ffc278"
        }
        Caption {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: qsTr("Assumes forward playback, timed holds as saved and a final fade. Manual waits are estimates. Skipped slides are omitted.")
        }
    }
}
