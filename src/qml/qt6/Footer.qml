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

import org.ctoolbox.cplay

ToolBar {
    id: root

    required property Main hostWindow

    property alias footerRow: footerRow
    property alias playPauseButton: playPauseButton
    property alias progressBar: progressBar
    property alias timeInfo: timeInfo

    anchors.bottom: parent.bottom
    anchors.left: parent.left
    anchors.right: parent.right
    hoverEnabled: true
    padding: 5
    position: ToolBar.Footer
    visible: UserInterfaceSettings.showFooter && !root.hostWindow.hideUI

    Component {
        id: toggleSectionsButton

        ToolButton {
            action: root.hostWindow.playerActions.toggleSectionsAction
        }
    }
    Component {
        id: togglePlaylistButton

        ToolButton {
            action: root.hostWindow.playerActions.togglePlaylistAction
        }
    }
    Component {
        id: toggleSlidesButton

        ToolButton {
            action: root.hostWindow.playerActions.toggleSlidesAction
        }
    }
    Component {
        id: toggleLayersButton

        ToolButton {
            action: root.hostWindow.playerActions.toggleLayersAction
        }
    }
    RowLayout {
        id: footerRow

        anchors.fill: parent

        Loader {
            sourceComponent: togglePlaylistButton
            visible: PlaylistSettings.position === "left"
        }
        Loader {
            sourceComponent: toggleSectionsButton
            visible: PlaylistSettings.position === "left"
        }
        Loader {
            sourceComponent: toggleSlidesButton
            visible: PlaylistSettings.position === "right"
        }
        Loader {
            sourceComponent: toggleLayersButton
            visible: PlaylistSettings.position === "right"
        }
        ToolButton {
            id: playPauseButton

            action: root.hostWindow.playerActions.playPauseAction
            focusPolicy: Qt.NoFocus
            icon.name: "media-playback-start"
            text: ""

            ToolTip {
                id: playPauseButtonToolTip

                text: root.hostWindow.video.pause ? qsTr("Start Playback") : qsTr("Pause Playback")
            }
        }
        HProgressBar {
            id: progressBar

            Layout.fillWidth: true
            fadeToActive: root.hostWindow.video.fadeToHereActive
            fadeToEnabled: true
            to: root.hostWindow.video.duration

            onFadeToRequested: time => root.hostWindow.video.fadeToPosition(time)
            onPressedChanged: {
                if (pressed) {
                    seekStarted = true;
                } else {
                    root.hostWindow.video.pause = true;
                    root.hostWindow.video.position = value;
                    seekStarted = false;
                }
            }
            onToChanged: value = root.hostWindow.video.position

            Connections {
                function onFileLoaded() {
                    // What mpv opened; seek previews are only made of local files.
                    const path = root.hostWindow.video.getProperty("path");
                    progressBar.previewFile = path ? String(path) : "";
                    progressBar.sectionIndicator.startPosition = -1;
                    progressBar.sectionIndicator.endPosition = -1;

                    var idx = root.hostWindow.video.playlistModel.getPlayingVideo();
                    if (idx >= 0) {
                        let useStart = root.hostWindow.video.playlistModel.useListFileStartTime(idx);
                        let useEnd = root.hostWindow.video.playlistModel.useListFileEndTime(idx);
                        if (useStart || useEnd) {
                            progressBar.sectionIndicator.startPosition = useStart ? root.hostWindow.video.playlistModel.listFileStartTime(idx) : 0;
                            progressBar.sectionIndicator.endPosition = useEnd ? root.hostWindow.video.playlistModel.listFileEndTime(idx) : -1;
                        }
                    }
                }
                function onPositionChanged() {
                    if (!progressBar.seekStarted) {
                        progressBar.value = root.hostWindow.video.position;
                    }
                }
                function onRewind() {
                    progressBar.sectionIndicator.startPosition = -1;
                    progressBar.sectionIndicator.endPosition = -1;

                    var idx = root.hostWindow.video.playlistModel.getPlayingVideo();
                    if (idx >= 0) {
                        let useStart = root.hostWindow.video.playlistModel.useListFileStartTime(idx);
                        let useEnd = root.hostWindow.video.playlistModel.useListFileEndTime(idx);
                        if (useStart || useEnd) {
                            progressBar.sectionIndicator.startPosition = useStart ? root.hostWindow.video.playlistModel.listFileStartTime(idx) : 0;
                            progressBar.sectionIndicator.endPosition = useEnd ? root.hostWindow.video.playlistModel.listFileEndTime(idx) : -1;
                        }
                    }
                }
                function onSectionLoaded(sectionIdx) {
                    progressBar.sectionIndicator.startPosition = root.hostWindow.video.playSectionsModel.sectionStartTime(sectionIdx);
                    progressBar.sectionIndicator.endPosition = root.hostWindow.video.playSectionsModel.sectionEndTime(sectionIdx);
                }

                target: root.hostWindow.video
            }
        }
        ToolButton {
            id: rewindButton

            focusPolicy: Qt.NoFocus
            icon.name: "media-playback-stop"
            text: ""

            onClicked: {
                root.hostWindow.video.performRewind();
            }

            ToolTip {
                id: rewindButtonToolTip

                text: PlaybackSettings.fadeDownBeforeRewind ? qsTr("Fade down then stop/rewind") : qsTr("Stop/rewind")
            }
        }
        LabelWithTooltip {
            id: timeInfo

            alwaysShowToolTip: true
            font.pointSize: 9
            fontSizeMode: Text.Fit
            horizontalAlignment: Qt.AlignHCenter
            text: CPlay.formatTime(root.hostWindow.video.position) + " / " + CPlay.formatTime(root.hostWindow.video.duration)
            toolTipFontSize: timeInfo.font.pointSize + 2
            toolTipText: qsTr("Remaining: ") + CPlay.formatTime(root.hostWindow.video.remaining)
        }
        Loader {
            sourceComponent: togglePlaylistButton
            visible: PlaylistSettings.position === "right"
        }
        Loader {
            sourceComponent: toggleSectionsButton
            visible: PlaylistSettings.position === "right"
        }
        Loader {
            sourceComponent: toggleSlidesButton
            visible: PlaylistSettings.position === "left"
        }
        Loader {
            sourceComponent: toggleLayersButton
            visible: PlaylistSettings.position === "left"
        }
    }
}
