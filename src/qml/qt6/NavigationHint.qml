/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

import org.kde.kirigami as Kirigami
import org.ctoolbox.cplay

// Shown at the bottom of the master view when a main video file mapped on a plane, dome or
// sphere was loaded (not for pre-split files): how to look around in the master view and how to
// move or turn the video itself. The hints follow the master view mode, the main video's grid
// mode and UserInterfaceSettings.dragMovesMainVideo while shown. Same look as LoadNotice; it can
// be turned off with UserInterfaceSettings.showNavigationHint.
Pane {
    id: root

    required property Main hostWindow

    property bool opened: false
    // The file the hint was last shown for, so a file that is loaded again (loop, sections)
    // does not show it every time.
    property string shownForFile: ""
    // Set when a file was loaded: its grid mode may still be set (guessed) shortly afterwards.
    property bool armed: false

    readonly property int grid: root.hostWindow.video.gridToMapOn
    readonly property int viewMode: root.hostWindow.mainViewMode
    readonly property bool moveOn: UserInterfaceSettings.dragMovesMainVideo
    // A layer selected in the shown Layers panel takes the Ctrl/Alt/Shift drags instead.
    readonly property bool layerTakesDrag: root.hostWindow.layersPanel.visible && root.hostWindow.layersRenderer.selectedPlaneLayerIndex >= 0

    function gridName() {
        switch (grid) {
        case 1: return qsTr("flat (plane)");
        case 2: return qsTr("dome");
        case 3: return qsTr("sphere (EQR)");
        case 4: return qsTr("sphere (EAC)");
        }
        return "";
    }

    // Names of the drag operations, as in the Presentation settings (kDrag* in layersrendererqtitem.cpp).
    function dragActionName(action) {
        const names = [qsTr("aim (elevation & azimuth)"), qsTr("elevation"), qsTr("azimuth"),
                       qsTr("move horizontally & vertically"), qsTr("move horizontally"), qsTr("move vertically"),
                       qsTr("resize"), qsTr("move closer/farther")];
        return action >= 0 && action < names.length ? names[action] : names[0];
    }

    function hintLines() {
        const lines = [];
        if (viewMode === 0) {
            lines.push(qsTr("Switch the master view to a 3D view (Master view button in the header) to look around and drag the video into place."));
        } else {
            if (viewMode === 1)
                lines.push(qsTr("Drag: look around  ·  Scroll: zoom  ·  Double-click: reset the view"));
            else if (viewMode === 3)
                lines.push(qsTr("Drag: turn the sphere  ·  Scroll: zoom  ·  Double-click: reset the view"));

            if (!moveOn) {
                // Moving the main video by dragging is turned off: nothing to tell.
            } else if (grid === 1) {
                lines.push(qsTr("Ctrl+drag: %1  ·  Alt+drag: %2  ·  Shift+drag: %3")
                    .arg(dragActionName(PresentationSettings.ctrlDragLayerAction))
                    .arg(dragActionName(PresentationSettings.altDragLayerAction))
                    .arg(dragActionName(PresentationSettings.shiftDragLayerAction)));
            } else if (grid === 2) {
                lines.push(qsTr("Ctrl/Alt/Shift+drag: turn the video around the dome (yaw)"));
            } else {
                lines.push(qsTr("Ctrl/Alt/Shift+drag: turn the video (left/right: yaw, up/down: pitch)"));
            }
            if (moveOn && layerTakesDrag)
                lines.push(qsTr("While a layer is selected in the Layers panel, these drags move that layer."));
        }
        if (grid >= 2)
            lines.push(qsTr("Spin & Move in the header sets exact orientation values."));
        else
            lines.push(qsTr("Exact plane values are in the Grid settings."));
        if (moveOn && viewMode > 0)
            lines.push(qsTr("Save the new placement into the file with Save As C-Play File."));
        return lines;
    }

    function show() {
        armed = false;
        if (!UserInterfaceSettings.showNavigationHint || grid <= 0)
            return;
        const file = root.hostWindow.video.mediaTitle;
        if (file !== "" && file === shownForFile)
            return;
        shownForFile = file;
        opened = true;
        hideTimer.restart();
    }

    visible: opened && grid > 0 && UserInterfaceSettings.showNavigationHint && !root.hostWindow.isFullScreenMode
    z: 100   // above the video / 3D view
    padding: Kirigami.Units.largeSpacing

    background: Rectangle {
        color: Kirigami.Theme.backgroundColor
        border.color: Kirigami.Theme.highlightColor
        border.width: 2
        radius: Kirigami.Units.smallSpacing
        opacity: 0.95
    }

    Connections {
        function onFileLoaded() {
            root.armed = true;
            armTimer.restart();
            if (root.grid > 0)
                root.show();
        }
        // A grid mode guessed from the video size arrives shortly after the load.
        function onGridToMapOnChanged() {
            if (root.armed && root.grid > 0)
                root.show();
        }

        target: root.hostWindow.video
    }

    Timer {
        id: armTimer

        interval: 2000

        onTriggered: root.armed = false
    }

    // Hides the hint after a while, but not while the pointer is on it.
    Timer {
        id: hideTimer

        interval: 12000

        onTriggered: {
            if (hover.hovered)
                restart();
            else
                root.opened = false;
        }
    }

    HoverHandler {
        id: hover
    }

    contentItem: RowLayout {
        spacing: Kirigami.Units.largeSpacing

        Kirigami.Icon {
            Layout.alignment: Qt.AlignTop
            implicitWidth: Kirigami.Units.iconSizes.medium
            implicitHeight: Kirigami.Units.iconSizes.medium
            source: "input-mouse"
        }
        ColumnLayout {
            spacing: Kirigami.Units.smallSpacing

            Label {
                Layout.maximumWidth: root.hostWindow.video.width * 0.7
                elide: Text.ElideRight
                font.bold: true
                text: qsTr("Navigating the %1 video").arg(root.gridName())
            }
            Repeater {
                model: root.hintLines()

                Label {
                    required property string modelData

                    Layout.maximumWidth: root.hostWindow.video.width * 0.7
                    wrapMode: Text.WordWrap
                    text: modelData
                }
            }
        }
        ToolButton {
            Layout.alignment: Qt.AlignTop
            icon.name: "window-close"

            onClicked: root.opened = false

            ToolTip.text: qsTr("Close")
            ToolTip.visible: hovered
        }
    }
}
