/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

import QtQuick
import QtQuick.Controls

import org.kde.kirigami as Kirigami
import org.ctoolbox.cplay

// Shown in the bottom right corner of the master view while the main video is placed
// differently from the startup values in the Grid settings: its plane placement (plane grid)
// or its orientation/position (dome and sphere grids), e.g. after a drag in the 3D view, Spin &
// Move or a C-Play file with saved values. Clicking it puts the video back to those values.
Button {
    id: root

    required property Main hostWindow

    readonly property int grid: root.hostWindow.video.gridToMapOn

    function differs(a, b) {
        return Math.abs(a - b) > 1e-3;
    }

    readonly property bool planeDiffers: differs(root.hostWindow.video.planeAzimuth, GridSettings.plane_Azimuth_Degrees)
        || differs(root.hostWindow.video.planeElevation, GridSettings.plane_Elevation_Degrees)
        || differs(root.hostWindow.video.planeDistance, GridSettings.plane_Distance_CM)
        || differs(root.hostWindow.video.planeHorizontal, GridSettings.plane_Horizontal_CM)
        || differs(root.hostWindow.video.planeVertical, GridSettings.plane_Vertical_CM)
        || differs(root.hostWindow.video.planeWidth, GridSettings.plane_Width_CM)
        || differs(root.hostWindow.video.planeHeight, GridSettings.plane_Height_CM)
        || root.hostWindow.video.planeConsiderAspectRatio !== GridSettings.plane_Calculate_Size_Based_on_Video

    readonly property bool orientationDiffers: differs(root.hostWindow.video.rotate.x, GridSettings.surfaceRotateX)
        || differs(root.hostWindow.video.rotate.y, GridSettings.surfaceRotateY)
        || differs(root.hostWindow.video.rotate.z, GridSettings.surfaceRotateZ)
        || differs(root.hostWindow.video.translate.x, GridSettings.surfaceTranslateX)
        || differs(root.hostWindow.video.translate.y, GridSettings.surfaceTranslateY)
        || differs(root.hostWindow.video.translate.z, GridSettings.surfaceTranslateZ)
        || differs(root.hostWindow.video.angle, GridSettings.surfaceAngle)
        || differs(root.hostWindow.video.radius, GridSettings.surfaceRadius)
        || differs(root.hostWindow.video.fov, GridSettings.surfaceFov)

    visible: !root.hostWindow.isFullScreenMode && !root.hostWindow.video.surfaceTransitionOnGoing
        && ((grid === 1 && planeDiffers) || (grid >= 2 && orientationDiffers))
    z: 100   // above the video / 3D view
    focusPolicy: Qt.NoFocus
    icon.name: "edit-reset"
    text: grid === 1 ? qsTr("Reset video placement") : qsTr("Reset video orientation")

    onClicked: {
        if (grid === 1) {
            root.hostWindow.video.resetPlanePlacement();
        } else {
            // Also stops a running spin (Spin & Move in the header).
            CPlay.player.OrientationAndSpinReset();
        }
        // A C-Play file being edited can save the reset values.
        if (!root.hostWindow.video.playSectionsModel.isEmpty())
            root.hostWindow.video.playSectionsModel.setCurrentEditItemIsEdited(true);
    }

    ToolTip.text: grid === 1
        ? qsTr("Puts the main video back to the plane values in the Grid settings.")
        : qsTr("Puts the main video back to the orientation and position in the Grid settings, and stops any spin.")
    ToolTip.visible: hovered
    ToolTip.delay: Kirigami.Units.toolTipDelay
}
