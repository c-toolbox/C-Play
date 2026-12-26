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
import QtQuick.Window

import org.kde.kirigami as Kirigami
import org.ctoolbox.cplay

// The shaders to choose from, by what they look like. The selected one moves in the panel at the
// right, on this computer only.
Kirigami.ApplicationWindow {
    id: root

    // The file in use, which is selected at first.
    property string currentFile: ""
    property string acceptText: qsTr("Use This Shader")
    property Window parentWindow: null

    readonly property var selected: grid.currentIndex >= 0 && library.count > 0 ? library.get(grid.currentIndex) : ({})
    readonly property bool readable: (selected.file ?? "") !== "" && selected.error === ""
    readonly property bool acceptable: readable && preview.error === ""

    readonly property list<int> gridKeys: [Qt.Key_Left, Qt.Key_Right, Qt.Key_Up, Qt.Key_Down, Qt.Key_Return, Qt.Key_Enter, Qt.Key_Escape]

    signal chosen(string file)

    function accept() {
        if (!acceptable)
            return;
        chosen(selected.file);
        close();
    }

    color: Kirigami.Theme.backgroundColor
    height: 640
    minimumHeight: 420
    minimumWidth: 700
    title: qsTr("Choose a Shader")
    transientParent: parentWindow
    visible: true
    width: 1020

    Component.onCompleted: {
        if (parentWindow) {
            x = Math.max(Screen.virtualX, parentWindow.x + (parentWindow.width - width) / 2);
            y = Math.max(Screen.virtualY + 40, parentWindow.y + (parentWindow.height - height) / 2);
        }
        grid.forceActiveFocus();
    }

    ShaderLibraryModel {
        id: library

        // Keeps the selection, or takes the first one.
        function select(file) {
            const row = library.indexOf(file);
            grid.currentIndex = row >= 0 ? row : (library.count > 0 ? 0 : -1);
            grid.positionViewAtIndex(Math.max(0, grid.currentIndex), GridView.Contain);
        }

        onModelAboutToBeReset: {
            if (root.selected.file)
                root.currentFile = root.selected.file;
        }
        onModelReset: Qt.callLater(library.select, root.currentFile)
    }

    CPlayFileDialog {
        id: folderDialog

        currentFolder: CPlay.pathToUrl(LocationSettings.shaderFileDialogLastLocation)
        parentWindow: root
        title: qsTr("Choose a folder with shaders")
        useFolder: true

        onAccepted: {
            library.addFolder(CPlay.urlToPath(folderDialog.selectedFolder));
            library.category = "";
            library.folder = library.folders[library.folders.length - 1];
        }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: Kirigami.Units.largeSpacing
        spacing: Kirigami.Units.largeSpacing

        RowLayout {
            Layout.fillWidth: true
            spacing: Kirigami.Units.smallSpacing

            TextField {
                id: searchField

                Layout.fillWidth: true
                placeholderText: qsTr("Search")

                Keys.onDownPressed: grid.forceActiveFocus()
                Keys.onEscapePressed: text !== "" ? clear() : root.close()
                Keys.onReturnPressed: root.accept()
                onTextChanged: library.search = text
            }
            ComboBox {
                id: categoryBox

                readonly property var entries: [
                    { text: qsTr("All shaders"), value: "" },
                    { text: qsTr("Pictures of their own"), value: ":pictures" },
                    { text: qsTr("Seamless loops"), value: ":loops" },
                    { text: qsTr("Effects on other layers"), value: ":effects" },
                    { text: qsTr("Follow the sound"), value: ":sound" }
                ].concat(library.categories.map(category => ({ text: category, value: category })))

                Layout.preferredWidth: Kirigami.Units.gridUnit * 11
                currentIndex: Math.max(0, entries.findIndex(entry => entry.value === library.category))
                focusPolicy: Qt.NoFocus
                model: entries
                textRole: "text"

                onActivated: index => library.category = entries[index].value
            }
            ComboBox {
                id: folderBox

                readonly property var entries: [{ text: qsTr("All folders"), value: "" }].concat(library.folders.map((folder, index) => ({
                    text: index === 0 ? qsTr("Shaders of C-Play") : folder.split("/").pop() || folder,
                    value: folder
                })))

                Layout.preferredWidth: Kirigami.Units.gridUnit * 10
                currentIndex: Math.max(0, entries.findIndex(entry => entry.value === library.folder))
                focusPolicy: Qt.NoFocus
                model: entries
                textRole: "text"

                onActivated: index => library.folder = entries[index].value

                ToolTip.text: library.folder
                ToolTip.visible: hovered && library.folder !== ""
            }
            ToolButton {
                focusPolicy: Qt.NoFocus
                icon.name: "list-add"

                onClicked: folderDialog.open()

                ToolTip.text: qsTr("Add a folder with shaders of your own. Its subfolders are included.")
                ToolTip.visible: hovered
            }
            ToolButton {
                enabled: library.folders.indexOf(library.folder) > 0
                focusPolicy: Qt.NoFocus
                icon.name: "list-remove"

                onClicked: library.removeFolder(library.folder)

                ToolTip.text: qsTr("Remove the chosen folder from this list. No files are deleted.")
                ToolTip.visible: hovered
            }
            ToolButton {
                focusPolicy: Qt.NoFocus
                icon.name: "view-refresh"

                onClicked: library.refresh()

                ToolTip.text: qsTr("Read the folders again")
                ToolTip.visible: hovered
            }
        }

        RowLayout {
            Layout.fillHeight: true
            Layout.fillWidth: true
            spacing: Kirigami.Units.largeSpacing

            GridView {
                id: grid

                readonly property int columns: Math.max(2, Math.floor((width - scrollBar.width) / (Kirigami.Units.gridUnit * 8)))

                Layout.fillHeight: true
                Layout.fillWidth: true
                boundsBehavior: Flickable.StopAtBounds
                cellHeight: cellWidth + Kirigami.Units.gridUnit * 1.4
                cellWidth: Math.floor((width - scrollBar.width) / columns)
                clip: true
                currentIndex: -1
                focus: true
                keyNavigationEnabled: true
                model: library

                onColumnsChanged: Qt.callLater(() => positionViewAtIndex(Math.max(0, currentIndex), GridView.Contain))

                Keys.onEnterPressed: root.accept()
                Keys.onEscapePressed: root.close()
                Keys.onReturnPressed: root.accept()
                ScrollBar.vertical: ScrollBar {
                    id: scrollBar

                    policy: grid.contentHeight > grid.height ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff
                }

                delegate: ItemDelegate {
                    id: card

                    required property int index
                    required property string file
                    required property string title
                    required property url picture
                    required property bool sound
                    required property string error
                    readonly property bool hasPicture: picture.toString() !== ""

                    focusPolicy: Qt.NoFocus
                    height: grid.cellHeight
                    highlighted: GridView.isCurrentItem
                    padding: Kirigami.Units.smallSpacing
                    text: title
                    width: grid.cellWidth

                    // The current card has the focus. Left and right are also shortcuts of the main
                    // window, where they change the slide.
                    Keys.onShortcutOverride: event => event.accepted = (event.modifiers & ~Qt.KeypadModifier) === 0 && root.gridKeys.includes(event.key)
                    onClicked: {
                        grid.currentIndex = index;
                        grid.forceActiveFocus();
                    }
                    onDoubleClicked: root.accept()

                    ToolTip.delay: 700
                    ToolTip.text: error
                    ToolTip.visible: hovered && error !== ""

                    contentItem: ColumnLayout {
                        spacing: Kirigami.Units.smallSpacing

                        Rectangle {
                            Layout.fillHeight: true
                            Layout.fillWidth: true
                            clip: true
                            color: "black"
                            radius: 3

                            Image {
                                anchors.fill: parent
                                asynchronous: true
                                fillMode: Image.PreserveAspectFit
                                mipmap: true
                                source: card.picture
                            }
                            // Files without a picture draw their own.
                            Loader {
                                active: !card.hasPicture && card.error === ""
                                anchors.fill: parent

                                sourceComponent: ShaderPreview {
                                    id: cardPreview

                                    file: card.file

                                    Kirigami.Icon {
                                        anchors.centerIn: parent
                                        height: Kirigami.Units.iconSizes.medium
                                        source: "dialog-warning"
                                        visible: cardPreview.error !== ""
                                        width: height
                                    }
                                }
                            }
                            Kirigami.Icon {
                                anchors.centerIn: parent
                                height: Kirigami.Units.iconSizes.medium
                                source: "dialog-warning"
                                visible: card.error !== ""
                                width: height
                            }
                            Kirigami.Icon {
                                anchors.margins: 3
                                anchors.right: parent.right
                                anchors.top: parent.top
                                color: "white"
                                height: Kirigami.Units.iconSizes.small
                                isMask: true
                                opacity: 0.8
                                source: "audio-volume-high"
                                visible: card.sound
                                width: height
                            }
                        }
                        Label {
                            Layout.fillWidth: true
                            color: card.highlighted ? Kirigami.Theme.highlightedTextColor : Kirigami.Theme.textColor
                            elide: Text.ElideRight
                            font.pointSize: 9
                            horizontalAlignment: Text.AlignHCenter
                            opacity: card.error === "" ? 1 : 0.6
                            text: card.title
                            textFormat: Text.PlainText
                        }
                    }
                }

                Label {
                    anchors.centerIn: parent
                    opacity: 0.7
                    text: library.loading ? qsTr("Reading the folders...")
                        : library.total === 0 ? qsTr("There are no shaders in these folders") : qsTr("No shader matches")
                    visible: grid.count === 0
                }
            }

            ColumnLayout {
                Layout.fillHeight: true
                Layout.fillWidth: false
                Layout.preferredWidth: Math.min(Kirigami.Units.gridUnit * 19, root.width * 0.42)
                spacing: Kirigami.Units.smallSpacing

                Rectangle {
                    Layout.fillWidth: true
                    Layout.maximumHeight: root.height * 0.54
                    Layout.preferredHeight: width
                    color: "black"
                    radius: 3

                    ShaderPreview {
                        id: preview

                        anchors.centerIn: parent
                        file: root.readable ? root.selected.file : ""
                        height: width
                        running: true
                        width: Math.min(parent.width, parent.height) - 6
                    }
                    BusyIndicator {
                        anchors.centerIn: parent
                        running: root.acceptable && !preview.ready
                    }
                    Label {
                        anchors.centerIn: parent
                        color: "white"
                        horizontalAlignment: Text.AlignHCenter
                        text: root.selected.error || preview.error
                        textFormat: Text.PlainText
                        visible: text !== ""
                        width: parent.width - 2 * Kirigami.Units.largeSpacing
                        wrapMode: Text.Wrap
                    }
                }
                // Scrolls when the window is small, so that the buttons below stay in it.
                ScrollView {
                    id: details

                    Layout.fillHeight: true
                    Layout.fillWidth: true
                    ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                    contentWidth: availableWidth

                    ColumnLayout {
                        spacing: Kirigami.Units.smallSpacing
                        width: details.availableWidth

                        Label {
                            Layout.fillWidth: true
                            Layout.topMargin: Kirigami.Units.smallSpacing
                            elide: Text.ElideRight
                            font.bold: true
                            font.pointSize: 13
                            text: root.selected.title ?? ""
                            textFormat: Text.PlainText
                        }
                        Label {
                            Layout.fillWidth: true
                            elide: Text.ElideRight
                            font.pointSize: 9
                            maximumLineCount: 6
                            text: root.selected.description ?? ""
                            textFormat: Text.PlainText
                            visible: text !== ""
                            wrapMode: Text.Wrap
                        }
                        Label {
                            Layout.fillWidth: true
                            font.pointSize: 9
                            opacity: 0.7
                            text: {
                                const lines = [];
                                if (root.selected.loop > 0)
                                    lines.push(qsTr("Loops without a seam, every %1 seconds.").arg(Math.round(root.selected.loop)));
                                if (root.selected.effect)
                                    lines.push(qsTr("An effect on other layers, here on an example picture."));
                                if (root.selected.sound)
                                    lines.push(qsTr("Follows the sound, here example music that you do not hear."));
                                return lines.join("\n");
                            }
                            visible: text !== ""
                            wrapMode: Text.Wrap
                        }
                        Label {
                            id: pathLabel

                            Layout.fillWidth: true
                            elide: Text.ElideMiddle
                            font.pointSize: 8
                            opacity: 0.6
                            text: root.selected.file ?? ""
                            textFormat: Text.PlainText

                            HoverHandler {
                                id: pathHover
                            }

                            ToolTip.text: text
                            ToolTip.visible: pathHover.hovered && truncated
                        }
                    }
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: Kirigami.Units.smallSpacing

            Label {
                Layout.fillWidth: true
                opacity: 0.7
                text: library.count === library.total ? qsTr("%1 shaders").arg(library.total)
                                                      : qsTr("%1 of %2 shaders").arg(library.count).arg(library.total)
            }
            Button {
                focusPolicy: Qt.NoFocus
                text: qsTr("Cancel")

                onClicked: root.close()
            }
            Button {
                enabled: root.acceptable
                focusPolicy: Qt.NoFocus
                highlighted: true
                text: root.acceptText

                onClicked: root.accept()
            }
        }
    }
}
