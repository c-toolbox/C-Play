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
import QtQml.Models

import org.kde.kirigami as Kirigami
import org.ctoolbox.cplay

import "Menus"
import "Components/WindowHelpers.js" as WindowHelpers

ToolBar {
    id: root
    required property Main hostWindow
    readonly property MpvVideo video: hostWindow.video

    property var audioTracks

    position: ToolBar.Header
    visible: UserInterfaceSettings.showHeader && !root.hostWindow.hideUI

    RowLayout {
        id: headerRow

        width: parent.width

        ToolButton {
            action: root.hostWindow.playerActions.openAction
            focusPolicy: Qt.NoFocus
            display: Window.width < 1600 ? AbstractButton.IconOnly : AbstractButton.TextBesideIcon

            ToolTip {
                text: "Open a any media file, as well as C-Play specific files such as *.cplayfile, *.cplaylist or *.cplaypres."
            }
        }
        ToolButton {
            id: saveAsCPlayFileActionButton

            action: root.hostWindow.playerActions.saveAsCPlayFileAction
            enabled: false
            focusPolicy: Qt.NoFocus
            display: Window.width < 1600 ? AbstractButton.IconOnly : AbstractButton.TextBesideIcon

            ToolTip {
                text: "Save current media and settings as a *.cplayfile"
            }
        }
        Connections {
            function onCurrentEditItemChanged() {
                saveAsCPlayFileActionButton.enabled = !root.video.playSectionsModel.isEmpty();
                root.hostWindow.playerActions.saveAsCPlayFileAction.enabled = !root.video.playSectionsModel.isEmpty();
            }

            target: root.video.playSectionsModel
        }
        ToolButton {
            focusPolicy: Qt.NoFocus
            icon.color: root.video.audioTracksModel.countTracks() > 0 ? "lime" : "crimson"
            icon.name: "new-audio-alarm"
            text: qsTr("Audio File")
            display: Window.width < 1600 ? AbstractButton.IconOnly : AbstractButton.TextBesideIcon

            onClicked: {
                if (audioMenuInstantiator.model === 0) {
                    audioMenuInstantiator.model = root.video.audioTracksModel;
                }
                audioMenu.visible = !audioMenu.visible;
            }

            ToolTip {
                text: "Choose the audio track/file that was loaded with the media."
            }
            Menu {
                id: audioMenu

                y: parent.height

                Instantiator {
                    id: audioMenuInstantiator

                    model: 0

                    delegate: MenuItem {
                        id: audioMenuItem
                        required property var model

                        checkable: true
                        checked: audioMenuItem.model.id === root.video.audioId
                        text: audioMenuItem.model.text

                        onTriggered: root.video.audioId = audioMenuItem.model.id
                    }

                    onObjectAdded: function(index, object) { audioMenu.insertItem(index, object) }
                    onObjectRemoved: function(index, object) { audioMenu.removeItem(object) }
                }
            }
        }
        ToolButton {
            id: mute

            action: root.hostWindow.playerActions.muteAction
            focusPolicy: Qt.NoFocus
            text: ""

            ToolTip {
                text: root.hostWindow.playerActions.muteAction.text
            }
        }
        PropertyAnimation {
            id: volume_fade_down_animation

            duration: PlaybackSettings.fadeDuration
            property: "value"
            target: volumeSlider
            to: 0
        }
        ToolButton {
            id: fade_volume_down

            enabled: root.video.volume !== 0
            focusPolicy: Qt.NoFocus
            icon.name: "audio-volume-low"

            onClicked: {
                root.video.cancelFadeToHere();
                if (!volume_fade_down_animation.running && root.video.volume > 0) {
                    volume_fade_up_animation.to = root.video.volume;
                    volume_fade_down_animation.start();
                    if (root.video.syncVolumeVisibilityFading && !visibility_fade_out_animation.running) {
                        visibility_fade_out_animation.start();
                    }
                }
            }

            ToolTip {
                text: "Fade volume down to 0"
            }
        }
        VolumeSlider {
            id: volumeSlider

            onPressedChanged: {
                if (pressed)
                    root.video.cancelFadeToHere();
            }
            onValueChanged: {
                if (value.toFixed(0) !== root.video.volume) {
                    root.video.volume = value.toFixed(0);
                }
            }
            Component.onCompleted: {
                volumeSlider.value = root.video.volume
            }
        }
        PropertyAnimation {
            id: volume_fade_up_animation

            duration: PlaybackSettings.fadeDuration
            property: "value"
            target: volumeSlider
            to: 100

            onFinished: {
                volume_fade_up_animation.to = 100;
            }
        }
        ToolButton {
            id: fade_volume_up

            enabled: root.video.volume !== 100
            focusPolicy: Qt.NoFocus
            icon.name: "audio-volume-high"

            onClicked: {
                root.video.cancelFadeToHere();
                if (!volume_fade_up_animation.running && root.video.volume < 100) {
                    volume_fade_up_animation.start();
                    if (root.video.syncVolumeVisibilityFading && !visibility_fade_in_animation.running) {
                        visibility_fade_in_animation.start();
                    }
                }
            }

            ToolTip {
                text: "Fade volume up to previous highest level"
            }
        }
        ToolButton {
            id: faiMenuButton

            focusPolicy: Qt.NoFocus
            icon.name: "media-repeat-none"

            onClicked: {
                faiMenu.visible = !faiMenu.visible;
            }

            ToolTip {
                id: faiToolTip

                text: "Sync audio+image fading: No"
            }
            Menu {
                id: faiMenu

                y: parent.height

                MenuSeparator {
                }
                ButtonGroup {
                    buttons: columnFAI.children
                }
                Column {
                    id: columnFAI

                    RadioButton {
                        id: fai_no_fade_sync

                        Component.onCompleted: checked = !root.video.syncVolumeVisibilityFading
                        text: qsTr("Do not sync volume and visibility fading")

                        onCheckedChanged: {
                            if (checked) {
                                faiMenuButton.icon.name = "media-repeat-none";
                                faiToolTip.text = "Sync volume+visibility fading: No";
                                if(root.video.syncVolumeVisibilityFading)
                                    root.video.syncVolumeVisibilityFading = false;
                            }
                        }
                        onClicked: {}
                    }
                    RadioButton {
                        id: fai_fade_sync

                        Component.onCompleted: checked = root.video.syncVolumeVisibilityFading
                        text: qsTr("Sync volume+visibility fading")

                        onCheckedChanged: {
                            if (checked) {
                                faiMenuButton.icon.name = "media-playlist-repeat";
                                faiToolTip.text = "Sync audio+image fading: Yes";
                                if(!root.video.syncVolumeVisibilityFading)
                                    root.video.syncVolumeVisibilityFading = true;
                            }
                        }
                        onClicked: {}
                    }
                }
            }
        }
        PropertyAnimation {
            id: visibility_fade_out_animation

            duration: PlaybackSettings.fadeDuration
            property: "value"
            target: visibilitySlider
            to: 0
        }
        ToolButton {
            id: fade_image_out

            enabled: root.video.visibility !== 0
            focusPolicy: Qt.NoFocus
            icon.name: "view-hidden"

            onClicked: {
                root.video.cancelFadeToHere();
                if (!visibility_fade_out_animation.running) {
                    visibility_fade_out_animation.start();
                    if (root.video.syncVolumeVisibilityFading && !volume_fade_down_animation.running && root.video.volume > 0) {
                        volume_fade_up_animation.to = root.video.volume;
                        volume_fade_down_animation.start();
                    }
                }
            }

            ToolTip {
                text: "Fade media visibility down to 0."
            }
        }
        VisibilitySlider {
            id: visibilitySlider

            onPressedChanged: {
                if (pressed)
                    root.video.cancelFadeToHere();
            }
            onValueChanged: {
                if (value.toFixed(0) !== root.video.visibility) {
                    root.video.visibility = value.toFixed(0);
                }
            }
            Component.onCompleted: {
                visibilitySlider.value = root.video.visibility
            }
        }
        PropertyAnimation {
            id: visibility_fade_in_animation

            duration: PlaybackSettings.fadeDuration
            property: "value"
            target: visibilitySlider
            to: 100
        }
        ToolButton {
            id: fade_image_in

            enabled: root.video.visibility !== 100
            focusPolicy: Qt.NoFocus
            icon.name: "view-visible"

            onClicked: {
                root.video.cancelFadeToHere();
                if (!visibility_fade_in_animation.running) {
                    visibility_fade_in_animation.start();
                    if (root.video.syncVolumeVisibilityFading && !volume_fade_up_animation.running && root.video.volume < 100) {
                        volume_fade_up_animation.start();
                    }
                }
            }

            ToolTip {
                text: "Fade media visibility up to 100."
            }
        }
        Connections {
            function onVisibilityChanged() {
                if (visibilitySlider.value.toFixed(0) !== root.video.visibility) {
                    visibilitySlider.value = root.video.visibility;
                }
            }
            function onVolumeChanged() {
                if (volumeSlider.value.toFixed(0) !== root.video.volume) {
                    volumeSlider.value = root.video.volume;
                }
            }
            function onSyncVolumeVisibilityFadingChanged() {  
                if (root.video.syncVolumeVisibilityFading && !fai_fade_sync.checked) {
                    fai_fade_sync.checked = true;
                } 
                else if (!root.video.syncVolumeVisibilityFading && !fai_no_fade_sync.checked) {
                    fai_no_fade_sync.checked = true;
                }
            }
            function onFadeToHereStarted() {
                // Fade to here fades the picture and volume itself.
                volume_fade_down_animation.stop();
                volume_fade_up_animation.stop();
                visibility_fade_out_animation.stop();
                visibility_fade_in_animation.stop();
            }
            function onFadeImageDown() {
                fade_image_out.clicked();
            }
            function onFadeImageUp() {
                fade_image_in.clicked();
            }
            function onFadeVolumeDown() {
                fade_volume_down.clicked();
            }
            function onFadeVolumeUp() {
                fade_volume_up.clicked();
            }

            target: root.hostWindow.video
        }
        ToolButton {
            id: imageMenuButton

            focusPolicy: Qt.NoFocus
            icon.name: "layer-visible-off"
            text: qsTr("Bg/Fg images")
            display: Window.width < 1600 ? AbstractButton.IconOnly : AbstractButton.TextBesideIcon

            onClicked: {
                imageMenu.visible = !imageMenu.visible;
            }

            ToolTip {
                id: imageToolTip

                text: "Background OFF and Foreground image OFF"
            }
            Menu {
                id: imageMenu

                y: parent.height

                // Updates the menu button icon and tooltip from the foreground and background state
                function updateImageButton() {
                    const foregroundOn = CPlay.player.foregroundVisibility() === 1;
                    const backgroundOn = CPlay.player.backgroundVisibility() === 1;
                    if (backgroundOn && foregroundOn)
                        imageMenuButton.icon.name = "layer-visible-on";
                    else if (backgroundOn)
                        imageMenuButton.icon.name = "layer-bottom-icon";
                    else if (foregroundOn)
                        imageMenuButton.icon.name = "layer-top-icon";
                    else
                        imageMenuButton.icon.name = "layer-visible-off";
                    const backgroundText = !backgroundOn ? "Background OFF"
                                         : CPlay.player.backgroundMode() === 1 ? "Background color ON"
                                         : "Background image ON";
                    imageToolTip.text = backgroundText + " and Foreground image " + (foregroundOn ? "ON" : "OFF");
                }

                MenuSeparator {
                }
                ButtonGroup {
                    buttons: columnForeground.children
                }
                Column {
                    id: columnForeground

                    RadioButton {
                        id: foreground_visible

                        checked: false
                        text: qsTr("Show foreground image")

                        onCheckedChanged: {
                            if (checked) {
                                CPlay.player.setForegroundVisibility(1);
                                imageMenu.updateImageButton();
                            }
                        }
                        onClicked: {}

                        Connections {
                            function onForegroundVisibilityChanged() {
                                foreground_visible.checked = (CPlay.player.foregroundVisibility() === 1);
                            }

                            target: CPlay.player
                        }
                    }
                    RadioButton {
                        id: foreground_not_visible

                        checked: true
                        text: qsTr("Hide foreground image")

                        onCheckedChanged: {
                            if (checked) {
                                CPlay.player.setForegroundVisibility(0);
                                imageMenu.updateImageButton();
                            }
                        }
                        onClicked: {}

                        Connections {
                            function onForegroundVisibilityChanged() {
                                foreground_not_visible.checked = (CPlay.player.foregroundVisibility() === 0);
                            }

                            target: CPlay.player
                        }
                    }
                }
                MenuSeparator {
                }
                ButtonGroup {
                    buttons: columnBackground.children
                }
                Column {
                    id: columnBackground

                    RadioButton {
                        id: background_image_visible

                        checked: false
                        text: qsTr("Show background image when video is not visible")

                        onCheckedChanged: {
                            if (checked) {
                                if (CPlay.player.backgroundMode() !== 0)
                                    CPlay.player.setBackgroundMode(0);
                                CPlay.player.setBackgroundVisibility(1);
                                imageMenu.updateImageButton();
                            }
                        }
                        onClicked: {}

                        Connections {
                            function onBackgroundVisibilityChanged() {
                                background_image_visible.checked = (CPlay.player.backgroundVisibility() === 1 && CPlay.player.backgroundMode() === 0);
                            }
                            function onBackgroundModeChanged() {
                                background_image_visible.checked = (CPlay.player.backgroundVisibility() === 1 && CPlay.player.backgroundMode() === 0);
                            }

                            target: CPlay.player
                        }
                    }
                    RadioButton {
                        id: background_color_visible

                        checked: false
                        text: qsTr("Show background color when video is not visible")

                        onCheckedChanged: {
                            if (checked) {
                                if (CPlay.player.backgroundMode() !== 1)
                                    CPlay.player.setBackgroundMode(1);
                                CPlay.player.setBackgroundVisibility(1);
                                imageMenu.updateImageButton();
                            }
                        }
                        onClicked: {}

                        Connections {
                            function onBackgroundVisibilityChanged() {
                                background_color_visible.checked = (CPlay.player.backgroundVisibility() === 1 && CPlay.player.backgroundMode() === 1);
                            }
                            function onBackgroundModeChanged() {
                                background_color_visible.checked = (CPlay.player.backgroundVisibility() === 1 && CPlay.player.backgroundMode() === 1);
                            }

                            target: CPlay.player
                        }
                    }
                    RadioButton {
                        id: background_not_visible

                        checked: true
                        text: qsTr("Do NOT show background when video is not visible")

                        onCheckedChanged: {
                            if (checked) {
                                CPlay.player.setBackgroundVisibility(0);
                                imageMenu.updateImageButton();
                            }
                        }
                        onClicked: {}

                        Connections {
                            function onBackgroundVisibilityChanged() {
                                background_not_visible.checked = (CPlay.player.backgroundVisibility() === 0);
                            }

                            target: CPlay.player
                        }
                    }
                }
                MenuSeparator {
                }
                Column {
                    id: columnViewOnMaster

                    RadioButton {
                        id: show_same_as_nodes

                        checked: true
                        text: qsTr("On master: Same view as nodes")

                        onCheckedChanged: {
                            if (checked) {
                                CPlay.player.setViewModeOnMaster(0);
                            }
                        }
                        onClicked: {}
                    }
                    RadioButton {
                        id: media_only

                        checked: false
                        text: qsTr("On master: Show media and Hide background")

                        onCheckedChanged: {
                            if (checked) {
                                CPlay.player.setViewModeOnMaster(1);
                            }
                        }
                        onClicked: {}
                    }
                    RadioButton {
                        id: background_only

                        checked: false
                        text: qsTr("On master: Show background and Hide media")

                        onCheckedChanged: {
                            if (checked) {
                                CPlay.player.setViewModeOnMaster(2);
                            }
                        }
                        onClicked: {}
                    }
                }
            }
        }
        ToolSeparator {
            id: playbackSeparator
            bottomPadding: vertical ? 2 : 10
            padding: vertical ? 10 : 2
            topPadding: vertical ? 2 : 10

            contentItem: Rectangle {
                color: Kirigami.Theme.textColor
                implicitHeight: playbackSeparator.vertical ? 24 : 1
                implicitWidth: playbackSeparator.vertical ? 1 : 24
            }
        }
        ToolButton {
            id: eofMenuButton

            focusPolicy: Qt.NoFocus
            icon.name: CPlay.player.rewindMediaOnEOF() ? "media-playback-stop" : "media-playback-pause"
            implicitWidth: Window.width < 1600 ? 40 : 100
            text: CPlay.player.rewindMediaOnEOF() ? qsTr("EOF: Stop") : qsTr("EOF: Pause")
            display: Window.width < 1600 ? AbstractButton.IconOnly : AbstractButton.TextBesideIcon

            onClicked: {
                eofMenu.visible = !eofMenu.visible;
            }

            ToolTip {
                text: "\"End of file\" mode for current media."
            }
            Connections {
                function updateEofButton(mode) {
                    if (mode === 1) {
                        eofMenuButton.text = qsTr("EOF: Next ");
                        eofMenuButton.icon.name = "go-next";
                    } else if (mode === 2) {
                        eofMenuButton.text = qsTr("EOF: Loop ");
                        eofMenuButton.icon.name = "media-playlist-repeat";
                    } else if (CPlay.player.rewindMediaOnEOF()) {
                        eofMenuButton.text = qsTr("EOF: Stop");
                        eofMenuButton.icon.name = "media-playback-stop";
                    } else {
                        eofMenuButton.text = qsTr("EOF: Pause");
                        eofMenuButton.icon.name = "media-playback-pause";
                    }
                }

                function onFileLoaded() {
                    const eofMode = root.video.playlistModel.eofMode(root.video.playlistModel.getPlayingVideo());
                    if (eofMode === -1) {
                        // Default setting says "use current" — keep the active EOF mode, only refresh the button state
                        updateEofButton(root.video.eofMode);
                    } else if (eofMode === 1 && root.hostWindow.playlistPanel.playlistView.count > 1) {
                        //Continue
                        root.video.eofMode = 1;
                        updateEofButton(1);
                    } else if (eofMode === 2) {
                        //Loop
                        root.video.eofMode = 2;
                        updateEofButton(2);
                    } else {
                        //Pause
                        root.video.eofMode = 0;
                        updateEofButton(0);
                    }
                }

                target: root.hostWindow.video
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

                        // Bind to the live EOF mode so that programmatic changes (e.g. a new media file load) keep the menu in sync
                        checked: root.video.eofMode === 0
                        text: qsTr("EOF: Pause (Or Stop, see below)")

                        onClicked: {
                            root.video.eofMode = 0;
                            if (CPlay.player.rewindMediaOnEOF()) {
                                eofMenuButton.text = qsTr("EOF: Stop");
                                eofMenuButton.icon.name = "media-playback-stop";
                            } else {
                                eofMenuButton.text = qsTr("EOF: Pause");
                                eofMenuButton.icon.name = "media-playback-pause";
                            }
                        }
                    }
                    RadioButton {
                        id: eof_next

                        checked: root.video.eofMode === 1
                        enabled: (root.hostWindow.playlistPanel.playlistView.count > 1)
                        text: qsTr("EOF: Next ")

                        onClicked: {
                            root.video.eofMode = 1;
                            eofMenuButton.text = qsTr("EOF: Next");
                            eofMenuButton.icon.name = "go-next";
                        }
                    }
                    RadioButton {
                        id: eof_loop

                        checked: root.video.eofMode === 2
                        text: qsTr("EOF: Loop ")

                        onClicked: {
                            root.video.eofMode = 2;
                            eofMenuButton.text = qsTr("EOF: Loop");
                            eofMenuButton.icon.name = "media-playlist-repeat";
                        }
                    }
                }
                MenuSeparator {
                }
                Column {
                    id: columeFadeOnPauseEOF

                    RadioButton {
                        id: do_not_rewind_on_eof

                        checked: !CPlay.player.rewindMediaOnEOF()
                        text: qsTr("EOF-Pause: Only pause media.")

                        onClicked: {
                            if (checked) {
                                CPlay.player.setRewindMediaOnEOF(false);
                                if (root.video.eofMode === 0) {
                                    eofMenuButton.text = qsTr("EOF: Pause");
                                    eofMenuButton.icon.name = "media-playback-pause";
                                }
                            }
                        }

                        Connections {
                            function onRewindMediaOnEOFChanged() {
                                do_not_rewind_on_eof.checked = !CPlay.player.rewindMediaOnEOF();
                            }

                            target: CPlay.player
                        }
                    }
                    RadioButton {
                        id: do_rewind_on_eof

                        checked: CPlay.player.rewindMediaOnEOF()
                        text: qsTr("EOF-Pause: Stop/rewind instead of pause.")

                        onClicked: {
                            if (checked) {
                                CPlay.player.setRewindMediaOnEOF(true);
                                if (root.video.eofMode === 0) {
                                    eofMenuButton.text = qsTr("EOF: Stop");
                                    eofMenuButton.icon.name = "media-playback-stop";
                                }
                            }
                        }

                        Connections {
                            function onRewindMediaOnEOFChanged() {
                                do_rewind_on_eof.checked = CPlay.player.rewindMediaOnEOF();
                            }

                            target: CPlay.player
                        }
                    }
                }
            }
        }
        ToolButton {
            id: stereoscopicMenuButton

            focusPolicy: Qt.NoFocus
            implicitWidth: Window.width < 1600 ? 40 : 100 
            text: {
                if (root.video.stereoscopicMode === 0) {
                    stereoscopicMenuButton.text = qsTr("2D (Mono)");
                    stereoscopicMenuButton.icon.name = "redeyes";
                } else if (root.video.stereoscopicMode === 1) {
                    stereoscopicMenuButton.text = qsTr("3D (SBS)");
                    stereoscopicMenuButton.icon.name = "visibility";
                } else if (root.video.stereoscopicMode === 2) {
                    stereoscopicMenuButton.text = qsTr("3D (TB)");
                    stereoscopicMenuButton.icon.name = "visibility";
                } else if (root.video.stereoscopicMode === 3) {
                    stereoscopicMenuButton.text = qsTr("3D (TB+F)");
                    stereoscopicMenuButton.icon.name = "visibility";
                }
            }
            display: Window.width < 1600 ? AbstractButton.IconOnly : AbstractButton.TextBesideIcon

            onClicked: {
                stereoscopicMenu.visible = !stereoscopicMenu.visible;
            }

            ToolTip {
                text: "Stereoscopic mode of the current media."
            }
            Connections {
                function onStereoscopicModeChanged() {
                    if (root.video.stereoscopicMode === 0) {
                        stereoscopicMenuButton.text = qsTr("2D (Mono)");
                        stereoscopicMenuButton.icon.name = "redeyes";
                    } else if (root.video.stereoscopicMode === 1) {
                        stereoscopicMenuButton.text = qsTr("3D (SBS)");
                        stereoscopicMenuButton.icon.name = "visibility";
                    } else if (root.video.stereoscopicMode === 2) {
                        stereoscopicMenuButton.text = qsTr("3D (TB)");
                        stereoscopicMenuButton.icon.name = "visibility";
                    } else if (root.video.stereoscopicMode === 3) {
                        stereoscopicMenuButton.text = qsTr("3D (TB+F)");
                        stereoscopicMenuButton.icon.name = "visibility";
                    }
                    if (root.video.stereoscopicMode > 0) {
                        if (CPlay.player.getViewModeOnClients() > 0) {
                            stereoscopicMenuButton.text += qsTr("->2D");
                            stereoscopicMenuButton.icon.name = "redeyes";
                        }
                    }
                }

                target: root.hostWindow.video
            }
            Menu {
                id: stereoscopicMenu

                y: parent.height

                MenuSeparator {
                }
                ButtonGroup {
                    buttons: stereoscopicMenuGrid.children
                }
                Column {
                    id: stereoscopicMenuGrid

                    RadioButton {
                        id: stereoscopic_2D

                        checked: (root.video.stereoscopicMode === 0)
                        text: qsTr("2D Mono")

                        onClicked: {
                            root.video.stereoscopicMode = 0;
                            root.video.playSectionsModel.currentEditItemIsEdited = true;
                        }
                    }
                    RadioButton {
                        id: stereoscopic_3D_sbs

                        checked: (root.video.stereoscopicMode === 1)
                        text: qsTr("3D Side-by-side")

                        onClicked: {
                            root.video.stereoscopicMode = 1;
                            root.video.playSectionsModel.currentEditItemIsEdited = true;
                        }
                    }
                    RadioButton {
                        id: stereoscopic_3D_tp

                        checked: (root.video.stereoscopicMode === 2)
                        text: qsTr("3D Top/Bottom")

                        onClicked: {
                            root.video.stereoscopicMode = 2;
                            root.video.playSectionsModel.currentEditItemIsEdited = true;
                        }
                    }
                    RadioButton {
                        id: stereoscopic_3D_tbf

                        checked: (root.video.stereoscopicMode === 3)
                        text: qsTr("3D Top/Bottom+Flip")

                        onClicked: {
                            root.video.stereoscopicMode = 3;
                            root.video.playSectionsModel.currentEditItemIsEdited = true;
                        }
                    }
                }
                MenuSeparator {
                }
                ButtonGroup {
                    buttons: columnViewOnClients.children
                }
                Column {
                    id: columnViewOnClients

                    RadioButton {
                        id: clients_auto_2D_3D_switch

                        checked: true
                        text: qsTr("On clients: Auto 2D / 3D switch")

                        onCheckedChanged: {
                            if (checked) {
                                CPlay.player.setViewModeOnClients(0);
                                root.video.stereoscopicModeChanged();
                            }
                        }
                        onClicked: {}

                        Connections {
                            function onViewModeOnClientsChanged() {
                                clients_auto_2D_3D_switch.checked = (CPlay.player.getViewModeOnClients() === 0);
                                root.video.stereoscopicModeChanged();
                            }

                            target: CPlay.player
                        }
                    }
                    RadioButton {
                        id: clients_force_2D

                        checked: false
                        text: qsTr("On clients: Force all to 2D")

                        onCheckedChanged: {
                            if (checked) {
                                CPlay.player.setViewModeOnClients(1);
                                root.video.stereoscopicModeChanged();
                            }
                        }
                        onClicked: {}

                        Connections {
                            function onViewModeOnClientsChanged() {
                                clients_force_2D.checked = (CPlay.player.getViewModeOnClients() === 1);
                                root.video.stereoscopicModeChanged();
                            }

                            target: CPlay.player
                        }
                    }
                }
            }
        }
        ToolButton {
            id: gridMenuButton

            focusPolicy: Qt.NoFocus
            icon.name: "kstars_hgrid"
            implicitWidth: Window.width < 1600 ? 40 : 130
            text: {
                if (root.video.gridToMapOn === 0)
                    gridMenuButton.text = qsTr("Grid (None)");
                else if (root.video.gridToMapOn === 1)
                    gridMenuButton.text = qsTr("Grid (Plane)");
                else if (root.video.gridToMapOn === 2)
                    gridMenuButton.text = qsTr("Grid (Dome)");
                else if (root.video.gridToMapOn === 3)
                    gridMenuButton.text = qsTr("Grid (Sphere EQR)");
                else if (root.video.gridToMapOn === 4)
                    gridMenuButton.text = qsTr("Grid (Sphere EAC)");
            }
            display: Window.width < 1600 ? AbstractButton.IconOnly : AbstractButton.TextBesideIcon

            onClicked: {
                gridMenu.visible = !gridMenu.visible;
            }

            ToolTip {
                text: "Mapping/grid mode of the current media."
            }
            Connections {
                function onGridToMapOnChanged() {
                    if (root.video.gridToMapOn === 0)
                        gridMenuButton.text = qsTr("Grid (None)");
                    else if (root.video.gridToMapOn === 1)
                        gridMenuButton.text = qsTr("Grid (Plane)");
                    else if (root.video.gridToMapOn === 2)
                        gridMenuButton.text = qsTr("Grid (Dome)");
                    else if (root.video.gridToMapOn === 3)
                        gridMenuButton.text = qsTr("Grid (Sphere EQR)");
                    else if (root.video.gridToMapOn === 4)
                        gridMenuButton.text = qsTr("Grid (Sphere EAC)");
                }

                target: root.hostWindow.video
            }
            Menu {
                id: gridMenu

                y: parent.height

                MenuSeparator {
                }
                ButtonGroup {
                    buttons: columnGrid.children
                }
                Column {
                    id: columnGrid

                    RadioButton {
                        id: presplit_grid

                        checked: false
                        text: qsTr("None")

                        onClicked: {
                            root.video.gridToMapOn = 0;
                            root.video.playSectionsModel.currentEditItemIsEdited = true;
                        }

                        Connections {
                            function onGridToMapOnChanged() {
                                presplit_grid.checked = (root.video.gridToMapOn === 0);
                            }

                            target: root.hostWindow.video
                        }
                    }
                    RadioButton {
                        id: plane_grid

                        checked: false
                        text: qsTr("Plane/Flat")

                        onClicked: {
                            root.video.gridToMapOn = 1;
                            root.video.playSectionsModel.currentEditItemIsEdited = true;
                        }

                        Connections {
                            function onGridToMapOnChanged() {
                                plane_grid.checked = (root.video.gridToMapOn === 1);
                            }

                            target: root.hostWindow.video
                        }
                    }
                    RadioButton {
                        id: dome_grid

                        checked: false
                        text: qsTr("Dome/Fisheye")

                        onClicked: {
                            root.video.gridToMapOn = 2;
                            root.video.playSectionsModel.currentEditItemIsEdited = true;
                        }

                        Connections {
                            function onGridToMapOnChanged() {
                                dome_grid.checked = (root.video.gridToMapOn === 2);
                            }

                            target: root.hostWindow.video
                        }
                    }
                    RadioButton {
                        id: sphere_eqr_grid

                        checked: false
                        text: qsTr("Sphere EQR")

                        onClicked: {
                            root.video.gridToMapOn = 3;
                            root.video.playSectionsModel.currentEditItemIsEdited = true;
                        }

                        Connections {
                            function onGridToMapOnChanged() {
                                sphere_eqr_grid.checked = (root.video.gridToMapOn === 3);
                            }

                            target: root.hostWindow.video
                        }
                    }
                    RadioButton {
                        id: sphere_eac_grid

                        checked: false
                        text: qsTr("Sphere EAC")

                        onClicked: {
                            root.video.gridToMapOn = 4;
                            root.video.playSectionsModel.currentEditItemIsEdited = true;
                        }

                        Connections {
                            function onGridToMapOnChanged() {
                                sphere_eac_grid.checked = (root.video.gridToMapOn === 4);
                            }

                            target: root.hostWindow.video
                        }
                    }
                }
            }
        }
        ToolButton {
            id: spinMenuButton

            enabled: root.video.gridToMapOn >= 2
            focusPolicy: Qt.NoFocus
            icon.color: (!spinPitchUp.checked & !spinPitchDown.checked & !spinYawLeft.checked & !spinYawRight.checked & !spinRollClockwise.checked & !spinRollCounterClockwise.checked) ? "crimson" : "lime"
            icon.name: "hand"
            text: {
                qsTr("Spin && Move");
            }
            display: Window.width < 1600 ? AbstractButton.IconOnly : AbstractButton.TextBesideIcon

            onClicked: {
                spinMenu.visible = !spinMenu.visible;
            }

            ToolTip {
                text: "Spin and translate the mapping grid."
            }
            Menu {
                id: spinMenu

                y: parent.height

                MenuSeparator {
                }
                GridLayout {
                    columns: 2

                    Label {
                        Layout.alignment: Qt.AlignRight
                        text: qsTr("Pitch:")
                    }
                    RowLayout {
                        Layout.fillWidth: true

                        Button {
                            id: spinPitchUp

                            checkable: true
                            checked: false
                            enabled: root.video.gridToMapOn >= 3
                            icon.color: spinPitchUp.checked ? "lime" : "crimson"
                            icon.name: "go-up"

                            onCheckedChanged: {
                                if (spinPitchUp.checked) {
                                    if (spinPitchDown.checked) {
                                        spinPitchDown.checked = false;
                                    } else if (!spinTimerPitch.running)
                                        spinTimerPitch.start();
                                } else if (!spinPitchDown.checked) {
                                    if (spinTimerPitch.running)
                                        spinTimerPitch.stop();
                                }
                            }

                            ToolTip {
                                text: qsTr("Pitch Down")
                            }
                        }
                        ToolSeparator {
                            padding: 2

                            contentItem: Rectangle {
                                color: Kirigami.Theme.textColor
                                implicitHeight: 24
                                implicitWidth: 1
                            }
                        }
                        Button {
                            id: spinPitchDown

                            checkable: true
                            checked: false
                            enabled: root.video.gridToMapOn >= 3
                            icon.color: spinPitchDown.checked ? "lime" : "crimson"
                            icon.name: "go-down"

                            onCheckedChanged: {
                                if (spinPitchDown.checked) {
                                    if (spinPitchUp.checked) {
                                        spinPitchUp.checked = false;
                                    } else if (!spinTimerPitch.running)
                                        spinTimerPitch.start();
                                } else if (!spinPitchUp.checked) {
                                    if (spinTimerPitch.running)
                                        spinTimerPitch.stop();
                                }
                            }

                            ToolTip {
                                text: qsTr("Pitch Up")
                            }
                        }
                        Item {
                            Layout.fillHeight: true
                            Layout.fillWidth: true
                        }
                    }
                    Label {
                        Layout.alignment: Qt.AlignRight
                        text: qsTr("Yaw:")
                    }
                    RowLayout {
                        Layout.fillWidth: true

                        Button {
                            id: spinYawLeft

                            checkable: true
                            checked: false
                            enabled: root.video.gridToMapOn >= 2
                            icon.color: spinYawLeft.checked ? "lime" : "crimson"
                            icon.name: "go-previous"

                            onCheckedChanged: {
                                if (spinYawLeft.checked) {
                                    if (spinYawRight.checked) {
                                        spinYawRight.checked = false;
                                    } else if (!spinTimerYaw.running)
                                        spinTimerYaw.start();
                                } else if (!spinYawRight.checked) {
                                    if (spinTimerYaw.running)
                                        spinTimerYaw.stop();
                                }
                            }

                            ToolTip {
                                text: qsTr("Yaw Left")
                            }
                        }
                        ToolSeparator {
                            padding: 2

                            contentItem: Rectangle {
                                color: Kirigami.Theme.textColor
                                implicitHeight: 24
                                implicitWidth: 1
                            }
                        }
                        Button {
                            id: spinYawRight

                            checkable: true
                            checked: false
                            enabled: root.video.gridToMapOn >= 2
                            icon.color: spinYawRight.checked ? "lime" : "crimson"
                            icon.name: "go-next"

                            onCheckedChanged: {
                                if (spinYawRight.checked) {
                                    if (spinYawLeft.checked) {
                                        spinYawLeft.checked = false;
                                    } else if (!spinTimerYaw.running)
                                        spinTimerYaw.start();
                                } else if (!spinYawLeft.checked) {
                                    if (spinTimerYaw.running)
                                        spinTimerYaw.stop();
                                }
                            }

                            ToolTip {
                                text: qsTr("Yaw Right")
                            }
                        }
                        Item {
                            Layout.fillHeight: true
                            Layout.fillWidth: true
                        }
                    }
                    Label {
                        Layout.alignment: Qt.AlignRight
                        text: qsTr("Roll:")
                    }
                    RowLayout {
                        Layout.fillWidth: true

                        Button {
                            id: spinRollCounterClockwise

                            checkable: true
                            checked: false
                            enabled: root.video.gridToMapOn >= 3
                            icon.color: spinRollCounterClockwise.checked ? "lime" : "crimson"
                            icon.name: "object-rotate-left"

                            onCheckedChanged: {
                                if (spinRollCounterClockwise.checked) {
                                    if (spinRollClockwise.checked) {
                                        spinRollClockwise.checked = false;
                                    } else if (!spinTimerYaw.running)
                                        spinTimerRoll.start();
                                } else if (!spinRollClockwise.checked) {
                                    if (spinTimerRoll.running)
                                        spinTimerRoll.stop();
                                }
                            }

                            ToolTip {
                                text: qsTr("Roll counter-clockwise")
                            }
                        }
                        ToolSeparator {
                            padding: 2

                            contentItem: Rectangle {
                                color: Kirigami.Theme.textColor
                                implicitHeight: 24
                                implicitWidth: 1
                            }
                        }
                        Button {
                            id: spinRollClockwise

                            checkable: true
                            checked: false
                            enabled: root.video.gridToMapOn >= 3
                            icon.color: spinRollClockwise.checked ? "lime" : "crimson"
                            icon.name: "object-rotate-right"

                            onCheckedChanged: {
                                if (spinRollClockwise.checked) {
                                    if (spinRollCounterClockwise.checked) {
                                        spinRollCounterClockwise.checked = false;
                                    } else if (!spinTimerYaw.running)
                                        spinTimerRoll.start();
                                } else if (!spinRollCounterClockwise.checked) {
                                    if (spinTimerRoll.running)
                                        spinTimerRoll.stop();
                                }
                            }

                            ToolTip {
                                text: qsTr("Roll clockwise")
                            }
                        }
                        Item {
                            Layout.fillHeight: true
                            Layout.fillWidth: true
                        }
                    }
                    Label {
                        id: spinSpeedLabel

                        Layout.alignment: Qt.AlignRight
                        text: qsTr("Speed:")
                    }
                    RowLayout {
                        Layout.fillWidth: true

                        DeferredSpinBox {
                            id: spinSpeed

                            property int decimals: 0
                            property real realValue: {
                                if (location.checked)
                                    return value / 1000;
                                else
                                    return -value / 1000;
                            }

                            from: -1000
                            stepSize: 1
                            textFromValue: function (value, locale) {
                                return Number(value).toLocaleString(locale, 'f', spinSpeed.decimals);
                            }
                            to: 200 * 100
                            value: 10
                            valueFromText: function (text, locale) {
                                return Number.fromLocaleString(locale, text);
                            }

                            validator: DoubleValidator {
                                bottom: Math.min(spinSpeed.from, spinSpeed.to)
                                top: Math.max(spinSpeed.from, spinSpeed.to)
                            }
                        }
                    }
                    Label {
                        Layout.alignment: Qt.AlignRight
                        text: qsTr("Location:")
                    }
                    RowLayout {
                        Layout.fillWidth: true

                        Button {
                            id: location

                            checkable: true
                            checked: false
                            text: location.checked ? "Outside" : "Inside"

                            onClicked: {}

                            ToolTip {
                                text: qsTr("Inside or outside sphere/mesh")
                            }
                        }
                        Item {
                            Layout.fillHeight: true
                            Layout.fillWidth: true
                        }
                    }
                    Label {
                        Layout.alignment: Qt.AlignRight
                        text: qsTr("Pitch (X):")
                        enabled: root.video.gridToMapOn >= 3
                    }
                    DecimalSpinBox {
                        id: rotateXValue

                        Layout.fillWidth: true
                        enabled: root.video.gridToMapOn >= 3
                        realFrom: -360
                        realStepSize: 0.1
                        realTo: 360
                        realValue: root.video.rotate.x

                        onRealValueModified: (newValue) => {
                            root.video.rotate.x = newValue;
                            root.video.playSectionsModel.currentEditItemIsEdited = true;
                        }
                    }
                    Label {
                        Layout.alignment: Qt.AlignRight
                        text: qsTr("Yaw (Y):")
                        enabled: root.video.gridToMapOn >= 2
                    }
                    DecimalSpinBox {
                        id: rotateYValue

                        Layout.fillWidth: true
                        enabled: root.video.gridToMapOn >= 2
                        realFrom: -360
                        realStepSize: 0.1
                        realTo: 360
                        realValue: root.video.rotate.y

                        onRealValueModified: (newValue) => {
                            root.video.rotate.y = newValue;
                            root.video.playSectionsModel.currentEditItemIsEdited = true;
                        }
                    }
                    Label {
                        Layout.alignment: Qt.AlignRight
                        text: qsTr("Roll (Z):")
                        enabled: root.video.gridToMapOn >= 3
                    }
                    DecimalSpinBox {
                        id: rotateZValue

                        Layout.fillWidth: true
                        enabled: root.video.gridToMapOn >= 3
                        realFrom: -360
                        realStepSize: 0.1
                        realTo: 360
                        realValue: root.video.rotate.z

                        onRealValueModified: (newValue) => {
                            root.video.rotate.z = newValue;
                            root.video.playSectionsModel.currentEditItemIsEdited = true;
                        }
                    }
                    Timer {
                        id: spinTimerPitch

                        interval: 1000 / 60
                        repeat: true
                        running: false

                        onTriggered: {
                            if (spinPitchUp.checked)
                                root.video.rotate.x += spinSpeed.realValue;
                            else
                                root.video.rotate.x -= spinSpeed.realValue;
                        }
                    }
                    Timer {
                        id: spinTimerYaw

                        interval: 1000 / 60
                        repeat: true
                        running: false

                        onTriggered: {
                            if (spinYawLeft.checked)
                                root.video.rotate.y += spinSpeed.realValue;
                            else
                                root.video.rotate.y -= spinSpeed.realValue;
                        }
                    }
                    Timer {
                        id: spinTimerRoll

                        interval: 1000 / 60
                        repeat: true
                        running: false

                        onTriggered: {
                            if (spinRollClockwise.checked)
                                root.video.rotate.z += spinSpeed.realValue;
                            else
                                root.video.rotate.z -= spinSpeed.realValue;
                        }
                    }
                    ToolButton {
                        id: transitionHeaderButton

                        Layout.alignment: Qt.AlignHCenter | Qt.AlignVCenter
                        Layout.columnSpan: 2
                        enabled: !root.video.surfaceTransitionOnGoing
                        focusPolicy: Qt.NoFocus
                        text: {
                            qsTr("Move between scenarios");
                        }

                        onClicked: {
                            spinPitchUp.checked = false;
                            spinPitchDown.checked = false;
                            spinYawLeft.checked = false;
                            spinYawRight.checked = false;
                            spinRollClockwise.checked = false;
                            spinRollCounterClockwise.checked = false;
                            spinTimerPitch.stop();
                            spinTimerYaw.stop();
                            spinTimerRoll.stop();
                            root.video.performSurfaceTransition();
                        }
                        onEnabledChanged: {
                            if (enabled) {
                                transitionHeaderButton.text = qsTr("Move between scenarios");
                            } else {
                                transitionHeaderButton.text = qsTr("Move/transition ongoing");
                            }
                        }
                    }
                    ToolButton {
                        id: resetOrientation

                        Layout.alignment: Qt.AlignHCenter | Qt.AlignVCenter
                        Layout.columnSpan: 2
                        focusPolicy: Qt.NoFocus
                        text: {
                            qsTr("Reset Orientation");
                        }

                        onClicked: {
                            spinPitchUp.checked = false;
                            spinPitchDown.checked = false;
                            spinYawLeft.checked = false;
                            spinYawRight.checked = false;
                            spinRollClockwise.checked = false;
                            spinRollCounterClockwise.checked = false;
                            spinTimerPitch.stop();
                            spinTimerYaw.stop();
                            spinTimerRoll.stop();
                            root.video.resetOrientation();
                        }
                    }
                    ToolButton {
                        Layout.alignment: Qt.AlignHCenter | Qt.AlignVCenter
                        Layout.columnSpan: 2
                        enabled: root.video.gridToMapOn === 2
                        focusPolicy: Qt.NoFocus
                        icon.color: root.video.fisheyeCrop.enabled ? "lime" : Kirigami.Theme.textColor
                        icon.name: "transform-crop"
                        text: qsTr("Fisheye Crop...")

                        onClicked: {
                            spinMenu.close();
                            WindowHelpers.showWindow(root.hostWindow.videoCrop);
                        }

                        ToolTip {
                            text: qsTr("The main video is a rectangle cut from a fisheye image (Dome grid)")
                        }
                    }
                }
                Connections {
                    function onOrientationAndSpinReset() {
                        resetOrientation.clicked();
                    }
                    function onRunSurfaceTransition() {
                        if (!root.video.surfaceTransitionOnGoing) {
                            transitionHeaderButton.clicked();
                        }
                    }
                    function onSpinPitchDown(run) {
                        if (root.video.gridToMapOn >= 3) {
                            spinPitchDown.checked = run;
                        }
                    }
                    function onSpinPitchUp(run) {
                        if (root.video.gridToMapOn >= 3) {
                            spinPitchUp.checked = run;
                        }
                    }
                    function onSpinRollCCW(run) {
                        if (root.video.gridToMapOn >= 3) {
                            spinRollCounterClockwise.checked = run;
                        }
                    }
                    function onSpinRollCW(run) {
                        if (root.video.gridToMapOn >= 3) {
                            spinRollClockwise.checked = run;
                        }
                    }
                    function onSpinYawLeft(run) {
                        if (root.video.gridToMapOn >= 2) {
                            spinYawLeft.checked = run;
                        }
                    }
                    function onSpinYawRight(run) {
                        if (root.video.gridToMapOn >= 2) {
                            spinYawRight.checked = run;
                        }
                    }

                    target: CPlay.player
                }
            }
        }
        ToolSeparator {
            id: viewSeparator
            bottomPadding: vertical ? 2 : 10
            padding: vertical ? 10 : 2
            topPadding: vertical ? 2 : 10

            contentItem: Rectangle {
                color: Kirigami.Theme.textColor
                implicitHeight: viewSeparator.vertical ? 24 : 1
                implicitWidth: viewSeparator.vertical ? 1 : 24
            }
        }
        ToolButton {
            id: viewLayersIn3DRenderButton

            icon.name: root.hostWindow.mainViewMode === 0 ? "map-flat" :
                      root.hostWindow.mainViewMode === 1 ? "map-globe" :
                      root.hostWindow.mainViewMode === 2 ? "draw-halfcircle3" : "draw-circle"
            icon.color: root.hostWindow.mainViewMode === 0 ? "crimson" :
                        root.hostWindow.mainViewMode === 1 ? "lime" :
                        root.hostWindow.mainViewMode === 2 ? "lightblue" : "orange"
            text: qsTr("Master view")
            focusPolicy: Qt.NoFocus
            display: AbstractButton.IconOnly

            onClicked: {
                mainViewMenu.visible = !mainViewMenu.visible;
            }

            ToolTip {
                text: root.hostWindow.mainViewMode === 0 ? "Choose how the master view is rendered (currently: only the main video)." :
                      root.hostWindow.mainViewMode === 1 ? "Choose how the master view is rendered (currently: 3D view with perspective camera)." :
                      root.hostWindow.mainViewMode === 2 ? "Choose how the master view is rendered (currently: 3D view with fisheye camera)." :
                                                  "Choose how the master view is rendered (currently: 3D view mapped on a sphere)."
            }

            MasterViewMenu {
                hostWindow: root.hostWindow
                id: mainViewMenu

                y: parent.height
            }
        }
        ToolButton {
            id: windowOpacity

            action: root.hostWindow.playerActions.windowOpacityAction
            focusPolicy: Qt.NoFocus
            display: AbstractButton.IconOnly
            ToolTip {
                text: ConfigModel.nodeWindowTransparencySupported ? "ON/OFF to have node windows visible." : "Node window transparency/fading is unavailable: all node windows in the cluster configuration are fullscreen."
            }
        }
        ToolButton {
            id: windowOnTop

            action: root.hostWindow.playerActions.windowOnTopAction
            focusPolicy: Qt.NoFocus
            display: AbstractButton.IconOnly
            ToolTip {
                text: ConfigModel.nodeWindowTransparencySupported ? "ON/OFF to show C-Play node windows on top of other applications." : "Node window on-top is unavailable: all node windows in the cluster configuration are fullscreen."
            }
        }
        ToolButton {
            id: floatingWindow

            action: root.hostWindow.playerActions.floatingWindowAction
            focusPolicy: Qt.NoFocus
            display: AbstractButton.IconOnly
            ToolTip {
                text: "ON/OFF to show floating layer window."
            }
        }
        ToolButton {
            id: ndiSenderButton

            action: root.hostWindow.playerActions.ndiSenderAction
            focusPolicy: Qt.NoFocus
            display: AbstractButton.IconOnly
            visible: CPlay.ndiSender.available
            ToolTip {
                text: CPlay.ndiSender.sending ? "NDI output \"" + CPlay.ndiSender.senderName + "\" is sending at " + CPlay.ndiSender.width + "x" + CPlay.ndiSender.height + "." : "ON/OFF to send the player as an NDI source."
            }
        }
        Item {
            Layout.fillWidth: true
        }
    }
}
