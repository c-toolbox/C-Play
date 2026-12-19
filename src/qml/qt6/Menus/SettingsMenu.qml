/*
 * SPDX-FileCopyrightText: 2020 George Florea Bănuș <georgefb899@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

import QtQuick
import QtQuick.Controls
import "../Components/WindowHelpers.js" as WindowHelpers
import org.ctoolbox.cplay

Menu {
    id: root

    required property Main hostWindow

    title: qsTr("&Settings")

    Menu {
        title: "States"
        MenuItem {
            action: root.hostWindow.playerActions.syncAction
            ToolTip {
                text: "ON/OFF to sync state from master to clients."
            }
        }
        MenuItem {
            action: root.hostWindow.playerActions.ndiSenderAction
            visible: CPlay.ndiSender.available
            height: visible ? implicitHeight : 0
            ToolTip {
                text: "ON/OFF to send the player as an NDI source."
            }
        }
    }
    MenuSeparator {
    }
    MenuItem {
        text: qsTr("REST Commands Editor...")
        icon.name: "document-send"
        onTriggered: {
            WindowHelpers.showWindow(root.hostWindow.restEditor);
        }
    }
    MenuItem {
        text: qsTr("C-Lux Editor...")
        icon.name: "preferences-desktop-color"
        // C-Lux support is a build option (BUILD_CPLAY_WITH_CLUX); the client does not exist on app without it.
        visible: CPlay.hasClux
        height: visible ? implicitHeight : 0
        onTriggered: {
            WindowHelpers.showWindow(root.hostWindow.cluxLoader.item);
        }
    }
    MenuItem {
        text: qsTr("MediaMTX Streams...")
        icon.name: "network-server"
        // MediaMTX support is a build option (BUILD_CPLAY_WITH_MEDIA_MTX); the models do not exist on app without it.
        visible: !!CPlay.mediaMtxServersModel && !!CPlay.mediaMtxModel
        height: visible ? implicitHeight : 0
        onTriggered: {
            WindowHelpers.showWindow(root.hostWindow.mediaEditor);
        }
    }
    MenuItem {
        text: qsTr("VDO.Ninja Arena Rooms...")
        icon.name: "im-user-online"
        // VDO.Ninja rooms feed WebRTC layers, a build option (BUILD_CPLAY_WITH_WEBRTC); the models do not exist on app without it.
        visible: !!CPlay.vdoNinjaRoomsModel && !!CPlay.vdoNinjaSlotsModel
        height: visible ? implicitHeight : 0
        onTriggered: {
            WindowHelpers.showWindow(root.hostWindow.roomsEditor);
        }
    }
    MenuItem {
        text: qsTr("Node Configuration...")
        icon.name: "network-workgroup"
        onTriggered: {
            WindowHelpers.showWindow(root.hostWindow.nodeSettings);
        }
    }
    MenuItem {
        text: qsTr("Log and Measurements...")
        icon.name: "console"
        onTriggered: {
            WindowHelpers.showWindow(root.hostWindow.logWindow);
        }
    }
    MenuSeparator {
    }
    MenuItem {
        action: root.hostWindow.playerActions["configureShortcutsAction"]
    }
    MenuSeparator {
    }
    MenuItem {
        action: root.hostWindow.playerActions["configureAction"]
    }
}
