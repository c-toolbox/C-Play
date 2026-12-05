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

    readonly property int grid: mpv.gridToMapOn

    function differs(a, b) {
        return Math.abs(a - b) > 1e-3;
    }

    readonly property bool planeDiffers: differs(mpv.planeAzimuth, GridSettings.plane_Azimuth_Degrees)
        || differs(mpv.planeElevation, GridSettings.plane_Elevation_Degrees)
        || differs(mpv.planeDistance, GridSettings.plane_Distance_CM)
        || differs(mpv.planeHorizontal, GridSettings.plane_Horizontal_CM)
        || differs(mpv.planeVertical, GridSettings.plane_Vertical_CM)
        || differs(mpv.planeWidth, GridSettings.plane_Width_CM)
        || differs(mpv.planeHeight, GridSettings.plane_Height_CM)
        || mpv.planeConsiderAspectRatio !== GridSettings.plane_Calculate_Size_Based_on_Video

    readonly property bool orientationDiffers: differs(mpv.rotate.x, GridSettings.surfaceRotateX)
        || differs(mpv.rotate.y, GridSettings.surfaceRotateY)
        || differs(mpv.rotate.z, GridSettings.surfaceRotateZ)
        || differs(mpv.translate.x, GridSettings.surfaceTranslateX)
        || differs(mpv.translate.y, GridSettings.surfaceTranslateY)
        || differs(mpv.translate.z, GridSettings.surfaceTranslateZ)
        || differs(mpv.angle, GridSettings.surfaceAngle)
        || differs(mpv.radius, GridSettings.surfaceRadius)
        || differs(mpv.fov, GridSettings.surfaceFov)

    visible: !window.isFullScreenMode && !mpv.surfaceTransitionOnGoing
        && ((grid === 1 && planeDiffers) || (grid >= 2 && orientationDiffers))
    z: 100   // above the video / 3D view
    focusPolicy: Qt.NoFocus
    icon.name: "edit-reset"
    text: grid === 1 ? qsTr("Reset video placement") : qsTr("Reset video orientation")

    onClicked: {
        if (grid === 1) {
            mpv.resetPlanePlacement();
        } else {
            // Also stops a running spin (Spin & Move in the header).
            playerController.OrientationAndSpinReset();
        }
        // A C-Play file being edited can save the reset values.
        if (!mpv.playSectionsModel.isEmpty())
            mpv.playSectionsModel.setCurrentEditItemIsEdited(true);
    }

    ToolTip.text: grid === 1
        ? qsTr("Puts the main video back to the plane values in the Grid settings.")
        : qsTr("Puts the main video back to the orientation and position in the Grid settings, and stops any spin.")
    ToolTip.visible: hovered
    ToolTip.delay: Kirigami.Units.toolTipDelay
}
