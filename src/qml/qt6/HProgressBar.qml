/*
 * SPDX-FileCopyrightText: 2020 George Florea Bănuș <georgefb899@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

import QtQml.Models
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Shapes

import org.kde.kirigami as Kirigami
import org.ctoolbox.cplay

Slider {
    id: root

    property alias sectionIndicator: sectionIndicator
    property alias sectionStart: sectionIndicator.startPosition
    property alias sectionEnd: sectionIndicator.endPosition
    property bool seekStarted: false
    // Seek preview: a picture of previewFile where the mouse hovers (see SeekPreviewImageProvider).
    property bool previewEnabled: UserInterfaceSettings.showSeekPreview
    property string previewFile: ""
    // Width of the picture, device-independent pixels.
    property int previewWidth: Kirigami.Units.gridUnit * 14
    readonly property bool previewActive: previewEnabled && previewFile !== "" && to > from
    // Width / height of the pictures of previewFile, known once one is loaded.
    property real previewAspect: 16 / 9
    // Two images take turns: the front one is shown while the back one loads the next picture,
    // so the box keeps the last picture instead of going blank.
    property bool previewFrontIsA: true
    readonly property Image previewFront: previewFrontIsA ? previewA : previewB
    readonly property Image previewBack: previewFrontIsA ? previewB : previewA
    readonly property bool previewLoading: previewDelay.running || previewBack.status === Image.Loading
    // Loading for a while (not a cached picture): the box dims its picture and shows it is busy.
    property bool previewSlow: false
    // The wanted picture could not be made (not a video ffmpeg can read, or no ffmpeg).
    readonly property bool previewMissing: !previewLoading && previewBack.status === Image.Error
                                           && String(previewBack.source) === String(previewDelay.wanted)
    // Shows a "Fade to here" button under the time; a click asks for fadeToRequested(time).
    property bool fadeToEnabled: false
    // Shown on the button while the fade runs (a click still fades to the new time).
    property bool fadeToActive: false

    signal fadeToRequested(real time)

    // Asks for the picture at time, rounded to a pixel of the bar (at least a quarter second), so
    // the same spot gives the same picture from the cache.
    function requestPreview(time) {
        if (!previewActive)
            return;
        const step = Math.max(0.25, (to - from) / Math.max(1, width));
        const seconds = Math.min(Math.max(from, Math.round(time / step) * step), Math.max(from, to - 0.1));
        const pixels = Math.round(previewWidth * Screen.devicePixelRatio);
        previewDelay.wanted = "image://seekpreview/" + pixels + "/" + seconds.toFixed(3) + "/" + encodeURIComponent(previewFile);
        loadNextPreview();
    }

    // Throttled rather than debounced, so the picture follows the mouse while it moves; one
    // picture loads at a time, and the newest wanted one comes next.
    function loadNextPreview() {
        if (previewDelay.running || previewBack.status === Image.Loading || String(previewDelay.wanted) === String(previewFront.source))
            return;
        previewDelay.start();
    }

    function previewStatusChanged(image) {
        if (image !== previewBack)
            return;
        if (image.status === Image.Ready) {
            if (image.implicitWidth > 0 && image.implicitHeight > 0)
                previewAspect = image.implicitWidth / image.implicitHeight;
            previewFrontIsA = !previewFrontIsA;
        }
        if (image.status === Image.Ready || image.status === Image.Error)
            loadNextPreview();
    }

    // Shows where the bar is dragged to, also when the mouse leaves the bar while dragging.
    function followPosition(time, x) {
        progressBarToolTip.time = time;
        progressBarToolTip.x = x - (progressBarToolTip.width * 0.5);
        requestPreview(time);
    }

    onMoved: followPosition(value, visualPosition * progressBarBackground.width)
    onPreviewLoadingChanged: {
        previewSlow = false;
        if (previewLoading)
            previewSlowTimer.restart();
        else
            previewSlowTimer.stop();
    }
    onPreviewFileChanged: {
        previewDelay.stop();
        previewDelay.wanted = "";
        previewA.source = "";
        previewB.source = "";
    }

    from: 0
    implicitHeight: 25
    implicitWidth: 200
    leftPadding: 0
    rightPadding: 0
    to: 0

    background: Rectangle {
        id: progressBarBackground

        color: Kirigami.Theme.alternateBackgroundColor

        Rectangle {
            id: sectionIndicator

            property double endPosition: -1
            property double startPosition: -1

            color: Qt.hsla(0, 0, 0, 0.4)
            height: parent.height
            visible: startPosition !== -1
            width: endPosition === -1 ? 1 : ((endPosition - root.from) / (root.to - root.from) * progressBarBackground.width) - x
            x: (startPosition - root.from) / (root.to - root.from) * progressBarBackground.width
            z: 110
        }
        Rectangle {
            color: Kirigami.Theme.highlightColor
            height: parent.height
            width: root.visualPosition * parent.width
        }
        Popup {
            id: progressBarToolTip

            property real time: 0

            // Stays while the mouse is over the bar (or drags it), whether a picture is ready or
            // not, and while it is over the box itself: moving from the bar into the box keeps the
            // time, for the "Fade to here" button. It goes a moment after the mouse left both.
            // No gap to the bar and no padding outside the hover area: the mouse is over the bar
            // or the box all the way to the button (the space around the box is inside it).
            closePolicy: Popup.NoAutoClose
            focus: false
            modal: false
            padding: 0
            visible: progressBarMouseArea.containsMouse || root.pressed || previewHover.hovered || previewLinger.running
            // Above the bar when it has a picture box, below it with only the time.
            y: root.previewActive ? -height : root.height

            contentItem: Item {
                implicitHeight: previewColumn.implicitHeight + 2 * Kirigami.Units.smallSpacing
                implicitWidth: previewColumn.implicitWidth + 2 * Kirigami.Units.smallSpacing

                HoverHandler {
                    id: previewHover

                    onHoveredChanged: {
                        if (hovered)
                            previewLinger.stop();
                        else
                            previewLinger.restart();
                    }
                }

                ColumnLayout {
                    id: previewColumn

                    anchors.centerIn: parent
                    spacing: Kirigami.Units.smallSpacing

                    Rectangle {
                        id: previewBox

                        Layout.alignment: Qt.AlignHCenter
                        Layout.preferredHeight: Math.round(root.previewWidth / root.previewAspect)
                        Layout.preferredWidth: root.previewWidth
                        color: "black"
                        visible: root.previewActive

                        Image {
                            id: previewA

                            anchors.fill: parent
                            asynchronous: true
                            fillMode: Image.PreserveAspectFit
                            // The last picture, dimmed while the next one loads.
                            opacity: root.previewSlow ? 0.5 : 1
                            visible: root.previewFrontIsA && status === Image.Ready

                            onStatusChanged: root.previewStatusChanged(previewA)
                        }
                        Image {
                            id: previewB

                            anchors.fill: parent
                            asynchronous: true
                            fillMode: Image.PreserveAspectFit
                            opacity: root.previewSlow ? 0.5 : 1
                            visible: !root.previewFrontIsA && status === Image.Ready

                            onStatusChanged: root.previewStatusChanged(previewB)
                        }
                        BusyIndicator {
                            anchors.centerIn: parent
                            height: Kirigami.Units.iconSizes.medium
                            running: visible
                            visible: root.previewSlow
                            width: height
                        }
                        Label {
                            anchors.centerIn: parent
                            color: "white"
                            text: qsTr("No preview")
                            visible: root.previewMissing && root.previewFront.status !== Image.Ready
                        }
                    }
                    Label {
                        Layout.alignment: Qt.AlignHCenter
                        text: app.formatTime(progressBarToolTip.time)
                    }
                    Button {
                        Layout.alignment: Qt.AlignHCenter
                        focusPolicy: Qt.NoFocus
                        icon.name: "edit-opacity"
                        text: root.fadeToActive ? qsTr("Fading…") : qsTr("Fade to here")
                        visible: root.fadeToEnabled

                        onClicked: root.fadeToRequested(progressBarToolTip.time)

                        ToolTip.delay: Kirigami.Units.toolTipDelay
                        ToolTip.text: qsTr("Fades to black, seeks here and fades up, playing or paused as before (Settings > Playback)")
                        ToolTip.visible: hovered
                    }
                }
            }
        }
        Timer {
            id: previewLinger

            // Time to move the mouse from the bar into the box (or back), also a bit off the way.
            interval: 500
        }
        Timer {
            id: previewDelay

            // Compared as url, as Qt normalizes the addresses of the images.
            property url wanted

            interval: 60

            // Into the back image; it becomes the front one once it is loaded.
            onTriggered: {
                if (String(wanted) !== "" && String(wanted) !== String(root.previewFront.source))
                    root.previewBack.source = wanted;
            }
        }
        Timer {
            id: previewSlowTimer

            interval: 200

            onTriggered: root.previewSlow = root.previewLoading
        }
        MouseArea {
            id: progressBarMouseArea

            acceptedButtons: Qt.MiddleButton | Qt.RightButton
            anchors.fill: parent
            hoverEnabled: true

            onClicked: {}
            onEntered: {
                previewLinger.stop();
                progressBarToolTip.x = mouseX - (progressBarToolTip.width * 0.5);
            }
            onExited: previewLinger.restart()
            onMouseXChanged: {
                if (root.pressed)
                    return; // onMoved follows the drag
                const time = root.from + mouseX * (root.to - root.from) / progressBarBackground.width;
                root.followPosition(time, mouseX);
            }
        }
    }
    handle: Item {
        visible: false
    }
}
