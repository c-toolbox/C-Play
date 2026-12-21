/*
 * SPDX-FileCopyrightText:
 * 2021-2026 Erik Sunden <eriksunden85@gmail.com>
 * 2020 George Florea Bănuș <georgefb899@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

import org.kde.kirigami as Kirigami
import org.ctoolbox.cplay

ItemDelegate {
    id: root

    required property PlayList panel
    required property int index
    required property var model

    // The name is the playlist entry. The path can be the video it references.
    readonly property url documentIcon: CPlay.documentIcon(root.model.name)
    readonly property bool hasDocumentIcon: root.documentIcon.toString() !== ""
    property string rowNumber: String(root.index + 1)
    property bool showPrepare: false

    // Drag state for visual feedback
    property bool dragging: false
    property real originalY: 0

    // transient insertion indicator instance (created on drag start)
    property var insertionIndicator: null

    function mainText() {
        const rowNumber = pad(root.rowNumber, root.panel.playlistView.count.toString().length) + ". ";
        if (PlaylistSettings.showRowNumber) {
            return rowNumber + (PlaylistSettings.showMediaTitle ? root.model.title : root.model.name);
        }
        return (PlaylistSettings.showMediaTitle ? root.model.title : root.model.name);
    }
    function pad(number, length) {
        while (number.length < length)
            number = "0" + number;
        return number;
    }
    function subText() {
        if (root.model.hasDescriptionFile || root.model.stereoVideo !== "" || root.model.gridToMapOn !== "") {
            return root.model.duration + " : " + root.model.stereoVideo + " " + root.model.gridToMapOn + " : (" + root.model.eofMode + ")";
        }
        return root.model.duration + " : (" + root.model.eofMode + ")";
    }

    down: root.model.isPlaying
    font.pointSize: 9
    hoverEnabled: true
    implicitWidth: ListView.view.width
    padding: 0
    leftPadding: Kirigami.Units.smallSpacing
    rightPadding: dragHandleRect.width + Kirigami.Units.smallSpacing

    background: Rectangle {
        anchors.fill: parent
        color: {
            if (root.highlighted) {
                return Qt.alpha(Kirigami.Theme.highlightColor, 0.6);
            }
            if (root.hovered) {
                return Qt.alpha(Kirigami.Theme.hoverColor, 0.4);
            }
            if (root.down) {
                return Qt.alpha(Kirigami.Theme.positiveBackgroundColor, 0.8);
            }
            return Kirigami.Theme.backgroundColor;
        }
    }
    contentItem: RowLayout {
        spacing: Kirigami.Units.smallSpacing
        Kirigami.IconTitleSubtitle {
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            color: root.hovered || root.highlighted ? Kirigami.Theme.highlightedTextColor : Kirigami.Theme.textColor
            icon.name: root.hasDocumentIcon ? "" : "folder-videos-symbolic"
            icon.source: root.documentIcon
            icon.color: root.hasDocumentIcon ? "transparent" : color
            icon.width: Kirigami.Units.iconSizes.smallMedium
            selected: root.down
            subtitle: root.subText()
            title: root.mainText()
        }
        Kirigami.Icon {
            visible: root.model.isPlaying
            Layout.preferredWidth: Kirigami.Units.iconSizes.small
            Layout.preferredHeight: Layout.preferredWidth
            source: root.panel.video.pause ? "media-playback-pause" : "media-playback-start"
            color: root.hovered || root.highlighted ? Kirigami.Theme.highlightedTextColor : Kirigami.Theme.textColor
        }
        ToolButton {
            objectName: "playlistPrepare"
            visible: (root.showPrepare || root.hovered || hovered) && !root.dragging
            enabled: root.panel.video.standby.state !== "fading"
            display: AbstractButton.IconOnly
            icon.name: "view-preview"
            text: qsTr("Prepare")
            Accessible.name: text
            onClicked: {
                if (!root.panel.video.prepareVideo(root.index))
                    root.panel.hostWindow.displayOverlay.message(qsTr("Cannot prepare this playlist item"))
            }
            ToolTip.text: qsTr("Prepare this video while playback continues")
            ToolTip.visible: hovered
            ToolTip.delay: Kirigami.Units.toolTipDelay
        }
    }

    // Drag handle area: small right-side handle to avoid blocking interactive controls.
    Rectangle {
        id: dragHandleRect
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        width: 12
        color: "transparent"

        Kirigami.Icon {
            anchors.bottom: parent.bottom
            source: "drag-surface"
            width: 12
            height: 12
            opacity: 0.6
            visible: !root.dragging
        }

        // Template for transient insertion indicator (created at drag start)
        Component {
            id: insertionLineComp
            Rectangle {
                color: Kirigami.Theme.highlightColor
                height: 4
                width: parent ? parent.width : root.panel.playlistView.width
                radius: 2
                opacity: 0.95
                z: 10000
            }
        }

        MouseArea {
            id: dragHandleMA
            anchors.fill: parent
            hoverEnabled: true
            acceptedButtons: Qt.LeftButton
            drag.target: root
            drag.axis: Drag.YAxis
            cursorShape: Qt.DragCopyCursor

            // Keep the item inside the view content while dragging
            onPressed: {
                root.dragging = true;
                root.originalY = root.y;
                root.z = 9999; // bring to front while dragging
                root.opacity = 0.85;
                // ensure current index follows selection while dragging
                root.panel.playlistView.currentIndex = root.index;

                // Constrain the drag to the visible content area
                drag.minimumY = 0;
                drag.maximumY = Math.max(0, root.panel.playlistView.contentHeight);

                // create insertion indicator (shared transient visual between rows)
                if (root.panel.playlistView && root.panel.playlistView.contentItem && !root.insertionIndicator) {
                    // create indicator initially at current center position
                    root.insertionIndicator = insertionLineComp.createObject(root.panel.playlistView.contentItem, { x: 0, y: root.y + root.height/2 - 2, width: root.panel.playlistView.width });
                }
            }
            onPositionChanged: {
                // Optional: auto-scroll the list when dragging near edges
                var edgeThreshold = 20;
                var localY = root.y;
                if (localY < root.panel.playlistView.contentY + edgeThreshold && root.panel.playlistView.contentY > 0) {
                    root.panel.playlistView.contentY = Math.max(0, root.panel.playlistView.contentY - 8);
                }
                var bottomEdge = root.panel.playlistView.contentHeight - edgeThreshold - root.height;
                if (localY > bottomEdge && (root.panel.playlistView.contentY < root.panel.playlistView.contentHeight - root.panel.playlistView.height)) {
                    root.panel.playlistView.contentY = Math.min(root.panel.playlistView.contentHeight - root.panel.playlistView.height, root.panel.playlistView.contentY + 8);
                }

                // update insertion indicator position to show where the item will land
                if (root.insertionIndicator) {
                    // compute index based on delegate center
                    let centerY = root.y + root.height / 2;
                    let destIndex = Math.floor(centerY / root.height);
                    if (destIndex < 0) destIndex = 0;
                    if (destIndex > root.panel.playlistView.count - 1) destIndex = root.panel.playlistView.count - 1;

                    let halfIndicator = root.insertionIndicator.height / 2;
                    let indicatorY;

                    // When dragging down, show the indicator at the BOTTOM of the target item
                    // (i.e. after that item). When dragging up, show it at the TOP of the target item.
                    if (root.y > root.originalY) {
                        // place after destIndex
                        indicatorY = (destIndex + 1) * root.height - halfIndicator;
                    } else {
                        // place before destIndex
                        indicatorY = destIndex * root.height - halfIndicator;
                    }

                    // clamp indicator to content area
                    if (indicatorY < 0) indicatorY = 0;
                    let maxIndicatorY = root.panel.playlistView.contentHeight - root.insertionIndicator.height;
                    if (indicatorY > maxIndicatorY) indicatorY = maxIndicatorY;

                    root.insertionIndicator.y = indicatorY;
                    // ensure width follows view width (in case of resize while dragging)
                    root.insertionIndicator.width = root.panel.playlistView.width;
                }
            }
            onCanceled: {
                // cleanup transient indicator
                if (root.insertionIndicator) {
                    root.insertionIndicator.destroy();
                    root.insertionIndicator = null;
                }
                root.dragging = false;
                root.z = 0;
                root.opacity = 1.0;
                // restore original position
                root.y = root.originalY;
            }
            onReleased: {
                root.dragging = false;
                root.z = 0;
                root.opacity = 1.0;

                // Compute destination index based on the delegate center and drag direction.
                var centerY = root.y + root.height / 2;
                var destIndex = Math.floor(centerY / root.height);
                if (destIndex < 0) destIndex = 0;
                if (destIndex > root.panel.playlistView.count - 1) destIndex = root.panel.playlistView.count - 1;

                // If dragged down, insert AFTER destIndex; if up, insert BEFORE destIndex.
                var finalDest = (root.y > root.originalY) ? (destIndex) : destIndex;

                // clamp finalDest to valid range (last valid index is count-1)
                if (finalDest < 0) finalDest = 0;
                if (finalDest > root.panel.playlistView.count - 1) finalDest = root.panel.playlistView.count - 1;

                root.panel.video.playlistModel.moveItem(root.index, finalDest);

                // remove transient indicator after move
                if (root.insertionIndicator) {
                    root.insertionIndicator.destroy();
                    root.insertionIndicator = null;
                }
            }
        }
    }

    onDoubleClicked: root.panel.video.cuePlaylistItem(root.index, false)
}
