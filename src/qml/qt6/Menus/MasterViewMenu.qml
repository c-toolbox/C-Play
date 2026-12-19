/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

import QtQuick
import QtQuick.Controls
import org.ctoolbox.cplay

// How the master view is rendered. A submenu of ViewsMenu.qml, and opened by the master view
// button in the header.
Menu {
    id: root

    required property Main hostWindow

    title: qsTr("Master view")

    icon.name: root.hostWindow.mainViewMode === 0 ? "map-flat" :
              root.hostWindow.mainViewMode === 1 ? "map-globe" :
              root.hostWindow.mainViewMode === 2 ? "draw-halfcircle3" : "draw-circle"
    icon.color: root.hostWindow.mainViewMode === 0 ? "crimson" :
                root.hostWindow.mainViewMode === 1 ? "lime" :
                root.hostWindow.mainViewMode === 2 ? "lightblue" : "orange"

    MenuItem {
        checkable: true
        checked: root.hostWindow.mainViewMode === 0
        text: qsTr("Show only the main video")
        ToolTip {
            text: "The standard flat playback view with just the main media."
        }
        onTriggered: root.hostWindow.mainViewMode = 0
    }
    MenuItem {
        checkable: true
        checked: root.hostWindow.mainViewMode === 1
        text: qsTr("Show 3D view with perspective camera")
        ToolTip {
            text: "All layers rendered together in the interactive 3D scene."
        }
        onTriggered: root.hostWindow.mainViewMode = 1
    }
    MenuItem {
        checkable: true
        checked: root.hostWindow.mainViewMode === 2
        text: qsTr("Show 3D view with fisheye camera")
        ToolTip {
            text: "All layers rendered through a virtual 180-degree fisheye lens centered on the zenith."
        }
        onTriggered: root.hostWindow.mainViewMode = 2
    }
    MenuItem {
        checkable: true
        checked: root.hostWindow.mainViewMode === 3
        text: qsTr("Show 3D view mapped on a sphere")
        ToolTip {
            text: "All layers mapped on a sphere seen from outside. Drag to rotate the sphere, scroll to zoom and double-click to reset."
        }
        onTriggered: root.hostWindow.mainViewMode = 3
    }
}
