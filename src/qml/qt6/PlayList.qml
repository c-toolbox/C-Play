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

import "Components/WindowHelpers.js" as WindowHelpers

Rectangle {
    id: root

    required property Main hostWindow
    readonly property MpvVideo video: hostWindow.video

    property int bigFont: PlaylistSettings.bigFontFullscreen
    property bool isYouTubePlaylist: false
    property alias playlistName: playlistName
    property alias playlistView: playlistViewItem
    property string position: PlaylistSettings.position
    property int rowHeight: PlaylistSettings.rowHeight
    property alias scrollPositionTimer: scrollPositionTimer
    property bool shouldBeVisible: true
    property var markedIndices: []
    // Row a Shift + click range starts from: the last row clicked without Shift.
    property int markAnchor: -1
    // Set while the move buttons reorder marked rows, so the marks follow the rows.
    property bool movingMarked: false

    // Rows marked with Ctrl + left click (one row) or Shift + left click (a range); remove acts on
    // these when any are marked. Returns true when the click marked rows instead of selecting one.
    function handleMarkClick(idx) {
        const type = root.hostWindow.markClickType();
        if (type === "toggle") {
            markedIndices = root.hostWindow.toggleMarkedIndex(markedIndices, idx, playlistViewItem.currentIndex);
            markAnchor = idx;
            return true;
        }
        if (type === "range") {
            markedIndices = root.hostWindow.markedRange(markAnchor >= 0 ? markAnchor : playlistViewItem.currentIndex, idx);
            return true;
        }
        clearMarked();
        markAnchor = idx;
        return false;
    }
    function clearMarked() {
        markAnchor = -1;
        if (markedIndices.length > 0)
            markedIndices = [];
    }
    function isMarked(idx) {
        return markedIndices.indexOf(idx) >= 0;
    }
    // Moves the marked items (or else the selected one) one step up (dir -1) or down (dir 1).
    function moveMarked(dir) {
        movingMarked = true;
        const moved = root.hostWindow.moveMarkedRows(markedIndices, playlistViewItem.currentIndex, playlistViewItem.count, dir,
                                            r => dir < 0 ? root.video.playlistModel.moveItemUp(r) : root.video.playlistModel.moveItemDown(r));
        movingMarked = false;
        if (markedIndices.length > 0) {
            markedIndices = moved;
            markAnchor = -1;
        }
    }
    // Removes the marked items, or the selected one when none are marked.
    function removeMarkedItems() {
        const rows = root.hostWindow.rowsToRemove(markedIndices, playlistViewItem.currentIndex, playlistViewItem.count);
        if (rows.length > 0 && root.video.playlistModel.removeItems(rows))
            root.hostWindow.recordRemoval("playlist");
        clearMarked();
        return rows.length > 0;
    }
    // Keyboard shortcut path (removeSelected action), only while the playlist panel is shown.
    // Returns false when nothing could be removed.
    function removeSelectedItems() {
        if (!shouldBeVisible)
            return false;
        return removeMarkedItems();
    }

    function setPlayListScrollPosition() {
        playlistViewItem.positionViewAtIndex(playlistViewItem.model.playingVideo, ListView.Beginning);
        updateEofModeButton();
    }
    function updateEofModeButton() {
        var eofMode = root.video.playlistModel.eofMode(playlistViewItem.currentIndex);
        eof_pause.checked = (eofMode === 0);
        eof_next.checked = (eofMode === 1);
        eof_loop.checked = (eofMode === 2);
    }

    visible: shouldBeVisible && !root.hostWindow.hideUI
    color: Kirigami.Theme.backgroundColor
    height: root.video.height
    state: "hidden"
    width: {
        const w = Kirigami.Units.gridUnit * 15;
        return w;
    }
    x: position === "right" ? parent.width : -width
    y: 0
    z: position === "right" ? 40 : 41

    states: [
        State {
            name: "hidden"

            PropertyChanges {
                root.x: root.position === "right" ? root.parent.width : -root.width
            }
            PropertyChanges {
                root.shouldBeVisible: false
            }
        },
        State {
            name: "visible-without-partner"

            PropertyChanges {
                root.x: root.position === "right" ? root.parent.width - root.width : 0
            }
            PropertyChanges {
                root.shouldBeVisible: true
            }
        },
        State {
            name: "visible-with-partner"

            PropertyChanges {
                root.x: root.position === "right" ? root.parent.width - (root.width * 2) : 0
            }
            PropertyChanges {
                root.shouldBeVisible: true
            }
        }
    ]
    transitions: [
        Transition {
            from: "visible-without-partner"
            to: "hidden"

            SequentialAnimation {
                NumberAnimation {
                    duration: 120
                    easing.type: Easing.InQuad
                    property: "x"
                    target: root
                }
                PropertyAction {
                    property: "shouldBeVisible"
                    target: root
                    value: false
                }
            }
        },
        Transition {
            from: "hidden"
            to: "visible-without-partner"

            SequentialAnimation {
                PropertyAction {
                    property: "shouldBeVisible"
                    target: root
                    value: true
                }
                NumberAnimation {
                    duration: 120
                    easing.type: Easing.OutQuad
                    property: "x"
                    target: root
                }
            }
        },
        Transition {
            from: "visible-with-partner"
            to: "hidden"

            SequentialAnimation {
                NumberAnimation {
                    duration: 120
                    easing.type: Easing.InQuad
                    property: "x"
                    target: root
                }
                PropertyAction {
                    property: "shouldBeVisible"
                    target: root
                    value: false
                }
            }
        },
        Transition {
            from: "hidden"
            to: "visible-with-partner"

            SequentialAnimation {
                PropertyAction {
                    property: "shouldBeVisible"
                    target: root
                    value: true
                }
                NumberAnimation {
                    duration: 120
                    easing.type: Easing.OutQuad
                    property: "x"
                    target: root
                }
            }
        },
        Transition {
            from: "visible-without-partner"
            to: "visible-with-partner"

            SequentialAnimation {
                NumberAnimation {
                    duration: 120
                    easing.type: Easing.OutQuad
                    property: "x"
                    target: root
                }
            }
        },
        Transition {
            from: "visible-with-partner"
            to: "visible-without-partner"

            SequentialAnimation {
                NumberAnimation {
                    duration: 120
                    easing.type: Easing.OutQuad
                    property: "x"
                    target: root
                }
            }
        }
    ]

    ColumnLayout {
        id: playListHeader

        spacing: 10

        RowLayout {
            Layout.rightMargin: Kirigami.Units.largeSpacing
            spacing: 1

            
            Button {
                id: openPlaylistButton
                icon.name: "document-open"

                onClicked: {
                    root.hostWindow.openPlaylistDialog.open();
                }

                ToolTip {
                    text: qsTr("Open playlist")
                }
            }
            Button {
                icon.name: "document-replace"

                onClicked: {
                    clearPlaylistDialog.open();
                }

                ToolTip {
                    text: qsTr("New playlist")
                }
                Dialog {
                    id: clearPlaylistDialog
                    standardButtons: Dialog.Ok | Dialog.Cancel

                    Label {
                        text: "Confirm clearing of all items and start a new playlist."
                    }

                    onAccepted: {
                        root.video.clearPlaylist();
                    }
                }
            }
            Button {
                icon.name: "list-add"

                onClicked: {
                    root.hostWindow.playlistAddDialog.open();
                }

                ToolTip {
                    text: qsTr("Add to playlist")
                }
            }
            Button {
                icon.name: "list-remove"

                onClicked: {
                    root.removeMarkedItems();
                }

                ToolTip {
                    text: root.markedIndices.length > 0 ? qsTr("Remove the %1 marked items from playlist").arg(root.markedIndices.length) : qsTr("Remove from playlist")
                }
            }
            Button {
                icon.name: "view-form"

                onClicked: {
                    var idx = playlistViewItem.currentIndex;
                    if (idx < 0) {
                        idx = root.video.playlistModel.getPlayingVideo();
                        if (idx < 0) idx = 0;
                    }
                    if (idx >= 0 && idx < root.video.playlistModel.getPlayListSize()) {
                        playlistViewItem.currentIndex = idx;
                        root.hostWindow.playlistItemWindow.updateValues(idx);
                    }
                    WindowHelpers.showWindow(root.hostWindow.playlistItemWindow);
                }

                ToolTip {
                    text: qsTr("View playlist entry")
                }
            }
            Button {
                icon.name: "pan-up-symbolic"

                onClicked: {
                    root.moveMarked(-1);
                }

                ToolTip {
                    text: root.markedIndices.length > 0 ? qsTr("Move the %1 marked items upwards").arg(root.markedIndices.length) : qsTr("Move selected upwards")
                }
            }
            Button {
                icon.name: "pan-down-symbolic"

                onClicked: {
                    root.moveMarked(1);
                }

                ToolTip {
                    text: root.markedIndices.length > 0 ? qsTr("Move the %1 marked items downwards").arg(root.markedIndices.length) : qsTr("Move selected downwards")
                }
            }
            Button {
                id: eofMenuButton

                focusPolicy: Qt.NoFocus
                icon.name: "media-playback-pause"

                onClicked: {
                    eofMenu.visible = !eofMenu.visible;
                }

                ToolTip {
                    text: qsTr("\"End of file\" action")
                }
                Menu {
                    id: eofMenu

                    y: parent.height

                    MenuSeparator {
                    }
                    ButtonGroup {
                        buttons: columnEOF.children
                    }
                    Column {
                        id: columnEOF

                        RadioButton {
                            id: eof_pause

                            checked: false
                            text: qsTr("EOF: Pause")

                            onCheckedChanged: {
                                if (checked)
                                    eofMenuButton.icon.name = "media-playback-pause";
                            }
                            onClicked: {
                                root.video.playlistModel.setEofMode(playlistViewItem.currentIndex, 0);
                                root.video.playlistModel.updateItem(playlistViewItem.currentIndex);
                            }
                        }
                        RadioButton {
                            id: eof_next

                            checked: false
                            text: qsTr("EOF: Next ")

                            onCheckedChanged: {
                                if (checked)
                                    eofMenuButton.icon.name = "go-next";
                            }
                            onClicked: {
                                root.video.playlistModel.setEofMode(playlistViewItem.currentIndex, 1);
                                root.video.playlistModel.updateItem(playlistViewItem.currentIndex);
                            }
                        }
                        RadioButton {
                            id: eof_loop

                            checked: true
                            text: qsTr("EOF: Loop ")

                            onCheckedChanged: {
                                if (checked)
                                    eofMenuButton.icon.name = "media-playlist-repeat";
                            }
                            onClicked: {
                                root.video.playlistModel.setEofMode(playlistViewItem.currentIndex, 2);
                                root.video.playlistModel.updateItem(playlistViewItem.currentIndex);
                            }
                        }
                    }
                }
            }
            Item {
                Layout.fillHeight: true
                // spacer item
                Layout.fillWidth: true
            }
        }
        RowLayout {
            ToolButton {
                id: autoPlayButton

                checkable: true
                checked: root.video.autoPlay
                icon.color: root.video.autoPlay ? "lime" : "crimson"
                icon.name: "media-playlist-play"

                onCheckedChanged: {
                    root.video.autoPlay = autoPlayButton.checked;
                }

                ToolTip {
                    id: autoPlayTooltip

                    text: {
                        root.video.autoPlay ? qsTr("Autoplay is ON") : qsTr("Autoplay is OFF");
                    }
                }
            }
            Label {
                id: playlistName

                font.pointSize: 9
                text: qsTr("Playlist")
            }
            Rectangle {
                Layout.fillWidth: true
                color: Kirigami.Theme.alternateBackgroundColor
                Layout.preferredHeight: 1
                Layout.preferredWidth: Kirigami.Units.gridUnit + 10
            }
            ToolButton {
                icon.color: root.video.playlistModel.playListIsEdited ? "orange" : "lime"
                icon.name: "system-save-session"

                onClicked: {
                    root.hostWindow.savePlaylistDialog.currentFile = root.video.playlistModel.getPlayListPathAsURL();
                    root.hostWindow.savePlaylistDialog.open();
                }

                ToolTip {
                    text: qsTr("Save playlist")
                }
            }
            Item {
                Layout.fillHeight: true
                // spacer item
                Layout.fillWidth: true
            }
        }
    }
    Connections {
        function onFileLoaded() {
            // A fade can promote an earlier cue after the operator has selected the next row.
            if (root.video.standby.state !== "fading" || playlistViewItem.currentIndex === root.video.standby.index)
                playlistViewItem.currentIndex = -1;
        }
        function onPlaylistModelChanged() {
            if (root.video.playlistModel.getPlayListName() !== "")
                playlistName.text = qsTr("Playlist: ") + root.video.playlistModel.getPlayListName();
            else
                playlistName.text = qsTr("Playlist");
        }

        target: root.hostWindow.video
    }
    // Marks are plain row indices, so any change to the rows drops them.
    // Added or moved rows are scrolled into view so it is clear where they ended up.
    Connections {
        function onRowsInserted(parent, first, last) {
            root.clearMarked();
            root.hostWindow.scrollToRowsLater(playlistViewItem, first, last);
        }
        function onRowsRemoved() { root.clearMarked(); }
        function onRowsMoved(parent, start, end, destination, row) {
            if (!root.movingMarked)
                root.clearMarked();
            const first = root.hostWindow.movedRowsTarget(start, end, row);
            root.hostWindow.scrollToRowsLater(playlistViewItem, first, first + end - start);
        }
        function onModelReset() { root.clearMarked(); }

        target: playlistViewItem.model
    }
    ScrollView {
        id: playlistScrollView

        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
        anchors.fill: parent
        anchors.topMargin: playListHeader.height + 5
        clip: true
        z: 20

        ListView {
            id: playlistViewItem

            currentIndex: -1
            delegate: playListItemCompact
            model: root.video.playlistModel
            spacing: 1
        }
    }

    // Drop files anywhere on the playlist panel. The insertion line shows where the new
    // items will land: between two rows, above the first or below the last. Hovering the
    // header or the bottom edge of the list scrolls it, so a full list can reach any row.
    DropArea {
        id: dropAreaPlaylist

        property int insertRow: -1
        property int scrollDirection: 0

        // Row pitch of the list (delegate height + spacing).
        function rowPitch() {
            var first = playlistViewItem.itemAtIndex(0);
            return (first ? first.height : root.rowHeight) + playlistViewItem.spacing;
        }
        function updateInsertRow(dragY) {
            var contentY = dropAreaPlaylist.mapToItem(playlistViewItem.contentItem, 0, dragY).y;
            var row = Math.round(contentY / rowPitch());
            insertRow = Math.max(0, Math.min(playlistViewItem.count, row));

            var edge = 25;
            if (dragY < playlistScrollView.y + edge)
                scrollDirection = -1;
            else if (dragY > height - edge)
                scrollDirection = 1;
            else
                scrollDirection = 0;
        }
        function resetDrag() {
            insertRow = -1;
            scrollDirection = 0;
        }

        anchors.fill: parent
        keys: ["text/uri-list"]
        z: 21

        onEntered: function(drag) {
            updateInsertRow(drag.y);
        }
        onPositionChanged: function(drag) {
            updateInsertRow(drag.y);
        }
        onExited: resetDrag()

        onDropped: function(drop) {
            var insertAt = insertRow >= 0 ? insertRow : playlistViewItem.count;
            resetDrag();
            if (!drop.urls || drop.urls.length === 0)
                return;

            // Each file goes in after the previous one, so multiple files keep their dropped order.
            var lastAdded = -1;
            for(let i in drop.urls){
                let idx = root.video.addFileToPlaylist(drop.urls[i].toString(), insertAt, true);
                if(idx >= 0) {
                    lastAdded = idx;
                    insertAt = idx + 1;
                }
            }
            if(lastAdded >= 0)
                playlistViewItem.positionViewAtIndex(lastAdded, ListView.Contain);
            root.video.focus = true;
        }

        Rectangle {
            id: dropInsertionLine

            visible: dropAreaPlaylist.containsDrag && dropAreaPlaylist.insertRow >= 0
            x: 0
            width: parent.width
            height: 4
            radius: 2
            color: Kirigami.Theme.highlightColor
            opacity: 0.95
            y: {
                if (dropAreaPlaylist.insertRow < 0)
                    return 0;
                // Keep a dependency on contentY so the line follows auto-scroll.
                var contentY = playlistViewItem.contentY;
                var lineY = dropAreaPlaylist.insertRow * dropAreaPlaylist.rowPitch() - playlistViewItem.spacing / 2;
                var localY = playlistViewItem.contentItem.mapToItem(dropAreaPlaylist, 0, lineY).y - height / 2;
                return Math.max(playlistScrollView.y, Math.min(dropAreaPlaylist.height - height, localY));
            }
        }

        Timer {
            interval: 30
            repeat: true
            running: dropAreaPlaylist.containsDrag && dropAreaPlaylist.scrollDirection !== 0

            onTriggered: {
                var maxY = Math.max(playlistViewItem.originY, playlistViewItem.originY + playlistViewItem.contentHeight - playlistViewItem.height);
                playlistViewItem.contentY = Math.max(playlistViewItem.originY, Math.min(maxY, playlistViewItem.contentY + dropAreaPlaylist.scrollDirection * 10));
                dropAreaPlaylist.updateInsertRow(dropAreaPlaylist.drag.y);
            }
        }
    }
    Component {
        id: playListItemCompact

        PlayListItemCompact {
            id: rowDelegate
            panel: root
            highlighted: rowDelegate.index >= 0 && (root.markedIndices.length > 0
                         ? root.isMarked(rowDelegate.index) : playlistViewItem.currentIndex === rowDelegate.index)
            showPrepare: rowDelegate.index >= 0 && root.markedIndices.length === 0 && playlistViewItem.currentIndex === rowDelegate.index

            onClicked: {
                root.hostWindow.removeShortcutTarget = "playlist";
                if (root.handleMarkClick(rowDelegate.index))
                    return;
                playlistViewItem.currentIndex = rowDelegate.index;
                if (root.hostWindow.playlistItemWindow.visible) {
                    root.hostWindow.playlistItemWindow.updateValues(playlistViewItem.currentIndex);
                }
                root.updateEofModeButton();
            }
        }
    }
    Timer {
        id: scrollPositionTimer

        interval: 50
        repeat: true
        running: true

        onTriggered: {
            root.setPlayListScrollPosition();
            scrollPositionTimer.stop();
        }
    }
}
