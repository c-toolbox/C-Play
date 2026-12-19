/*
 * SPDX-FileCopyrightText:
 * 2021-2026 Erik Sunden <eriksunden85@gmail.com>
 * 2020 George Florea Bănuș <georgefb899@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

import QtQuick
import QtQuick.Layouts
import QtQuick.Controls

import org.kde.kirigami as Kirigami
import org.ctoolbox.cplay

SettingsBasePage {
    id: root

    CPlayFileDialog {
        id: playlistToLoadOnStartupDialog

        parentWindow: root.Window.window
        fileMode: CPlayFileDialog.OpenFile
        currentFolder: LocationSettings.cPlayFileLocation !== "" ? CPlay.pathToUrl(LocationSettings.cPlayFileLocation) : CPlay.pathToUrl(LocationSettings.fileDialogLastLocation)
        nameFilters: ["C-Play playlist (*.cplaylist)", "C-Play file (*.cplayfile)", "Uniview playlist (*.playlist)"]
        title: "Choose playlist (or cplayfile) to load on startup"

        onAccepted: {
            var filePath = CPlay.player.returnRelativeOrAbsolutePath(playlistToLoadOnStartupDialog.selectedFile.toString());
            PlaylistSettings.playlistToLoadOnStartup = filePath;
            PlaylistSettings.save();
            root.video.focus = true;
        }
        onRejected: root.video.focus = true
    }
    GridLayout {
        id: content

        columns: 2

        SettingsHeader {
            Layout.columnSpan: 2
            Layout.fillWidth: true
            text: qsTr("Playlist settings")
        }
        Label {
            text: qsTr("Playlist/file to load on startup:")
        }
        RowLayout {
            Layout.fillWidth: true

            TextField {
                id: playlistToLoadOnStartupText

                placeholderText: "Path to playlist"
                text: PlaylistSettings.playlistToLoadOnStartup

                onEditingFinished: {
                    PlaylistSettings.playlistToLoadOnStartup = text;
                    PlaylistSettings.save();
                }

                ToolTip {
                    text: qsTr("Path to playlist")
                }
            }
            ToolButton {
                id: playlistToLoadOnStartupButton

                focusPolicy: Qt.NoFocus
                icon.height: 16
                icon.name: "document-open"
                text: ""

                onClicked: {
                    playlistToLoadOnStartupDialog.open();
                }
            }
            ToolButton {
                id: playlistToLoadOnStartupClearButton

                focusPolicy: Qt.NoFocus
                icon.height: 16
                icon.name: "edit-clear"
                text: ""

                onClicked: {
                    playlistToLoadOnStartupText.text = "";
                    PlaylistSettings.playlistToLoadOnStartup = "";
                    PlaylistSettings.save();
                }

                ToolTip {
                    text: qsTr("Clear path")
                }
            }
        }
        Item {
            Layout.preferredHeight: 1
            Layout.preferredWidth: 1
        }
        Label {
            font.italic: true
            text: qsTr("Command line argument \"--loadfile\" overrides above path.")
        }
        
        Label {
            Layout.alignment: Qt.AlignRight
            text: qsTr("Show playlist view:")
        }
        ComboBox {
            id: playlistViewVisibilityAtStartupComboBox

            enabled: true
            textRole: "mode"

            model: ListModel {
                id: playlistViewVisibilityAtStartup

                ListElement {
                    mode: "Show on playlist load"
                    value: 0
                }
                ListElement {
                    mode: "Show always at startup"
                    value: 1
                }
                ListElement {
                    mode: "Hide at startup"
                    value: 2
                }
            }

            Component.onCompleted: {
                for (let i = 0; i < playlistViewVisibilityAtStartup.count; ++i) {
                    if (playlistViewVisibilityAtStartup.get(i).value === PlaylistSettings.playlistViewVisibilityAtStartup) {
                        currentIndex = i;
                        break;
                    }
                }
            }
            onActivated: function(index) {
                PlaylistSettings.playlistViewVisibilityAtStartup = model.get(index).value;
                PlaylistSettings.save();
            }
        }

        Label {
            Layout.alignment: Qt.AlignRight
            text: qsTr("Show play sections view:")
        }
        ComboBox {
            id: playSectionsViewVisibilityAtStartupComboBox

            enabled: true
            textRole: "mode"

            model: ListModel {
                id: playSectionsViewVisibilityAtStartup

                ListElement {
                    mode: "Show on playlist load"
                    value: 0
                }
                ListElement {
                    mode: "Show always at startup"
                    value: 1
                }
                ListElement {
                    mode: "Hide at startup"
                    value: 2
                }
            }

            Component.onCompleted: {
                for (let i = 0; i < playSectionsViewVisibilityAtStartup.count; ++i) {
                    if (playSectionsViewVisibilityAtStartup.get(i).value === PlaylistSettings.playSectionsViewVisibilityAtStartup) {
                        currentIndex = i;
                        break;
                    }
                }
            }
            onActivated: function(index) {
                PlaylistSettings.playSectionsViewVisibilityAtStartup = model.get(index).value;
                PlaylistSettings.save();
            }
        }
        
        Label {
            Layout.alignment: Qt.AlignRight
            text: qsTr("Position")
        }
        ComboBox {
            textRole: "key"

            model: ListModel {
                ListElement {
                    key: "Left"
                    value: "left"
                }
                ListElement {
                    key: "Right"
                    value: "right"
                }
            }

            Component.onCompleted: {
                for (let i = 0; i < model.count; ++i) {
                    if (model.get(i).value === PlaylistSettings.position) {
                        currentIndex = i;
                        break;
                    }
                }
            }
            onActivated: function(index) {
                PlaylistSettings.position = model.get(index).value;
                PlaylistSettings.save();
                root.hostWindow.playlistPanel.position = model.get(index).value;
            }
        }
        Item {
            Layout.preferredHeight: 1
            Layout.preferredWidth: 1
        }
        CheckBox {
            checked: PlaylistSettings.autoPlayOnLoad
            text: qsTr("Auto-play videos in playlist (at startup)")

            onCheckStateChanged: {
                PlaylistSettings.autoPlayOnLoad = checked;
                PlaylistSettings.save();
            }
        }
        Item {
            Layout.preferredHeight: 1
            Layout.preferredWidth: 1
        }
        Label {
            font.italic: true
            text: qsTr("Runtime auto-play ON/OFF is available in the playlist widget")
        }
        Item {
            Layout.preferredHeight: 1
            Layout.preferredWidth: 1
        }
        CheckBox {
            checked: PlaylistSettings.autoPlayNext
            text: qsTr("Also auto-play when (continue to next)")

            onCheckStateChanged: {
                PlaylistSettings.autoPlayNext = checked;
                PlaylistSettings.save();
            }
        }
        Label {
            text: qsTr("Autoplay after certain seconds:")
        }
        RowLayout {
            DeferredSpinBox {
                id: autoPlayWaitime

                enabled: PlaylistSettings.autoPlayNext
                from: 0
                to: 10
                value: PlaylistSettings.autoPlayAfterTime

                onValueChanged: {
                    PlaylistSettings.autoPlayAfterTime = value;
                    PlaylistSettings.save();
                }
            }
            LabelWithTooltip {
                Layout.fillWidth: true
                elide: Text.ElideRight
                text: {
                    qsTr("s = Plays next file (if continue to next) in %1 seconds").arg(Number((autoPlayWaitime.value * 1.0)).toFixed(3));
                }
            }
        }
        Item {
            Layout.preferredHeight: 1
            Layout.preferredWidth: 1
        }
        CheckBox {
            checked: PlaylistSettings.repeat
            text: qsTr("Repeat playlist (when continue to next is selected)")

            onCheckStateChanged: {
                PlaylistSettings.repeat = checked;
                PlaylistSettings.save();
            }
        }
        Item {
            Layout.preferredHeight: 1
            Layout.preferredWidth: 1
        }
        CheckBox {
            checked: PlaylistSettings.loadSiblings
            text: qsTr("Auto load videos from same folder")

            onCheckStateChanged: {
                PlaylistSettings.loadSiblings = checked;
                PlaylistSettings.save();
            }
        }
        Item {
            Layout.preferredHeight: 1
            Layout.preferredWidth: 1
        }
        CheckBox {
            checked: PlaylistSettings.showMediaTitle
            text: qsTr("Show media title instead of file name")

            onCheckStateChanged: {
                PlaylistSettings.showMediaTitle = checked;
                PlaylistSettings.save();
            }
        }
        Item {
            Layout.preferredHeight: 1
            Layout.preferredWidth: 1
        }
        CheckBox {
            checked: PlaylistSettings.showRowNumber
            text: qsTr("Show row number")

            onCheckStateChanged: {
                PlaylistSettings.showRowNumber = checked;
                PlaylistSettings.save();
            }
        }
        Item {
            Layout.preferredHeight: Kirigami.Units.gridUnit
            Layout.preferredWidth: Kirigami.Units.gridUnit
        }
    }
}
