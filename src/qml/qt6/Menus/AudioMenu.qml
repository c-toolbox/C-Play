/*
 * SPDX-FileCopyrightText: 2020 George Florea Bănuș <georgefb899@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

pragma ComponentBehavior: Bound

import QtQml.Models
import QtQuick
import QtQuick.Controls
import org.ctoolbox.cplay

Menu {
    id: root

    required property Main hostWindow

    title: qsTr("&Audio")

    Menu {
        id: audioMenu

        title: qsTr("&Audio Track")
        icon.name: "media-track-show-active"

        Instantiator {
            id: audioMenuInstantiator

            model: 0

            delegate: MenuItem {
                id: audioMenuItem
                required property var model

                checkable: true
                checked: audioMenuItem.model.id === root.hostWindow.video.audioId
                text: audioMenuItem.model.text

                onTriggered: root.hostWindow.video.audioId = audioMenuItem.model.id
            }

            onObjectAdded: function(index, object) { audioMenu.insertItem(index, object) }
            onObjectRemoved: function(index, object) { audioMenu.removeItem(object) }
        }
        Connections {
            function onFileLoaded() {
                audioMenuInstantiator.model = root.hostWindow.video.audioTracksModel;
            }

            target: root.hostWindow.video
        }
    }
    MenuSeparator {
    }
    MenuItem {
        action: root.hostWindow.playerActions["muteAction"]
    }
    MenuItem {
        action: root.hostWindow.playerActions["volumeUpAction"]
    }
    MenuItem {
        action: root.hostWindow.playerActions["volumeDownAction"]
    }
    MenuItem {
        action: root.hostWindow.playerActions["volumeFadeUpAction"]
    }
    MenuItem {
        action: root.hostWindow.playerActions["volumeFadeDownAction"]
    }
    MenuSeparator {
        visible: jackItem.visible
        height: visible ? implicitHeight : 0
    }
    MenuItem {
        id: jackItem

        // JACK is used by mpv (the "jack" driver or a JACK audio device) or by the PortAudio layers (the JACK output).
        visible: CPlay.hasJack
                 && ((AudioSettings.useCustomAudioOutput
                      && ((AudioSettings.useAudioDriver && AudioSettings.preferredAudioOutputDriver === "jack")
                          || (AudioSettings.useAudioDevice && /^jack(\/|$)/.test(AudioSettings.preferredAudioOutputDevice))))
                     || (AudioSettings.portAudioCustomOutput && AudioSettings.portAudioOutputApi === "JACK"))
        height: visible ? implicitHeight : 0
        icon.name: "audio-card"
        text: qsTr("Check JACK server")

        onTriggered: root.hostWindow.jackStatus.showStatus()
    }
}
