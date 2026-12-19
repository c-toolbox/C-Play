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

    required property MpvVideo video

    title: qsTr("&Subtitle")

    Menu {
        id: subtitleMenu

        title: qsTr("&Subtitle Track")
        icon.name: "media-track-show-active"

        Instantiator {
            id: subtitleMenuInstantiator

            model: 0

            delegate: MenuItem {
                id: subtitleMenuItem
                required property var model

                checkable: true
                checked: subtitleMenuItem.model.id === root.video.subtitleId
                text: subtitleMenuItem.model.text

                onTriggered: root.video.subtitleId = subtitleMenuItem.model.id
            }

            onObjectAdded: function(index, object) { subtitleMenu.insertItem(index, object) }
            onObjectRemoved: function(index, object) { subtitleMenu.removeItem(object) }
        }
        Connections {
            function onFileLoaded() {
                subtitleMenuInstantiator.model = root.video.subtitleTracksModel;
            }

            target: root.video
        }
    }
}
