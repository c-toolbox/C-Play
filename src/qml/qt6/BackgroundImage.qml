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
    opacity: CPlay.player.backgroundVisibility()
    source: CPlay.player.backgroundMode() === 0 ? CPlay.player.backgroundImageFileUrl() : ""
    width: parent.width

    // Shown instead of the image in background color mode
    Rectangle {
        id: backgroundColorRect

        anchors.fill: parent
        color: CPlay.player.backgroundColor()
        visible: CPlay.player.backgroundMode() === 1
    }

    Connections {
        function onBackgroundImageChanged() {
            root.source = CPlay.player.backgroundMode() === 0 ? CPlay.player.backgroundImageFileUrl() : "";
        }
        function onBackgroundModeChanged() {
            root.source = CPlay.player.backgroundMode() === 0 ? CPlay.player.backgroundImageFileUrl() : "";
            backgroundColorRect.visible = CPlay.player.backgroundMode() === 1;
        }
        function onBackgroundColorChanged() {
            backgroundColorRect.color = CPlay.player.backgroundColor();
        }
        function onBackgroundVisibilityChanged() {
            root.opacity = CPlay.player.backgroundVisibility();
        }

        target: CPlay.player
    }
}
