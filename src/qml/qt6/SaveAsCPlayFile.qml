import QtQuick
import QtQuick.Window
import QtQuick.Layouts
import QtQuick.Controls

import org.kde.kirigami as Kirigami
import org.ctoolbox.cplay
import "Components/WindowHelpers.js" as WindowHelpers

Kirigami.ApplicationWindow {
    id: root

    required property Main hostWindow
    readonly property MpvVideo video: hostWindow.video

    function hasCurrentEditItem() {
        var item = root.video.playSectionsModel.currentEditItem;
        return !!item && !root.video.playSectionsModel.isEmpty();
    }

    function openFileDialog(dialog) {
        Qt.callLater(function() {
            dialog.open();
        });
    }

    function updateValues() {
        if (hasCurrentEditItem()) {
            mediaFileLabel.text = root.video.playSectionsModel.currentEditItem.mediaFile();
            durationLabel.text = root.video.playSectionsModel.currentEditItem.durationFormatted();
            sectionsLabel.text = qsTr("%1").arg(Number(root.video.playSectionsModel.rowCount()));
            mediaTitleLabel.text = root.video.playSectionsModel.currentEditItem.mediaTitle();
            for (let i = 0; i < stereoscopicModeToSave.count; ++i) {
                if (stereoscopicModeToSave.get(i).value === root.video.playSectionsModel.currentEditItem.stereoVideo()) {
                    stereoscopicModeToSaveComboBox.currentIndex = i;
                    break;
                }
            }
            for (let j = 0; j < gridModeToSave.count; ++j) {
                if (gridModeToSave.get(j).value === root.video.playSectionsModel.currentEditItem.gridToMapOn()) {
                    gridModeToSaveComboBox.currentIndex = j;
                    break;
                }
            }
            separateAudioFileTextField.text = root.video.playSectionsModel.currentEditItem.separateAudioFile();
            separateAudioFileCheckBox.checked = (root.video.playSectionsModel.currentEditItem.separateAudioFile() !== "");
            separateOverlayFileTextField.text = root.video.playSectionsModel.currentEditItem.separateOverlayFile();
            separateOverlayFileCheckBox.checked = (root.video.playSectionsModel.currentEditItem.separateOverlayFile() !== "");
            multivideoJsonTextField.text = root.video.playSectionsModel.currentEditItem.multivideoConfigFile();
            multivideoJsonCheckBox.checked = root.video.playSectionsModel.currentEditItem.useMultivideoConfig();
            multivideoJsonTextField.enabled = multivideoJsonCheckBox.checked;
            orientationCheckBox.checked = root.video.playSectionsModel.currentEditItem.saveOrientation();
            updateOrientationDisplay();
            updatePlaneDisplay(true);
        }
    }

    // The main video plane placement (also changed by dragging it in the 3D view) is saved
    // for the grid mode plane. It is ticked when the file had one or when it differs from the
    // startup values in the grid settings.
    function updatePlaneDisplay(initial) {
        if (!hasCurrentEditItem() || gridModeToSaveComboBox.currentIndex < 0 || gridModeToSaveComboBox.currentIndex >= gridModeToSave.count)
            return;
        const isPlane = gridModeToSave.get(gridModeToSaveComboBox.currentIndex).value === 1;
        const item = root.video.playSectionsModel.currentEditItem;
        const p = item.planePlacement();
        const differs = Math.abs(p.azimuth - GridSettings.plane_Azimuth_Degrees) > 0.001
            || Math.abs(p.elevation - GridSettings.plane_Elevation_Degrees) > 0.001
            || Math.abs(p.distance - GridSettings.plane_Distance_CM) > 0.001
            || Math.abs(p.horizontal - GridSettings.plane_Horizontal_CM) > 0.001
            || Math.abs(p.vertical - GridSettings.plane_Vertical_CM) > 0.001
            || Math.abs(p.width - GridSettings.plane_Width_CM) > 0.001
            || Math.abs(p.height - GridSettings.plane_Height_CM) > 0.001
            || p.sizeFromVideo !== GridSettings.plane_Calculate_Size_Based_on_Video;
        planeCheckBox.enabled = isPlane;
        if (initial)
            planeCheckBox.checked = isPlane && (item.savePlanePlacement() || differs);
        else if (!isPlane)
            planeCheckBox.checked = false;
        planeValuesLabel.text = qsTr("Azimuth %1°, elevation %2°, distance %3 cm, offset %4/%5 cm, size %6×%7 cm")
            .arg(p.azimuth.toFixed(1)).arg(p.elevation.toFixed(1)).arg(p.distance.toFixed(0))
            .arg(p.horizontal.toFixed(0)).arg(p.vertical.toFixed(0))
            .arg(p.width.toFixed(0)).arg(p.height.toFixed(0));
        planeValuesLabel.visible = isPlane;
    }

    function updateOrientationDisplay() {
        if (gridModeToSaveComboBox.currentIndex < 0 || gridModeToSaveComboBox.currentIndex >= gridModeToSave.count)
            return;
        var gridMode = gridModeToSave.get(gridModeToSaveComboBox.currentIndex).value;
        var defaultX = GridSettings.surfaceRotateX;
        var defaultY = GridSettings.surfaceRotateY;
        var defaultZ = GridSettings.surfaceRotateZ;
        var currentX = root.video.rotate.x;
        var currentY = root.video.rotate.y;
        var currentZ = root.video.rotate.z;

        var yawDiffers = (gridMode >= 2) && (Math.abs(currentY - defaultY) > 0.001);
        var pitchDiffers = (gridMode > 2) && (Math.abs(currentX - defaultX) > 0.001);
        var rollDiffers = (gridMode > 2) && (Math.abs(currentZ - defaultZ) > 0.001);
        var anyDiffers = yawDiffers || pitchDiffers || rollDiffers;

        orientationCheckBox.enabled = anyDiffers;
        orientationYawLabel.visible = yawDiffers;
        orientationYawValue.visible = yawDiffers;
        orientationPitchLabel.visible = pitchDiffers;
        orientationPitchValue.visible = pitchDiffers;
        orientationRollLabel.visible = rollDiffers;
        orientationRollValue.visible = rollDiffers;
        if (yawDiffers) {
            orientationYawValue.text = currentY.toFixed(2) + "\u00B0";
        }
        if (pitchDiffers) {
            orientationPitchValue.text = currentX.toFixed(2) + "\u00B0";
        }
        if (rollDiffers) {
            orientationRollValue.text = currentZ.toFixed(2) + "\u00B0";
        }
        if (!anyDiffers) {
            orientationCheckBox.checked = false;
        }
    }

    height: 500
    title: qsTr("Save As C-Play File")
    visible: false
    width: 600

    onVisibilityChanged: {
        if (visible) {
            updateValues();
        }
    }

    Connections {
        function onCurrentEditItemChanged() {
            root.updateValues();
        }

        target: root.video.playSectionsModel
    }
    CPlayFileDialog {
        id: openSeparateAudioFileDialog

        parentWindow: root
        fileMode: CPlayFileDialog.OpenFile
        title: "Choose Separate Audio File"

        onAccepted: {
            separateAudioFileCheckBox.checked = true;
            var filePath = CPlay.urlToPath(openSeparateAudioFileDialog.selectedFile);
            separateAudioFileTextField.text = filePath;
            root.video.focus = true;
        }
        onRejected: root.video.focus = true
    }
    CPlayFileDialog {
        id: openSeparateOverlayFileDialog

        parentWindow: root
        fileMode: CPlayFileDialog.OpenFile
        currentFolder: LocationSettings.cPlayMediaLocation !== "" ? CPlay.pathToUrl(LocationSettings.cPlayMediaLocation) : CPlay.pathToUrl(LocationSettings.fileDialogLastLocation)
        nameFilters: ["Image files (*.png *.jpg *.jpeg *.tga)"]
        title: "Choose Separate Overlay File"

        onAccepted: {
            separateOverlayFileCheckBox.checked = true;
            var filePath = CPlay.urlToPath(openSeparateOverlayFileDialog.selectedFile);
            separateOverlayFileTextField.text = filePath;
            root.video.focus = true;
        }
        onRejected: root.video.focus = true
    }
    CPlayFileDialog {
        id: openMultivideoJsonDialog

        parentWindow: root
        fileMode: CPlayFileDialog.OpenFile
        currentFolder: LocationSettings.cPlayMediaLocation !== "" ? CPlay.pathToUrl(LocationSettings.cPlayMediaLocation) : CPlay.pathToUrl(LocationSettings.fileDialogLastLocation)
        nameFilters: ["Multi-Video composition files (*.cplaymulti *.json)", "All files (*)"]
        title: "Choose Multi-Video Composition JSON"

        onAccepted: {
            multivideoJsonCheckBox.checked = true;
            var filePath = CPlay.urlToPath(openMultivideoJsonDialog.selectedFile);
            multivideoJsonTextField.text = filePath;
            root.video.focus = true;
        }
        onRejected: root.video.focus = true
    }
    GridLayout {
        anchors.fill: parent
        anchors.margins: 15
        columnSpacing: 2
        columns: 3
        rowSpacing: 8

        RowLayout {
            Layout.bottomMargin: 5
            Layout.columnSpan: 3

            Rectangle {
                color: Kirigami.Theme.alternateBackgroundColor
                Layout.preferredHeight: 1
                Layout.preferredWidth: Kirigami.Units.gridUnit
            }
            Label {
                text: qsTr("Customize properties to save into a C-Play file.")
            }
            Rectangle {
                Layout.fillWidth: true
                color: Kirigami.Theme.alternateBackgroundColor
                Layout.preferredHeight: 1
            }
        }
        Item {
            // spacer item
            Layout.fillWidth: true
        }
        Label {
            text: qsTr("File:")
        }
        Label {
            id: mediaFileLabel

            Layout.fillWidth: true

            ToolTip {
                text: qsTr("The actual file to be played.")
            }
        }
        Item {
            // spacer item
            Layout.fillWidth: true
        }
        Label {
            text: qsTr("Duration:")
        }
        Label {
            id: durationLabel

            Layout.fillWidth: true

            ToolTip {
                text: qsTr("Duration of the clip")
            }
        }
        Item {
            // spacer item
            Layout.fillWidth: true
        }
        Label {
            text: qsTr("Sections:")
        }
        Label {
            id: sectionsLabel

            Layout.fillWidth: true

            ToolTip {
                text: qsTr("Duration of the clip")
            }
        }
        Item {
            // spacer item
            Layout.fillWidth: true
        }
        Label {
            text: qsTr("Media title:")
        }
        TextField {
            id: mediaTitleLabel

            Layout.fillWidth: true
            placeholderText: "A title for playlists etc"

            onEditingFinished: {
                if (root.hasCurrentEditItem()) {
                    root.video.playSectionsModel.currentEditItem.setMediaTitle(text);
                }
            }

            ToolTip {
                text: qsTr("A title for playlists etc")
            }
        }
        Item {
            // spacer item
            Layout.fillWidth: true
        }
        Label {
            text: qsTr("Stereoscopic mode:")
        }
        ComboBox {
            id: stereoscopicModeToSaveComboBox

            Layout.fillWidth: true
            textRole: "mode"

            model: ListModel {
                id: stereoscopicModeToSave

                ListElement {
                    mode: "2D (mono)"
                    value: 0
                }
                ListElement {
                    mode: "3D (side-by-side)"
                    value: 1
                }
                ListElement {
                    mode: "3D (top-bottom)"
                    value: 2
                }
                ListElement {
                    mode: "3D (top-bottom+flip)"
                    value: 3
                }
            }

            onActivated: function(index) {
                if (root.hasCurrentEditItem() && index >= 0 && index < model.count) {
                    root.video.playSectionsModel.currentEditItem.setStereoVideo(model.get(index).value);
                }
            }
        }
        Item {
            // spacer item
            Layout.fillWidth: true
        }
        Label {
            text: qsTr("Grid mode:")
        }
        ComboBox {
            id: gridModeToSaveComboBox

            Layout.fillWidth: true
            textRole: "mode"

            model: ListModel {
                id: gridModeToSave

                ListElement {
                    mode: "None/Pre-split"
                    value: 0
                }
                ListElement {
                    mode: "Plane/Flat"
                    value: 1
                }
                ListElement {
                    mode: "Dome"
                    value: 2
                }
                ListElement {
                    mode: "Sphere EQR"
                    value: 3
                }
                ListElement {
                    mode: "Sphere EAC"
                    value: 4
                }
            }

            onActivated: function(index) {
                if (root.hasCurrentEditItem() && index >= 0 && index < model.count) {
                    root.video.playSectionsModel.currentEditItem.setGridToMapOn(model.get(index).value);
                }
                root.updateOrientationDisplay();
                root.updatePlaneDisplay(false);
            }
        }
        CheckBox {
            id: separateAudioFileCheckBox

            checked: false
            enabled: true
            text: qsTr("")

            onCheckedChanged: separateAudioFileTextField.enabled = checked

            ToolTip {
                text: qsTr("Save with separate audio file:")
            }
        }
        Label {
            text: qsTr("Separate Audio File:")
        }
        RowLayout {
            Layout.fillWidth: true

            TextField {
                id: separateAudioFileTextField

                Layout.fillWidth: true
                enabled: separateAudioFileCheckBox.checked
                readOnly: true

                onEnabledChanged: {
                    if (root.hasCurrentEditItem()) {
                        if (enabled) {
                            root.video.playSectionsModel.currentEditItem.setSeparateAudioFile(text);
                        } else {
                            root.video.playSectionsModel.currentEditItem.setSeparateAudioFile("");
                        }
                    }
                }
                onTextChanged: {
                    if (root.hasCurrentEditItem()) {
                        if (enabled) {
                            root.video.playSectionsModel.currentEditItem.setSeparateAudioFile(text);
                        }
                    }
                }
            }
            ToolButton {
                id: separateAudioFileLoadButton

                focusPolicy: Qt.NoFocus
                icon.height: 16
                icon.name: "document-open"
                text: ""

                onClicked: {
                    if (!root.hasCurrentEditItem())
                        return;
                    if (separateAudioFileTextField.text !== "") {
                        openSeparateAudioFileDialog.currentFolder = CPlay.parentUrl(separateAudioFileTextField.text);
                    } else {
                        openSeparateAudioFileDialog.currentFolder = CPlay.parentUrl(root.video.playSectionsModel.currentEditItem.mediaFile());
                    }
                    root.openFileDialog(openSeparateAudioFileDialog);
                }
            }
        }
        CheckBox {
            id: separateOverlayFileCheckBox

            checked: false
            enabled: true
            text: qsTr("")

            onCheckedChanged: separateOverlayFileTextField.enabled = checked

            ToolTip {
                text: qsTr("Save with separate overlay file:")
            }
        }
        Label {
            text: qsTr("Separate Overlay File:")
        }
        RowLayout {
            Layout.fillWidth: true

            TextField {
                id: separateOverlayFileTextField

                Layout.fillWidth: true
                enabled: separateOverlayFileCheckBox.checked
                readOnly: true

                onEnabledChanged: {
                    if (root.hasCurrentEditItem()) {
                        if (enabled) {
                            root.video.playSectionsModel.currentEditItem.setSeparateOverlayFile(text);
                        } else {
                            root.video.playSectionsModel.currentEditItem.setSeparateOverlayFile("");
                        }
                    }
                }
                onTextChanged: {
                    if (root.hasCurrentEditItem()) {
                        if (enabled) {
                            separateOverlayFileCheckBox.checked = true;
                            root.video.playSectionsModel.currentEditItem.setSeparateOverlayFile(text);
                        }
                    }
                }
            }
            ToolButton {
                id: separateOverlayFileLoadButton

                focusPolicy: Qt.NoFocus
                icon.height: 16
                icon.name: "document-open"
                text: ""

                onClicked: {
                    if (!root.hasCurrentEditItem())
                        return;
                    if (separateOverlayFileTextField.text !== "") {
                        openSeparateOverlayFileDialog.currentFolder = CPlay.parentUrl(separateOverlayFileTextField.text);
                    } else {
                        openSeparateOverlayFileDialog.currentFolder = CPlay.parentUrl(root.video.playSectionsModel.currentEditItem.mediaFile());
                    }
                    root.openFileDialog(openSeparateOverlayFileDialog);
                }
            }
        }
        CheckBox {
            id: multivideoJsonCheckBox

            checked: false
            enabled: true
            text: qsTr("")

            onCheckedChanged: multivideoJsonTextField.enabled = checked

            ToolTip {
                text: qsTr("Save with multi-video composition JSON:")
            }
        }
        Label {
            text: qsTr("Multi-Video Composition:")
        }
        RowLayout {
            Layout.fillWidth: true

            TextField {
                id: multivideoJsonTextField

                Layout.fillWidth: true
                enabled: multivideoJsonCheckBox.checked
                readOnly: true

                onEnabledChanged: {
                    if (root.hasCurrentEditItem()) {
                        if (enabled) {
                            root.video.playSectionsModel.currentEditItem.setMultivideoConfigFile(text);
                            root.video.playSectionsModel.currentEditItem.setUseMultivideoConfig(true);
                        } else {
                            root.video.playSectionsModel.currentEditItem.setMultivideoConfigFile("");
                            root.video.playSectionsModel.currentEditItem.setUseMultivideoConfig(false);
                        }
                    }
                }
                onTextChanged: {
                    if (root.hasCurrentEditItem()) {
                        if (enabled) {
                            multivideoJsonCheckBox.checked = true;
                            root.video.playSectionsModel.currentEditItem.setMultivideoConfigFile(text);
                            root.video.playSectionsModel.currentEditItem.setUseMultivideoConfig(true);
                        }
                    }
                }
            }
            ToolButton {
                id: multivideoJsonLoadButton

                focusPolicy: Qt.NoFocus
                icon.height: 16
                icon.name: "document-open"
                text: ""

                onClicked: {
                    if (!root.hasCurrentEditItem())
                        return;
                    if (multivideoJsonTextField.text !== "") {
                        openMultivideoJsonDialog.currentFolder = CPlay.parentUrl(multivideoJsonTextField.text);
                    } else {
                        openMultivideoJsonDialog.currentFolder = CPlay.pathToUrl(LocationSettings.cPlayMediaLocation);
                    }
                    root.openFileDialog(openMultivideoJsonDialog);
                }
            }
            ToolButton {
                focusPolicy: Qt.NoFocus
                icon.height: 16
                icon.name: "document-edit"
                text: ""

                onClicked: {
                    WindowHelpers.showWindow(root.hostWindow.videoComposer);
                    if (multivideoJsonTextField.text !== "")
                        root.hostWindow.videoComposer.openFile(multivideoJsonTextField.text);
                }

                ToolTip.visible: hovered
                ToolTip.text: qsTr("Open in the Multi-Video Composer")
            }
        }
        CheckBox {
            id: orientationCheckBox

            checked: false
            enabled: false
            text: qsTr("")

            onCheckedChanged: {
                if (root.hasCurrentEditItem()) {
                    root.video.playSectionsModel.currentEditItem.setSaveOrientation(checked);
                }
            }

            ToolTip {
                text: qsTr("Save orientation values into the file")
            }
        }
        Label {
            text: qsTr("Save Orientation:")
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: 10

            Label {
                id: orientationPitchLabel
                visible: false
                text: qsTr("Pitch:")
            }
            Label {
                id: orientationPitchValue
                visible: false
            }
            Label {
                id: orientationYawLabel
                visible: false
                text: qsTr("Yaw:")
            }
            Label {
                id: orientationYawValue
                visible: false
            }
            Label {
                id: orientationRollLabel
                visible: false
                text: qsTr("Roll:")
            }
            Label {
                id: orientationRollValue
                visible: false
            }
            Item {
                Layout.fillWidth: true
            }
        }
        CheckBox {
            id: planeCheckBox

            checked: false
            enabled: false
            text: qsTr("")

            onCheckedChanged: {
                if (root.hasCurrentEditItem()) {
                    root.video.playSectionsModel.currentEditItem.setSavePlanePlacement(checked);
                }
            }

            ToolTip {
                text: qsTr("Save where the main video plane is placed (grid mode plane) into the file")
            }
        }
        Label {
            text: qsTr("Save Plane Placement:")
        }
        Label {
            id: planeValuesLabel

            Layout.fillWidth: true
            elide: Text.ElideRight
            visible: false
        }
        Item {
            // no checkbox: a fisheye crop that is set is always saved (grid mode dome)
        }
        Label {
            text: qsTr("Fisheye Crop:")
        }
        Label {
            Layout.fillWidth: true
            elide: Text.ElideRight
            text: {
                const c = root.video.fisheyeCrop;
                if (!c.enabled)
                    return qsTr("Off");
                return qsTr("FOV %1°, yaw/pitch/roll %2°/%3°/%4°, crop %5/%6/%7/%8")
                    .arg(c.fov.toFixed(1)).arg(c.yaw.toFixed(1)).arg(c.pitch.toFixed(1)).arg(c.roll.toFixed(1))
                    .arg(c.left.toFixed(4)).arg(c.right.toFixed(4)).arg(c.bottom.toFixed(4)).arg(c.top.toFixed(4));
            }
        }
        Item {
            Layout.columnSpan: 3
            Layout.fillHeight: true
            // spacer item
            Layout.fillWidth: true
        }
        RowLayout {
            Layout.bottomMargin: 5
            Layout.columnSpan: 3

            Button {
                Layout.fillWidth: true
                icon.name: "document-save"
                text: qsTr("Save C-Play file")
                enabled: root.hasCurrentEditItem()

                onClicked: root.openFileDialog(root.hostWindow.saveFileDialog)
            }
            Item {
                Layout.columnSpan: 2
                // spacer item
                Layout.fillWidth: true
            }
        }
    }
}
