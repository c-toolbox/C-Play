/*
 * SPDX-FileCopyrightText:
 * 2021-2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

import QtQuick
import org.ctoolbox.cplay

Image {
    id: root

    required property Main hostWindow

    anchors.left: (root.hostWindow.hideUI ? parent.left : PlaylistSettings.position === "left" ? (root.hostWindow.sectionsPanel.visible ? root.hostWindow.sectionsPanel.right : root.hostWindow.playlistPanel.right) : (root.hostWindow.layersPanel.visible ? root.hostWindow.layersPanel.right : root.hostWindow.slidesPanel.right))
    anchors.right: (root.hostWindow.hideUI ? parent.right : PlaylistSettings.position === "right" ? (root.hostWindow.playlistPanel.visible ? root.hostWindow.playlistPanel.left : root.hostWindow.sectionsPanel.left) : (root.hostWindow.slidesPanel.visible ? root.hostWindow.slidesPanel.left : root.hostWindow.layersPanel.left))
    anchors.top: parent.top
    fillMode: Image.PreserveAspectFit
    height: root.hostWindow.playerFooter.visible ? parent.height - root.hostWindow.playerFooter.height : parent.height
    opacity: CPlay.player.foregroundVisibility()
    source: CPlay.player.foregroundImageFileUrl()
    width: parent.width

    Connections {
        function onForegroundImageChanged() {
            root.source = CPlay.player.foregroundImageFileUrl();
        }
        function onForegroundVisibilityChanged() {
            root.opacity = CPlay.player.foregroundVisibility();
        }

        target: CPlay.player
    }
}
