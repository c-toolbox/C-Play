/*
 * SPDX-FileCopyrightText:
 * 2021-2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

import org.kde.kirigami as Kirigami
import org.ctoolbox.cplay

Rectangle {
    id: sectionsRoot

    required property Main hostWindow
    readonly property MpvVideo video: hostWindow.video

    property int bigFont: PlaylistSettings.bigFontFullscreen
    property alias mediaTitle: mediaTitle
    property string position: PlaylistSettings.position
    property int rowHeight: PlaylistSettings.rowHeight
    property alias scrollPositionTimer: scrollPositionTimer
    property alias sectionsView: sectionsViewItem
    property bool shouldBeVisible: true
    property var markedIndices: []
    // Row a Shift + click range starts from: the last row clicked without Shift.
    property int markAnchor: -1
    // Set while the move buttons reorder marked rows, so the marks follow the rows.
    property bool movingMarked: false

    // Rows marked with Ctrl + left click (one row) or Shift + left click (a range); remove acts on
    // these when any are marked. Returns true when the click marked rows instead of selecting one.
    function handleMarkClick(idx) {
        const type = sectionsRoot.hostWindow.markClickType();
        if (type === "toggle") {
            markedIndices = sectionsRoot.hostWindow.toggleMarkedIndex(markedIndices, idx, sectionsViewItem.currentIndex);
            markAnchor = idx;
            return true;
        }
        if (type === "range") {
            markedIndices = sectionsRoot.hostWindow.markedRange(markAnchor >= 0 ? markAnchor : sectionsViewItem.currentIndex, idx);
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
    // Moves the marked sections (or else the selected one) one step up (dir -1) or down (dir 1).
    function moveMarked(dir) {
        movingMarked = true;
        const moved = sectionsRoot.hostWindow.moveMarkedRows(markedIndices, sectionsViewItem.currentIndex, sectionsViewItem.count, dir,
                                            r => dir < 0 ? sectionsRoot.video.playSectionsModel.moveSectionUp(r) : sectionsRoot.video.playSectionsModel.moveSectionDown(r));
        movingMarked = false;
        if (markedIndices.length > 0) {
            markedIndices = moved;
            markAnchor = -1;
        }
    }
    // Removes the marked sections, or the selected one when none are marked.
    function removeMarkedSections() {
        const rows = sectionsRoot.hostWindow.rowsToRemove(markedIndices, sectionsViewItem.currentIndex, sectionsViewItem.count);
        if (rows.length > 0 && sectionsRoot.video.playSectionsModel.removeSections(rows))
            sectionsRoot.hostWindow.recordRemoval("sections");
        clearMarked();
        return rows.length > 0;
    }
    // Keyboard shortcut path (removeSelected action), only while the sections panel is shown.
    // Returns false when nothing could be removed.
    function removeSelectedSections() {
        if (!shouldBeVisible)
            return false;
        return removeMarkedSections();
    }

    visible: shouldBeVisible && !sectionsRoot.hostWindow.hideUI
    color: Kirigami.Theme.backgroundColor
    height: sectionsRoot.video.height
    state: "hidden"
    width: {
        const w = Kirigami.Units.gridUnit * 15;
        return w;
    }
    x: position !== "right" ? parent.width : -width
    y: 0
    z: position === "right" ? 41 : 40

    states: [
        State {
            name: "hidden"

            PropertyChanges {
                sectionsRoot.x: sectionsRoot.position === "right" ? sectionsRoot.parent.width : -sectionsRoot.width
            }
            PropertyChanges {
                sectionsRoot.shouldBeVisible: false
            }
        },
        State {
            name: "visible-without-partner"

            PropertyChanges {
                sectionsRoot.x: sectionsRoot.position === "right" ? sectionsRoot.parent.width - sectionsRoot.width : 0
            }
            PropertyChanges {
                sectionsRoot.shouldBeVisible: true
            }
        },
        State {
            name: "visible-with-partner"

            PropertyChanges {
                sectionsRoot.x: sectionsRoot.position === "right" ? sectionsRoot.parent.width - sectionsRoot.width : sectionsRoot.width
            }
            PropertyChanges {
                sectionsRoot.shouldBeVisible: true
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
                    target: sectionsRoot
                }
                PropertyAction {
                    property: "shouldBeVisible"
                    target: sectionsRoot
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
                    target: sectionsRoot
                    value: true
                }
                NumberAnimation {
                    duration: 120
                    easing.type: Easing.OutQuad
                    property: "x"
                    target: sectionsRoot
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
                    target: sectionsRoot
                }
                PropertyAction {
                    property: "shouldBeVisible"
                    target: sectionsRoot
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
                    target: sectionsRoot
                    value: true
                }
                NumberAnimation {
                    duration: 120
                    easing.type: Easing.OutQuad
                    property: "x"
                    target: sectionsRoot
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
                    target: sectionsRoot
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
                    target: sectionsRoot
                }
            }
        }
    ]

    // Orange when the sections or settings are not saved. Enabled by its action, when there is
    // something to save.
    component SaveCPlayFileButton: ToolButton {
        action: sectionsRoot.hostWindow.playerActions.saveAsCPlayFileAction
        focusPolicy: Qt.NoFocus
        display: AbstractButton.IconOnly

        ToolTip {
            text: qsTr("Save sections and settings as a *.cplayfile")
        }
    }

    ColumnLayout {
        id: sectionsHeader

        spacing: 10

        Frame {
            id: addSectionsFrame

            enabled: false

            Connections {
                function onCurrentEditItemChanged() {
                    addSectionsFrame.enabled = !sectionsRoot.video.playSectionsModel.isEmpty();
                }

                target: sectionsRoot.video.playSectionsModel
            }
            GridLayout {
                id: sectionBuilder

                Layout.fillWidth: true
                columns: 3
                rowSpacing: 1

                Label {
                    Layout.alignment: Qt.AlignRight
                    font.pointSize: 9
                    text: qsTr("Title:")
                }
                RowLayout {
                    Layout.columnSpan: 2
                    Layout.fillWidth: true

                    TextField {
                        id: sectionTitle

                        Layout.fillWidth: true
                        Layout.preferredWidth: font.pointSize * 16
                        font.pointSize: 9
                        maximumLength: 20
                        placeholderText: "Section title"
                        text: ""
                    }
                    SaveCPlayFileButton {}
                }
                Label {
                    Layout.alignment: Qt.AlignRight
                    font.pointSize: 9
                    text: qsTr("Start:")
                }
                TextField {
                    id: startTimeTextField

                    Layout.preferredWidth: font.pointSize * 8
                    font.pointSize: 9
                    inputMask: "99:99:99"
                    maximumLength: 8
                    text: "00:00:00"

                    validator: RegularExpressionValidator {
                        regularExpression: /^([0-1\s]?[0-9\s]|2[0-3\s]):([0-5\s][0-9\s]):([0-5\s][0-9\s])$ /
                    }
                }
                Button {
                    id: takeStartTimeFromCurrentTime

                    Layout.alignment: Qt.AlignLeft
                    focusPolicy: Qt.NoFocus
                    font.pointSize: 9
                    icon.height: 16
                    icon.name: "go-previous-skip"
                    text: "Copy current time"

                    onClicked: {
                        startTimeTextField.text = CPlay.formatTime(sectionsRoot.video.position);
                    }
                }
                Label {
                    Layout.alignment: Qt.AlignRight
                    font.pointSize: 9
                    text: qsTr("End:")
                }
                TextField {
                    id: endTimeTextField

                    Layout.preferredWidth: font.pointSize * 8
                    font.pointSize: 9
                    inputMask: "99:99:99"
                    maximumLength: 8
                    text: "00:00:00"

                    validator: RegularExpressionValidator {
                        regularExpression: /^([0-1\s]?[0-9\s]|2[0-3\s]):([0-5\s][0-9\s]):([0-5\s][0-9\s])$ /
                    }
                }
                Button {
                    id: takeEndTimeFromCurrentTime

                    Layout.alignment: Qt.AlignLeft
                    focusPolicy: Qt.NoFocus
                    font.pointSize: 9
                    icon.height: 16
                    icon.name: "go-previous-skip"
                    text: "Copy current time"

                    onClicked: {
                        endTimeTextField.text = CPlay.formatTime(sectionsRoot.video.position);
                    }
                }
                Label {
                    Layout.alignment: Qt.AlignLeft
                    Layout.columnSpan: 2
                    font.pointSize: 9
                    text: qsTr("At end of section:")
                }
                ComboBox {
                    id: eosComboBox

                    Layout.fillWidth: true
                    textRole: "mode"

                    model: ListModel {
                        id: eosToSave

                        ListElement {
                            mode: "Pause"
                            value: 0
                        }
                        ListElement {
                            mode: "Fade out"
                            value: 1
                        }
                        ListElement {
                            mode: "Continue"
                            value: 2
                        }
                        ListElement {
                            mode: "Next"
                            value: 3
                        }
                        ListElement {
                            mode: "Loop"
                            value: 4
                        }
                    }

                    onActivated: {}
                }
                RowLayout {
                    Layout.columnSpan: 3

                    Button {
                        enabled: true
                        focus: true
                        icon.name: "list-add"

                        onClicked: {
                            sectionsRoot.video.playSectionsModel.addSection(sectionTitle.text, startTimeTextField.text, endTimeTextField.text, eosComboBox.currentIndex);
                        }

                        ToolTip {
                            text: qsTr("Add section to bottom of list")
                        }
                    }
                    Button {
                        icon.name: "list-remove"

                        onClicked: {
                            sectionsRoot.removeMarkedSections();
                        }

                        ToolTip {
                            text: sectionsRoot.markedIndices.length > 0 ? qsTr("Remove the %1 marked sections").arg(sectionsRoot.markedIndices.length) : qsTr("Remove selected section")
                        }
                    }
                    Button {
                        icon.name: "edit-paste-in-place"

                        onClicked: {
                            sectionsRoot.video.playSectionsModel.replaceSection(sectionsViewItem.currentIndex, sectionTitle.text, startTimeTextField.text, endTimeTextField.text, eosComboBox.currentIndex);
                        }

                        ToolTip {
                            text: qsTr("Replace selected section")
                        }
                    }
                    Button {
                        icon.name: "edit-entry"

                        onClicked: {
                            sectionTitle.text = sectionsRoot.video.playSectionsModel.sectionTitle(sectionsViewItem.currentIndex);
                            startTimeTextField.text = CPlay.formatTime(sectionsRoot.video.playSectionsModel.sectionStartTime(sectionsViewItem.currentIndex));
                            endTimeTextField.text = CPlay.formatTime(sectionsRoot.video.playSectionsModel.sectionEndTime(sectionsViewItem.currentIndex));
                            eosComboBox.currentIndex = sectionsRoot.video.playSectionsModel.sectionEOSMode(sectionsViewItem.currentIndex);
                        }

                        ToolTip {
                            text: qsTr("Copy values from selected section")
                        }
                    }
                    Button {
                        icon.name: "pan-up-symbolic"

                        onClicked: {
                            sectionsRoot.moveMarked(-1);
                        }

                        ToolTip {
                            text: sectionsRoot.markedIndices.length > 0 ? qsTr("Move the %1 marked sections upwards").arg(sectionsRoot.markedIndices.length) : qsTr("Move selected section upwards")
                        }
                    }
                    Button {
                        icon.name: "pan-down-symbolic"

                        onClicked: {
                            sectionsRoot.moveMarked(1);
                        }

                        ToolTip {
                            text: sectionsRoot.markedIndices.length > 0 ? qsTr("Move the %1 marked sections downwards").arg(sectionsRoot.markedIndices.length) : qsTr("Move selected section downwards")
                        }
                    }
                    Button {
                        icon.name: "edit-reset"

                        onClicked: {
                            sectionsRoot.video.loadSection(-1);
                        }

                        ToolTip {
                            text: qsTr("Reset to full file")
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
        RowLayout {
            Rectangle {
                color: Kirigami.Theme.alternateBackgroundColor
                Layout.preferredHeight: 1
                Layout.preferredWidth: Kirigami.Units.gridUnit + 5
            }
            ToolButton {
                id: unloadSection
                focusPolicy: Qt.NoFocus
                hoverEnabled: sectionsViewItem.currentIndex !== -1
                icon.height: 24
                icon.name: sectionsViewItem.currentIndex !== -1 ? "drive-partition-symbolic" : "drive-multipartition-symbolic"
                icon.color: sectionsViewItem.currentIndex !== -1 ? "lime" : "red"
                text: ""

                onClicked: {
                    if(sectionsViewItem.currentIndex !== -1) {
                        sectionsRoot.video.loadSection(-1);
                    }
                }

                ToolTip {
                    text: sectionsViewItem.currentIndex !== -1 ? "Unload current selected section. Will not impact current playback." : ""
                }
            }
            Label {
                id: mediaTitle

                font.pointSize: 9
                text: qsTr("Sections")
            }
            Rectangle {
                Layout.fillWidth: true
                color: Kirigami.Theme.alternateBackgroundColor
                Layout.preferredHeight: 1
                Layout.preferredWidth: Kirigami.Units.gridUnit + 10
            }
            SaveCPlayFileButton {}
        }
    }
    Connections {
        function onFileLoaded() {
            sectionsViewItem.currentIndex = -1;
        }
        function onRewind() {
            sectionsRoot.video.loadSection(-1);
            sectionsViewItem.currentIndex = -1;
        }
        function onSectionLoaded(index) {
            sectionsViewItem.currentIndex = index;
        }

        target: sectionsRoot.hostWindow.video
    }
    // Marks are plain row indices, so any change to the rows drops them.
    // Added or moved rows are scrolled into view so it is clear where they ended up.
    Connections {
        function onRowsInserted(parent, first, last) {
            sectionsRoot.clearMarked();
            sectionsRoot.hostWindow.scrollToRowsLater(sectionsViewItem, first, last);
        }
        function onRowsRemoved() { sectionsRoot.clearMarked(); }
        function onRowsMoved(parent, start, end, destination, row) {
            if (!sectionsRoot.movingMarked)
                sectionsRoot.clearMarked();
            const first = sectionsRoot.hostWindow.movedRowsTarget(start, end, row);
            sectionsRoot.hostWindow.scrollToRowsLater(sectionsViewItem, first, first + end - start);
        }
        function onModelReset() { sectionsRoot.clearMarked(); }

        target: sectionsViewItem.model
    }
    ScrollView {
        id: sectionsScrollView

        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
        anchors.fill: parent
        anchors.topMargin: sectionsHeader.height + 5
        clip: true
        z: 20

        ListView {
            id: sectionsViewItem

            delegate: playSectionsItemCompact
            model: sectionsRoot.video.playSectionsModel
            spacing: 1
        }
    }
    Component {
        id: playSectionsItemCompact

        PlaySectionsItemCompact {
            id: rowDelegate
            panel: sectionsRoot
            highlighted: rowDelegate.index >= 0 && (sectionsRoot.markedIndices.length > 0
                         ? sectionsRoot.isMarked(rowDelegate.index) : sectionsViewItem.currentIndex === rowDelegate.index)

            onClicked: {
                sectionsRoot.hostWindow.removeShortcutTarget = "section";
                if (sectionsRoot.handleMarkClick(rowDelegate.index))
                    return;
                sectionsViewItem.currentIndex = rowDelegate.index;
            }
        }
    }
    Timer {
        id: scrollPositionTimer

        interval: 50
        repeat: true
        running: true

        onTriggered: {
            //setSectionsScrollPosition()
            scrollPositionTimer.stop();
        }
    }
}
