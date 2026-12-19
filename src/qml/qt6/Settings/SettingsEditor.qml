/*
 * SPDX-FileCopyrightText: 2020 George Florea Bănuș <georgefb899@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

import QtQuick
import QtQuick.Window

import org.kde.kirigami as Kirigami
import org.ctoolbox.cplay

Kirigami.ApplicationWindow {
    id: root

    required property Main hostWindow

    property string pagePath: "qrc:/qt/qml/org/ctoolbox/cplay/qml/qt6/Settings"

    height: 880
    title: qsTr("C-Play Preferences")
    visible: false
    width: 1150

    Component.onCompleted: pageStack.push(navigationPage)
    onVisibleChanged: {
        if (visible) {
            // Center over the player without moving above its top edge.
            x = root.hostWindow.x + (root.hostWindow.width - width) / 2;
            y = Math.max(root.hostWindow.y, root.hostWindow.y + (root.hostWindow.height - height) / 2);
        }
    }

    Navigation {
        id: navigationPage
        editor: root

        visible: false
    }

    Loader {
        asynchronous: true
        Component.onCompleted: setSource(`${root.pagePath}/PlaybackSettings.qml`, { hostWindow: root.hostWindow })
    }
    Loader {
        asynchronous: true
        Component.onCompleted: setSource(`${root.pagePath}/GridSettings.qml`, { hostWindow: root.hostWindow })
    }
    Loader {
        asynchronous: true
        Component.onCompleted: setSource(`${root.pagePath}/ImageSettings.qml`, { hostWindow: root.hostWindow })
    }
}
