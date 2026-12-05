/*
 * SPDX-FileCopyrightText:
 * 2021-2026 Erik Sunden <eriksunden85@gmail.com>
 * 2020 George Florea Bănuș <georgefb899@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

import QtQuick
import QtQuick.Layouts
import QtQuick.Controls

import org.kde.kirigami as Kirigami
import org.ctoolbox.cplay

SettingsBasePage {
    id: root

    property var circularStartupState: null
    function circularState() {
        return { enabled: GridSettings.circularEnabled, width: GridSettings.circularCanvasWidth,
                 height: GridSettings.circularCanvasHeight, surfaceWidth: GridSettings.circularSurfaceWidthCM,
                 seam: GridSettings.circularSeamDegrees, clockwise: GridSettings.circularClockwise }
    }
    Component.onCompleted: circularStartupState = circularState()

    GridLayout {
        id: content

        columns: 3

        // ------------------------------------
        // GRID PARAMETERS
        // --
        SettingsHeader {
            Layout.fillWidth: true
            Layout.columnSpan: 2
            text: qsTr("Grid/mapping parameters")
        }
         RowLayout {
            Button {
                text: "Reset values"

                onClicked: {
                    if (root.circularStartupState) {
                        GridSettings.circularEnabled = root.circularStartupState.enabled;
                        GridSettings.circularCanvasWidth = root.circularStartupState.width;
                        GridSettings.circularCanvasHeight = root.circularStartupState.height;
                        GridSettings.circularSurfaceWidthCM = root.circularStartupState.surfaceWidth;
                        GridSettings.circularSeamDegrees = root.circularStartupState.seam;
                        GridSettings.circularClockwise = root.circularStartupState.clockwise;
                    }
                    mpv.planeWidth = GridSettings.plane_Width_CM;
                    mpv.planeHeight = GridSettings.plane_Height_CM;
                    mpv.planeElevation = GridSettings.plane_Elevation_Degrees;
                    mpv.planeDistance = GridSettings.plane_Distance_CM;
                    mpv.planeAzimuth = GridSettings.plane_Azimuth_Degrees;
                    mpv.planeHorizontal = GridSettings.plane_Horizontal_CM;
                    mpv.planeVertical = GridSettings.plane_Vertical_CM;
                    planeHorizontalRangeBox.value = GridSettings.plane_Horizontal_Range_CM;
                    planeVerticalRangeBox.value = GridSettings.plane_Vertical_Range_CM;
                    mpv.planeConsiderAspectRatio = GridSettings.plane_Calculate_Size_Based_on_Video;
                    mpv.rotationSpeed = GridSettings.surfaceRotationSpeed;
                    mpv.radius = GridSettings.surfaceRadius;
                    mpv.fov = GridSettings.surfaceFov;
                    mpv.angle = GridSettings.surfaceAngle;
                    mpv.rotate = Qt.vector3d(GridSettings.surfaceRotateX, GridSettings.surfaceRotateY, GridSettings.surfaceRotateZ);
                    mpv.translate = Qt.vector3d(GridSettings.surfaceTranslateX, GridSettings.surfaceTranslateY, GridSettings.surfaceTranslateZ);
                    mpv.surfaceTransitionTime = GridSettings.surfaceTransitionTime;
                    surfaceRadiusScenario.value = GridSettings.surfaceRadius_2ndState;
                    surfaceFovScenario.value = GridSettings.surfaceFov_2ndState;
                    surfaceAngleScenario.value = GridSettings.surfaceAngle_2ndState;
                    surfaceTranslateXScenario.value = GridSettings.surfaceTranslateX_2ndState;
                    surfaceTranslateYScenario.value = GridSettings.surfaceTranslateY_2ndState;
                    surfaceTranslateZScenario.value = GridSettings.surfaceTranslateZ_2ndState;
                }
            }
            Button {
                text: "Save values for startup"

                onClicked: {
                    GridSettings.plane_Width_CM = mpv.planeWidth;
                    GridSettings.plane_Height_CM = mpv.planeHeight;
                    GridSettings.plane_Elevation_Degrees = mpv.planeElevation;
                    GridSettings.plane_Distance_CM = mpv.planeDistance;
                    GridSettings.plane_Azimuth_Degrees = mpv.planeAzimuth;
                    GridSettings.plane_Horizontal_CM = mpv.planeHorizontal;
                    GridSettings.plane_Vertical_CM = mpv.planeVertical;
                    GridSettings.plane_Horizontal_Range_CM = planeHorizontalRangeBox.value;
                    GridSettings.plane_Vertical_Range_CM = planeVerticalRangeBox.value;
                    GridSettings.plane_Calculate_Size_Based_on_Video = mpv.planeConsiderAspectRatio;
                    GridSettings.surfaceRotationSpeed = mpv.rotationSpeed;
                    GridSettings.surfaceRadius = mpv.radius;
                    GridSettings.surfaceFov = mpv.fov;
                    GridSettings.surfaceAngle = mpv.angle;
                    GridSettings.surfaceRotateX = mpv.rotate.x;
                    GridSettings.surfaceRotateY = mpv.rotate.y;
                    GridSettings.surfaceRotateZ = mpv.rotate.z;
                    GridSettings.surfaceTranslateX = mpv.translate.x;
                    GridSettings.surfaceTranslateY = mpv.translate.y;
                    GridSettings.surfaceTranslateZ = mpv.translate.z;
                    GridSettings.surfaceTransitionTime = mpv.surfaceTransitionTime;
                    GridSettings.surfaceRadius_2ndState = surfaceRadiusScenario.value;
                    GridSettings.surfaceFov_2ndState = surfaceFovScenario.value;
                    GridSettings.surfaceAngle_2ndState = surfaceAngleScenario.value;
                    GridSettings.surfaceTranslateX_2ndState = surfaceTranslateXScenario.value;
                    GridSettings.surfaceTranslateY_2ndState = surfaceTranslateYScenario.value;
                    GridSettings.surfaceTranslateZ_2ndState = surfaceTranslateZScenario.value;
                    GridSettings.save();
                    root.circularStartupState = root.circularState();
                }
            }
        }

        // ------------------------------------
        // Aspect ratio correction
        // ------------------------------------
        CheckBox {
            Layout.columnSpan: 3
            text: qsTr("Auto-fix aspect ratio with ROI (crop dome content to 1:1 and sphere content to 2:1)")
            checked: GridSettings.autoAspectRoi
            onToggled: {
                GridSettings.autoAspectRoi = checked;
                GridSettings.save();
            }

            ToolTip.visible: hovered
            ToolTip.delay: 500
            ToolTip.text: qsTr("Crops the main video and layers mapped on the dome or the equirectangular sphere around their centre, so content with another aspect ratio is not stretched. Applies per eye for stereoscopic content, on top of any ROI set on a layer.")
        }

        // ------------------------------------
        // Plane parameters
        // ------------------------------------
        Label {
            text: qsTr("Determine plane size based on:")
        }
        ComboBox {
            id: planeSizeBasedOnComboBox

            Layout.columnSpan: 2
            enabled: true
            textRole: "mode"

            model: ListModel {
                id: planeSizeBasedOnMode

                ListElement {
                    mode: "Values below"
                    value: 0
                }
                ListElement {
                    mode: "Height below and video aspect ratio"
                    value: 1
                }
                ListElement {
                    mode: "Width below and video aspect ratio"
                    value: 2
                }
            }

            Component.onCompleted: {
                for (let i = 0; i < planeSizeBasedOnMode.count; ++i) {
                    if (planeSizeBasedOnMode.get(i).value === mpv.planeConsiderAspectRatio) {
                        currentIndex = i;
                        break;
                    }
                }
            }
            onActivated: {
                mpv.planeConsiderAspectRatio = model.get(index).value;
            }
        }
        Label {
            text: qsTr("Plane width:")
        }
        RowLayout {
            // The plane values follow the main video, also while it is dragged in the 3D view.
            DecimalSpinBox {
                id: planeWidthBox

                enabled: mpv.planeConsiderAspectRatio !== 1
                decimals: 1
                realFrom: 0
                realStepSize: 1
                realTo: 20000
                realValue: mpv.planeWidth

                onRealValueModified: (newValue) => mpv.planeWidth = newValue
            }
            LabelWithTooltip {
                Layout.fillWidth: true
                elide: Text.ElideRight
                text: {
                    qsTr("cm");
                }
            }
        }
        RowLayout {
            Layout.alignment: Qt.AlignRight

            Label {
                text: qsTr("Plane slider ranges:")
            }
        }
        Label {
            text: qsTr("Plane height:")
        }
        RowLayout {
            DecimalSpinBox {
                id: planeHeightBox

                enabled: mpv.planeConsiderAspectRatio !== 2
                decimals: 1
                realFrom: 0
                realStepSize: 1
                realTo: 20000
                realValue: mpv.planeHeight

                onRealValueModified: (newValue) => mpv.planeHeight = newValue
            }
            Label {
                Layout.alignment: Qt.AlignLeft
                Layout.fillWidth: true
                text: {
                    qsTr("cm");
                }
            }
        }
        RowLayout {
            Layout.alignment: Qt.AlignRight

            Label {
                text: qsTr("Horizontal:")
            }
            DeferredSpinBox {
                id: planeHorizontalRangeBox

                from: -1000000
                to: 1000000
                value: GridSettings.plane_Horizontal_Range_CM;
            }
        }

        Label {
            text: qsTr("Plane elevation:")
        }
        RowLayout {
            DecimalSpinBox {
                id: planeElevationBox

                decimals: 1
                realFrom: -360
                realStepSize: 1
                realTo: 360
                realValue: mpv.planeElevation

                onRealValueModified: (newValue) => mpv.planeElevation = newValue
            }
            Label {
                Layout.alignment: Qt.AlignLeft
                Layout.fillWidth: true
                text: {
                    qsTr("degrees");
                }
            }
        }
        RowLayout {
            Layout.alignment: Qt.AlignRight

            Label {
                text: qsTr("Vertical:")
            }
            DeferredSpinBox {
                id: planeVerticalRangeBox

                from: -1000000;
                to: 1000000;
                value: GridSettings.plane_Vertical_Range_CM;
            }
        }

        Label {
            text: qsTr("Plane distance:")
        }
        RowLayout {
            Layout.columnSpan: 2

            DecimalSpinBox {
                id: planeDistanceBox

                decimals: 1
                realFrom: 0
                realStepSize: 1
                realTo: 20000
                realValue: mpv.planeDistance

                onRealValueModified: (newValue) => mpv.planeDistance = newValue
            }
            LabelWithTooltip {
                Layout.alignment: Qt.AlignLeft
                Layout.fillWidth: true
                elide: Text.ElideLeft
                text: {
                    qsTr("cm");
                }
            }
        }
        Label {
            text: qsTr("Plane azimuth:")
        }
        RowLayout {
            Layout.columnSpan: 2

            DecimalSpinBox {
                id: planeAzimuthBox

                decimals: 1
                realFrom: -180
                realStepSize: 1
                realTo: 180
                realValue: mpv.planeAzimuth

                onRealValueModified: (newValue) => mpv.planeAzimuth = newValue
            }
            Label {
                Layout.alignment: Qt.AlignLeft
                Layout.fillWidth: true
                text: qsTr("degrees")
            }
        }
        Label {
            text: qsTr("Plane horizontal offset:")
        }
        RowLayout {
            Layout.columnSpan: 2

            DecimalSpinBox {
                id: planeHorizontalBox

                decimals: 1
                realFrom: -20000
                realStepSize: 1
                realTo: 20000
                realValue: mpv.planeHorizontal

                onRealValueModified: (newValue) => mpv.planeHorizontal = newValue
            }
            Label {
                Layout.alignment: Qt.AlignLeft
                Layout.fillWidth: true
                text: qsTr("cm")
            }
        }
        Label {
            text: qsTr("Plane vertical offset:")
        }
        RowLayout {
            Layout.columnSpan: 2

            DecimalSpinBox {
                id: planeVerticalBox

                decimals: 1
                realFrom: -20000
                realStepSize: 1
                realTo: 20000
                realValue: mpv.planeVertical

                onRealValueModified: (newValue) => mpv.planeVertical = newValue
            }
            Label {
                Layout.alignment: Qt.AlignLeft
                Layout.fillWidth: true
                text: qsTr("cm")
            }
        }
        Label {
            Layout.alignment: Qt.AlignRight
            Layout.columnSpan: 3
            text: qsTr("Alternative Transition Scenario:")
        }

        // ------------------------------------
        // Dome/sphere radius
        // ------------------------------------
        Label {
            text: qsTr("Dome/Sphere radius:")
        }
        RowLayout {
            DeferredSpinBox {
                id: surfaceRadius

                from: 0
                stepSize: 1
                to: 20000
                value: mpv.radius

                onValueChanged: mpv.radius = value
            }
            LabelWithTooltip {
                Layout.fillWidth: true
                elide: Text.ElideRight
                text: {
                    qsTr("cm");
                }
            }
        }
        RowLayout {
            Layout.alignment: Qt.AlignRight

            DeferredSpinBox {
                id: surfaceRadiusScenario

                from: 0
                stepSize: 1
                to: 20000
                value: GridSettings.surfaceRadius_2ndState
            }
        }

        // ------------------------------------
        // Dome fov
        // ------------------------------------
        Label {
            text: qsTr("Field of view (fov):")
        }
        RowLayout {
            DeferredSpinBox {
                id: surfaceFov

                from: 0
                to: 360
                value: mpv.fov

                onValueChanged: mpv.fov = value
            }
            LabelWithTooltip {
                Layout.fillWidth: true
                elide: Text.ElideRight
                text: {
                    qsTr("degrees");
                }
            }
        }
        RowLayout {
            Layout.alignment: Qt.AlignRight

            DeferredSpinBox {
                id: surfaceFovScenario

                from: 0
                to: 360
                value: GridSettings.surfaceFov_2ndState
            }
        }

        // ------------------------------------
        // Dome angle
        // ------------------------------------
        Label {
            text: qsTr("Dome angle:")
        }
        RowLayout {
            DeferredSpinBox {
                id: surfaceAngle

                from: 0
                to: 360
                value: mpv.angle

                onValueChanged: mpv.angle = value
            }
            LabelWithTooltip {
                Layout.fillWidth: true
                elide: Text.ElideRight
                text: {
                    qsTr("degrees");
                }
            }
        }
        RowLayout {
            Layout.alignment: Qt.AlignRight

            DeferredSpinBox {
                id: surfaceAngleScenario

                from: 0
                to: 360
                value: GridSettings.surfaceAngle_2ndState
            }
        }

        // ------------------------------------
        // Dome translate X
        // ------------------------------------
        Label {
            text: qsTr("Translate X:")
        }
        RowLayout {
            DeferredSpinBox {
                id: surfaceTranslateX

                from: -5000
                to: 5000
                value: mpv.translate.x

                onValueChanged: mpv.translate.x = value
            }
            LabelWithTooltip {
                Layout.fillWidth: true
                elide: Text.ElideRight
                text: {
                    qsTr("");
                }
            }
        }
        RowLayout {
            Layout.alignment: Qt.AlignRight

            DeferredSpinBox {
                id: surfaceTranslateXScenario

                from: -5000
                to: 5000
                value: GridSettings.surfaceTranslateX_2ndState
            }
        }

        // ------------------------------------
        // Dome translate Y
        // ------------------------------------
        Label {
            text: qsTr("Translate Y:")
        }
        RowLayout {
            DeferredSpinBox {
                id: surfaceTranslateY

                from: -5000
                to: 5000
                value: mpv.translate.y

                onValueChanged: mpv.translate.y = value
            }
            LabelWithTooltip {
                Layout.fillWidth: true
                elide: Text.ElideRight
                text: {
                    qsTr("");
                }
            }
        }
        RowLayout {
            Layout.alignment: Qt.AlignRight

            DeferredSpinBox {
                id: surfaceTranslateYScenario

                from: -5000
                to: 5000
                value: GridSettings.surfaceTranslateY_2ndState
            }
        }

        // ------------------------------------
        // Dome translate Z
        // ------------------------------------
        Label {
            text: qsTr("Translate Z:")
        }
        RowLayout {
            DeferredSpinBox {
                id: surfaceTranslateZ

                from: -5000
                to: 5000
                value: mpv.translate.z

                onValueChanged: mpv.translate.z = value
            }
            LabelWithTooltip {
                Layout.fillWidth: true
                elide: Text.ElideRight
                text: {
                    qsTr("");
                }
            }
        }
        RowLayout {
            Layout.alignment: Qt.AlignRight

            DeferredSpinBox {
                id: surfaceTranslateZScenario

                from: -5000
                to: 5000
                value: GridSettings.surfaceTranslateZ_2ndState
            }
        }

        // ------------------------------------
        // RotateX
        // ------------------------------------
        Label {
            text: qsTr("Rotate around X: ")
        }
        RowLayout {
            Slider {
                id: rotateXSlider

                Layout.topMargin: Kirigami.Units.largeSpacing
                enabled: mpv.gridToMapOn < 3
                from: -18000
                to: 18000
                value: mpv.rotate.x * 100

                onMoved: mpv.rotate.x = value / 100
            }
            DecimalSpinBox {
                id: rotateXSpinBox

                enabled: mpv.gridToMapOn < 3
                realFrom: -180
                realStepSize: 0.1
                realTo: 180
                realValue: mpv.rotate.x

                onRealValueModified: (newValue) => mpv.rotate.x = newValue
            }
            Label {
                Layout.alignment: Qt.AlignLeft
                Layout.fillWidth: true
                text: {
                    qsTr("degrees");
                }
            }
        }
        RowLayout {
            Layout.alignment: Qt.AlignRight

            Label {
                text: qsTr("Transition time:")
            }
            DeferredSpinBox {
                id: transitionTime

                from: 0
                stepSize: 1
                to: 20

                Component.onCompleted: transitionTime.value = mpv.surfaceTransitionTime
                onValueChanged: mpv.surfaceTransitionTime = value
            }
            LabelWithTooltip {
                elide: Text.ElideRight
                text: {
                    qsTr("s");
                }
            }
        } 
        
        // ------------------------------------
        // RotateY
        // ------------------------------------
        Label {
            text: qsTr("Rotate around Y: ")
        }
        RowLayout {
            Slider {
                id: rotateYSlider

                Layout.topMargin: Kirigami.Units.largeSpacing
                enabled: mpv.gridToMapOn < 3
                from: -18000
                to: 18000
                value: mpv.rotate.y * 100

                onMoved: mpv.rotate.y = value / 100
            }
            DecimalSpinBox {
                id: rotateYSpinBox

                enabled: mpv.gridToMapOn < 3
                realFrom: -180
                realStepSize: 0.1
                realTo: 180
                realValue: mpv.rotate.y

                onRealValueModified: (newValue) => mpv.rotate.y = newValue
            }
            Label {
                Layout.alignment: Qt.AlignLeft
                Layout.fillWidth: true
                text: {
                    qsTr("degrees");
                }
            }
        }
        RowLayout {
            Layout.alignment: Qt.AlignRight

            Button {
                id: startTransitionButton

                enabled: !mpv.surfaceTransitionOnGoing
                text: qsTr("Start transition")

                onClicked: {
                    surfaceRadiusAnimation.to = surfaceRadiusScenario.value;
                    surfaceRadiusAnimation.duration = transitionTime.value * 1000;
                    surfaceRadiusScenario.value = surfaceRadius.value;
                    surfaceFovAnimation.to = surfaceFovScenario.value;
                    surfaceFovAnimation.duration = transitionTime.value * 1000;
                    surfaceFovScenario.value = surfaceFov.value;
                    surfaceAngleAnimation.to = surfaceAngleScenario.value;
                    surfaceAngleAnimation.duration = transitionTime.value * 1000;
                    surfaceAngleScenario.value = surfaceAngle.value;
                    surfaceTranslateXAnimation.to = surfaceTranslateXScenario.value;
                    surfaceTranslateXAnimation.duration = transitionTime.value * 1000;
                    surfaceTranslateXScenario.value = surfaceTranslateX.value;
                    surfaceTranslateYAnimation.to = surfaceTranslateYScenario.value;
                    surfaceTranslateYAnimation.duration = transitionTime.value * 1000;
                    surfaceTranslateYScenario.value = surfaceTranslateY.value;
                    surfaceTranslateZAnimation.to = surfaceTranslateZScenario.value;
                    surfaceTranslateZAnimation.duration = transitionTime.value * 1000;
                    surfaceTranslateZScenario.value = surfaceTranslateZ.value;
                    gridAnimations.start();
                    mpv.surfaceTransitionOnGoing = true;
                }
                onEnabledChanged: {
                    if (enabled) {
                        startTransitionButton.text = qsTr("Start transition");
                    } else {
                        startTransitionButton.text = qsTr("Transition ongoing");
                    }
                }

                ParallelAnimation {
                    id: gridAnimations

                    onFinished: mpv.surfaceTransitionOnGoing = false

                    NumberAnimation {
                        id: surfaceRadiusAnimation

                        duration: 1000
                        property: "value"
                        target: surfaceRadius
                        to: 50
                    }
                    NumberAnimation {
                        id: surfaceFovAnimation

                        duration: 1000
                        property: "value"
                        target: surfaceFov
                        to: 50
                    }
                    NumberAnimation {
                        id: surfaceAngleAnimation

                        duration: 1000
                        property: "value"
                        target: surfaceAngle
                        to: 50
                    }
                    NumberAnimation {
                        id: surfaceTranslateXAnimation

                        duration: 1000
                        property: "value"
                        target: surfaceTranslateX
                        to: 50
                    }
                    NumberAnimation {
                        id: surfaceTranslateYAnimation

                        duration: 1000
                        property: "value"
                        target: surfaceTranslateY
                        to: 50
                    }
                    NumberAnimation {
                        id: surfaceTranslateZAnimation

                        duration: 1000
                        property: "value"
                        target: surfaceTranslateZ
                        to: 50
                    }
                }
            }
            Connections {
                function onSurfaceTransitionPerformed() {
                    startTransitionButton.clicked();
                }

                target: mpv
            }
        }


        // ------------------------------------
        // RotateZ
        // ------------------------------------
        Label {
            text: qsTr("Rotate around Z: ")
        }
        RowLayout {
            Layout.columnSpan: 2

            Slider {
                id: rotateZSlider

                Layout.topMargin: Kirigami.Units.largeSpacing
                enabled: mpv.gridToMapOn < 3
                from: -18000
                to: 18000
                value: mpv.rotate.z * 100

                onMoved: mpv.rotate.z = value / 100
            }
            DecimalSpinBox {
                id: rotateZSpinBox

                enabled: mpv.gridToMapOn < 3
                realFrom: -180
                realStepSize: 0.1
                realTo: 180
                realValue: mpv.rotate.z

                onRealValueModified: (newValue) => mpv.rotate.z = newValue
            }
            Label {
                Layout.alignment: Qt.AlignLeft
                Layout.fillWidth: true
                text: {
                    qsTr("degrees");
                }
            }
        }

        SettingsHeader {
            Layout.columnSpan: 3
            Layout.fillWidth: true
            text: qsTr("Circular surface mapping")
        }
        CheckBox {
            Layout.columnSpan: 3
            text: qsTr("Enable circular horizontal mapping for plane layers")
            checked: GridSettings.circularEnabled
            onToggled: GridSettings.circularEnabled = checked
        }
        Label { text: qsTr("Full canvas width (pixels):") }
        DeferredSpinBox {
            Layout.columnSpan: 2
            from: 1; to: 1000000; editable: true
            value: GridSettings.circularCanvasWidth
            onValueModified: GridSettings.circularCanvasWidth = value
        }
        Label { text: qsTr("Full canvas height (pixels):") }
        DeferredSpinBox {
            Layout.columnSpan: 2
            from: 1; to: 1000000; editable: true
            value: GridSettings.circularCanvasHeight
            onValueModified: GridSettings.circularCanvasHeight = value
        }
        Label { text: qsTr("Full surface width (cm):") }
        DeferredSpinBox {
            Layout.columnSpan: 2
            from: 1; to: 1000000; editable: true
            value: GridSettings.circularSurfaceWidthCM
            onValueModified: GridSettings.circularSurfaceWidthCM = value
        }
        Label { text: qsTr("Left/right seam angle (degrees):") }
        DeferredSpinBox {
            Layout.columnSpan: 2
            from: -36000; to: 36000; editable: true
            value: GridSettings.circularSeamDegrees
            onValueModified: GridSettings.circularSeamDegrees = value
        }
        Label { text: qsTr("Increasing angles:") }
        ComboBox {
            Layout.columnSpan: 2
            model: [qsTr("Left to right"), qsTr("Right to left")]
            currentIndex: GridSettings.circularClockwise ? 0 : 1
            onActivated: GridSettings.circularClockwise = currentIndex === 0
        }
        Label {
            Layout.columnSpan: 3
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: qsTr("The complete canvas covers 360°, shared by all output viewports. Match the surface width to the width of the logical projection plane. %1 pixels per degree.").arg((GridSettings.circularCanvasWidth / 360).toFixed(2))
        }
    }
}
