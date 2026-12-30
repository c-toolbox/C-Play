/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

import org.kde.kirigami as Kirigami

// Effect gallery tile with a looping preview of the effect while shown.
AbstractButton {
    id: root

    property int preset: 0
    property string name: ""
    property bool intro: true
    property color accentColor: Kirigami.Theme.highlightColor
    // Effect progress 0..1 used by the preview drawing.
    property real progress: 1.0

    signal chosen()

    implicitWidth: Kirigami.Units.gridUnit * 5
    implicitHeight: Kirigami.Units.gridUnit * 5
    hoverEnabled: true
    onClicked: chosen()

    ToolTip.visible: hovered
    ToolTip.delay: 600
    ToolTip.text: name

    onProgressChanged: preview.requestPaint()

    SequentialAnimation {
        id: previewAnim
        running: root.visible
        loops: Animation.Infinite
        onStopped: root.progress = 1.0
        NumberAnimation { target: root; property: "progress"; from: 0; to: 1; duration: 900; easing.type: Easing.OutCubic }
        PauseAnimation { duration: 500 }
    }

    background: Rectangle {
        radius: Kirigami.Units.smallSpacing
        color: root.hovered ? Qt.rgba(root.accentColor.r, root.accentColor.g, root.accentColor.b, 0.15)
                            : Kirigami.Theme.alternateBackgroundColor
        border.color: root.hovered || root.checked ? root.accentColor : Qt.rgba(0.5, 0.5, 0.5, 0.3)
        border.width: root.checked ? 2 : 1
    }

    contentItem: ColumnLayout {
        spacing: 2

        Canvas {
            id: preview
            Layout.fillWidth: true
            Layout.fillHeight: true

            function hash(i, j) {
                var s = Math.sin(i * 12.9898 + j * 78.233) * 43758.5453;
                return s - Math.floor(s);
            }

            onPaint: {
                var ctx = getContext("2d");
                ctx.reset();
                var w = width, h = height;
                var bw = w * 0.6, bh = h * 0.6;
                var bx = (w - bw) / 2, by = (h - bh) / 2;
                // Visible amount: entrances reveal, exits hide.
                var v = root.intro ? root.progress : 1.0 - root.progress;
                var alpha = 1.0;
                var dx = 0, dy = 0, s = 1.0, rot = 0;

                ctx.save();
                switch (root.preset) {
                case 0: alpha = v > 0.5 ? 1 : 0; break;
                case 1: alpha = v; break;
                case 2: dx = -(1 - v) * w; break;
                case 3: dy = (1 - v) * h * 0.3; alpha = v; break;
                case 4: s = Math.max(0.01, v); alpha = v; break;
                case 5: rot = (1 - v) * 2 * Math.PI; alpha = v; break;
                case 6:
                    ctx.beginPath(); ctx.rect(bx, by, bw * v, bh); ctx.clip(); break;
                case 7:
                    ctx.beginPath(); ctx.arc(w / 2, h / 2, v * Math.sqrt(bw * bw + bh * bh) / 2, 0, 2 * Math.PI); ctx.clip(); break;
                case 8:
                    ctx.beginPath(); ctx.moveTo(w / 2, h / 2);
                    ctx.arc(w / 2, h / 2, Math.max(w, h), -Math.PI / 2, -Math.PI / 2 + v * 2 * Math.PI); ctx.closePath(); ctx.clip(); break;
                case 10:
                    s = 0.6; dx = (root.progress - 0.5) * w * 0.5; dy = -(root.progress - 0.5) * h * 0.35; break;
                case 12: // Spherical wipe
                case 15: // Wave wipe
                    ctx.beginPath();
                    ctx.moveTo(bx, by);
                    for (let k = 0; k <= 32; ++k) {
                        let t = k / 32;
                        let bend = root.preset === 12 ? Math.sin(Math.PI * t) : Math.sin(4 * Math.PI * t);
                        ctx.lineTo(bx + bw * (v + bend * v * (1 - v) * 0.55), by + bh * t);
                    }
                    ctx.lineTo(bx, by + bh);
                    ctx.closePath(); ctx.clip(); break;
                case 13:
                    rot = (1 - v) * Math.PI / 2; alpha = v; break;
                case 14:
                case 16:
                    ctx.beginPath();
                    ctx.arc(root.preset === 14 ? w / 2 : bx + bw / 4, h / 2,
                            v * Math.sqrt(bw * bw + bh * bh) * (root.preset === 14 ? 0.5 : 0.75), 0, 2 * Math.PI);
                    ctx.clip(); break;
                case 18:
                    ctx.beginPath();
                    for (let k = 0; k <= 72; ++k) {
                        let a = Math.PI * k / 36;
                        let r = v + 0.6 * v * (1 - v) * Math.sin(3 * a + 10 * v);
                        ctx.lineTo(w / 2 + r * bw * 0.72 * Math.cos(a), h / 2 + r * bh * 0.72 * Math.sin(a));
                    }
                    ctx.closePath(); ctx.clip(); break;
                default: break;
                }

                ctx.globalAlpha = Math.max(0, Math.min(1, alpha));
                ctx.translate(w / 2 + dx, h / 2 + dy);
                ctx.rotate(rot);
                ctx.scale(s, s);

                if (root.preset === 11) {
                    // Particles scatter out from the centre, each on its own schedule.
                    let pc = 8, pr = 6;
                    let pw = bw / pc, ph = bh / pr;
                    ctx.fillStyle = root.accentColor;
                    for (let pi = 0; pi < pc; pi++) {
                        for (let pj = 0; pj < pr; pj++) {
                            let t = Math.max(0, Math.min(1, (v - hash(pi, pj) * 0.5) / 0.5));
                            let sc = 1 - t;
                            if (t <= 0)
                                continue;
                            let cx = -bw / 2 + (pi + 0.5) * pw, cy = -bh / 2 + (pj + 0.5) * ph;
                            let ang = hash(pj, pi) * 2 * Math.PI;
                            let dist = sc * w * (0.3 + 0.4 * hash(pi + 7, pj + 3));
                            ctx.save();
                            ctx.globalAlpha = Math.min(1, t * 3);
                            ctx.translate(cx + (cx * 0.5 + Math.cos(ang) * w * 0.1) * sc * 4 * dist / w,
                                          cy + (cy * 0.5 + Math.sin(ang) * h * 0.1) * sc * 4 * dist / w);
                            ctx.rotate(sc * (hash(pi + 3, pj) - 0.5) * 6);
                            let ps = 1 + sc * (hash(pi, pj + 5) - 0.4);
                            ctx.fillRect(-pw * ps / 2, -ph * ps / 2, pw * ps + 0.5, ph * ps + 0.5);
                            ctx.restore();
                        }
                    }
                } else if (root.preset === 9 || root.preset === 17) {
                    let cols = root.preset === 9 ? 8 : 20, rows = root.preset === 9 ? 6 : 15;
                    for (let i = 0; i < cols; i++) {
                        for (let j = 0; j < rows; j++) {
                            if (hash(i, j) < v) {
                                ctx.fillStyle = root.accentColor;
                                ctx.fillRect(-bw / 2 + i * bw / cols, -bh / 2 + j * bh / rows, bw / cols + 0.5, bh / rows + 0.5);
                            }
                        }
                    }
                } else {
                    let grad = ctx.createLinearGradient(-bw / 2, -bh / 2, bw / 2, bh / 2);
                    grad.addColorStop(0, root.accentColor);
                    grad.addColorStop(1, Qt.darker(root.accentColor, 1.8));
                    ctx.fillStyle = grad;
                    ctx.fillRect(-bw / 2, -bh / 2, bw, bh);
                }
                ctx.restore();
            }
        }

        Label {
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.WordWrap
            maximumLineCount: 2
            elide: Text.ElideRight
            font.pointSize: 8
            text: root.name
        }
    }
}
