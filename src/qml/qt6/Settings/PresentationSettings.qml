/*
 * SPDX-FileCopyrightText:
 * 2024-2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

import QtQuick
import QtQuick.Layouts
import QtQuick.Controls

import org.ctoolbox.cplay

SettingsBasePage {
    id: root

    CPlayFileDialog {
        id: presentationToLoadOnStartupDialog

        parentWindow: root.Window.window
        fileMode: CPlayFileDialog.OpenFile
        currentFolder: LocationSettings.cPlayFileLocation !== "" ? CPlay.pathToUrl(LocationSettings.cPlayFileLocation) : CPlay.pathToUrl(LocationSettings.fileDialogLastLocation)
        nameFilters: ["C-Play presentation (*.cplaypres)"]
        title: "Choose presentation to load on startup"

        onAccepted: {
            var filePath = CPlay.player.returnRelativeOrAbsolutePath(presentationToLoadOnStartupDialog.selectedFile.toString());
            PresentationSettings.presentationToLoadOnStartup = filePath;
            PresentationSettings.save();
            root.video.focus = true;
        }
        onRejected: root.video.focus = true
    }
    GridLayout {
        id: content

        columns: 3

        // ------------------------------------
        // PRESENTATION PARAMETERS
        // --

        SettingsHeader {
            Layout.columnSpan: 3
            Layout.fillWidth: true
            text: qsTr("Presentation (Slides and Layers) settings")
        }

        Label {
            Layout.alignment: Qt.AlignRight
            text: qsTr("Presentation to load on startup:")
        }
        RowLayout {
            Layout.fillWidth: true

            TextField {
                id: presentationToLoadOnStartupText

                placeholderText: "Path to presentation"
                text: PresentationSettings.presentationToLoadOnStartup

                onEditingFinished: {
                    PresentationSettings.presentationToLoadOnStartup = text;
                    PresentationSettings.save();
                }

                ToolTip {
                    text: qsTr("Path to presentation")
                }
            }
            ToolButton {
                id: presentationToLoadOnStartupButton

                focusPolicy: Qt.NoFocus
                icon.height: 16
                icon.name: "document-open"
                text: ""

                onClicked: {
                    presentationToLoadOnStartupDialog.open();
                }
            }
            ToolButton {
                id: presentationToLoadOnStartupClearButton

                focusPolicy: Qt.NoFocus
                icon.height: 16
                icon.name: "edit-clear"
                text: ""

                onClicked: {
                    presentationToLoadOnStartupText.text = "";
                    PresentationSettings.presentationToLoadOnStartup = "";
                    PresentationSettings.save();
                }

                ToolTip {
                    text: qsTr("Clear path")
                }
            }
        }
        Item {
            // spacer item
            Layout.fillWidth: true
        }

        Label {
            Layout.alignment: Qt.AlignRight
            text: qsTr("Show slides view:")
        }
        RowLayout {
            ComboBox {
                id: slidesViewVisibilityAtStartupComboBox

                enabled: true
                textRole: "mode"

                model: ListModel {
                    id: slidesViewVisibilityAtStartup

                    ListElement {
                        mode: "Show on presentation load"
                        value: 0
                    }
                    ListElement {
                        mode: "Show always at startup"
                        value: 1
                    }
                    ListElement {
                        mode: "Hide at startup"
                        value: 2
                    }
                }

                Component.onCompleted: {
                    for (let i = 0; i < slidesViewVisibilityAtStartup.count; ++i) {
                        if (slidesViewVisibilityAtStartup.get(i).value === PresentationSettings.slidesViewVisibilityAtStartup) {
                            currentIndex = i;
                            break;
                        }
                    }
                }
                onActivated: function(index) {
                    PresentationSettings.slidesViewVisibilityAtStartup = model.get(index).value;
                    PresentationSettings.save();
                }
            }
        }
        Item {
            // spacer item
            Layout.fillWidth: true
        }

        Label {
            Layout.alignment: Qt.AlignRight
            text: qsTr("Show layers view:")
        }
        RowLayout {
            ComboBox {
                id: layersViewVisibilityAtStartupComboBox

                enabled: true
                textRole: "mode"

                model: ListModel {
                    id: layersViewVisibilityAtStartup

                    ListElement {
                        mode: "Show on presentation load"
                        value: 0
                    }
                    ListElement {
                        mode: "Show always at startup"
                        value: 1
                    }
                    ListElement {
                        mode: "Hide at startup"
                        value: 2
                    }
                }

                Component.onCompleted: {
                    for (let i = 0; i < layersViewVisibilityAtStartup.count; ++i) {
                        if (layersViewVisibilityAtStartup.get(i).value === PresentationSettings.layersViewVisibilityAtStartup) {
                            currentIndex = i;
                            break;
                        }
                    }
                }
                onActivated: function(index) {
                    PresentationSettings.layersViewVisibilityAtStartup = model.get(index).value;
                    PresentationSettings.save();
                }
            }
        }
        Item {
            // spacer item
            Layout.fillWidth: true
        }

        Label {
            Layout.alignment: Qt.AlignRight
            text: qsTr("Default stereoscopic mode for new layer:")
        }
        RowLayout {
            ComboBox {
                id: stereoscopicModeForNewLayerComboBoxBg

                enabled: true
                textRole: "mode"

                model: ListModel {
                    id: stereoscopicModeForNewLayer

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

                Component.onCompleted: {
                    for (let i = 0; i < stereoscopicModeForNewLayer.count; ++i) {
                        if (stereoscopicModeForNewLayer.get(i).value === PresentationSettings.defaultStereoModeForLayers) {
                            currentIndex = i;
                            break;
                        }
                    }
                }
                onActivated: function(index) {
                    PresentationSettings.defaultStereoModeForLayers = model.get(index).value;
                    PresentationSettings.save();
                }
            }
        }
        Item {
            // spacer item
            Layout.fillWidth: true
        }

        Label {
            Layout.alignment: Qt.AlignRight
            text: qsTr("Default grid mode for new layer:")
        }
        RowLayout {
            ComboBox {
                id: gridModeForNewLayerComboBox

                enabled: true
                textRole: "mode"

                model: ListModel {
                    id: gridModeForNewLayer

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

                Component.onCompleted: {
                    for (let i = 0; i < gridModeForNewLayer.count; ++i) {
                        if (gridModeForNewLayer.get(i).value === PresentationSettings.defaultGridModeForLayers) {
                            currentIndex = i;
                            break;
                        }
                    }
                }
                onActivated: function(index) {
                    PresentationSettings.defaultGridModeForLayers = model.get(index).value;
                    PresentationSettings.save();
                }
            }
        }
        Item {
            // spacer item
            Layout.fillWidth: true
        }

        // Shared options for the modifier+drag layer operations below (see
        // presentationsettings.kcfg): each of Ctrl/Alt/Shift+left-drag can be assigned any of them.
        ListModel {
            id: dragLayerActionOptions

            ListElement {
                mode: "Elevation & Azimuth"
                value: 0
            }
            ListElement {
                mode: "Elevation"
                value: 1
            }
            ListElement {
                mode: "Azimuth"
                value: 2
            }
            ListElement {
                mode: "Horizontal & Vertical Move"
                value: 3
            }
            ListElement {
                mode: "Horizontal Move"
                value: 4
            }
            ListElement {
                mode: "Vertical Move"
                value: 5
            }
            ListElement {
                mode: "Resize plane size"
                value: 6
            }
            ListElement {
                mode: "Move plane distance"
                value: 7
            }
        }

        Label {
            Layout.alignment: Qt.AlignRight
            text: qsTr("Ctrl+Left mouse button drag on layer:")
        }
        RowLayout {
            ComboBox {
                id: ctrlDragLayerActionComboBox

                enabled: true
                textRole: "mode"

                model: dragLayerActionOptions

                Component.onCompleted: {
                    for (let i = 0; i < dragLayerActionOptions.count; ++i) {
                        if (dragLayerActionOptions.get(i).value === PresentationSettings.ctrlDragLayerAction) {
                            currentIndex = i;
                            break;
                        }
                    }
                }
                onActivated: function(index) {
                    PresentationSettings.ctrlDragLayerAction = model.get(index).value;
                    PresentationSettings.save();
                }
            }
        }
        Item {
            // spacer item
            Layout.fillWidth: true
        }

        Label {
            Layout.alignment: Qt.AlignRight
            text: qsTr("Alt+Left mouse button drag on layer:")
        }
        RowLayout {
            ComboBox {
                id: altDragLayerActionComboBox

                enabled: true
                textRole: "mode"

                model: dragLayerActionOptions

                Component.onCompleted: {
                    for (let i = 0; i < dragLayerActionOptions.count; ++i) {
                        if (dragLayerActionOptions.get(i).value === PresentationSettings.altDragLayerAction) {
                            currentIndex = i;
                            break;
                        }
                    }
                }
                onActivated: function(index) {
                    PresentationSettings.altDragLayerAction = model.get(index).value;
                    PresentationSettings.save();
                }
            }
        }
        Item {
            // spacer item
            Layout.fillWidth: true
        }

        Label {
            Layout.alignment: Qt.AlignRight
            text: qsTr("Shift+Left mouse button drag on layer:")
        }
        RowLayout {
            ComboBox {
                id: shiftDragLayerActionComboBox

                enabled: true
                textRole: "mode"

                model: dragLayerActionOptions

                Component.onCompleted: {
                    for (let i = 0; i < dragLayerActionOptions.count; ++i) {
                        if (dragLayerActionOptions.get(i).value === PresentationSettings.shiftDragLayerAction) {
                            currentIndex = i;
                            break;
                        }
                    }
                }
                onActivated: function(index) {
                    PresentationSettings.shiftDragLayerAction = model.get(index).value;
                    PresentationSettings.save();
                }
            }
        }
        Item {
            // spacer item
            Layout.fillWidth: true
        }

        Item {
            Layout.preferredHeight: 1
            Layout.preferredWidth: 1
        }
        CheckBox {
            checked: PresentationSettings.addNewLayersToTop
            text: qsTr("Add new layers to the top of the layers list")

            onCheckedChanged: {
                PresentationSettings.addNewLayersToTop = checked;
                PresentationSettings.save();
            }

            ToolTip {
                text: qsTr("Layers added with the \"+\" button go to the top of the list. Uncheck to add them to the bottom instead.")
            }
        }
        Item {
            // spacer item
            Layout.fillWidth: true
        }

        Item {
            Layout.preferredHeight: 1
            Layout.preferredWidth: 1
        }
        CheckBox {
            checked: PresentationSettings.guessGridModeOnDragAndDrop
            text: qsTr("Guess grid mode on drag-and-drop")

            onCheckedChanged: {
                PresentationSettings.guessGridModeOnDragAndDrop = checked;
                PresentationSettings.save();
            }

            ToolTip {
                text: qsTr("Media dropped on the layers list, the main view or the playlist gets the dome grid when square and the sphere grid when 2:1")
            }
        }
        Item {
            // spacer item
            Layout.fillWidth: true
        }

        Item {
            Layout.preferredHeight: 1
            Layout.preferredWidth: 1
        }
        CheckBox {
            checked: PresentationSettings.mediaVisibilityControlMasterLayers
            text: qsTr("Media visibility control master layer visibility.")

            onCheckedChanged: {
                PresentationSettings.mediaVisibilityControlMasterLayers = checked;
                PresentationSettings.save();
            }
        }
        Item {
            // spacer item
            Layout.fillWidth: true
        }

        Item {
            Layout.preferredHeight: 1
            Layout.preferredWidth: 1
        }
        CheckBox {
            checked: PresentationSettings.masterVolumeControlLayersVolume
            text: qsTr("Master volume control all layers volume.")

            onCheckedChanged: {
                PresentationSettings.masterVolumeControlLayersVolume = checked;
                PresentationSettings.save();
                CPlay.slides.runUpdateVolumeOnLayers(checked ? root.video.volume : 100);
            }
        }
        Item {
            // spacer item
            Layout.fillWidth: true
        }

        Item {
            Layout.preferredHeight: 1
            Layout.preferredWidth: 1
        }
        CheckBox {
            checked: PresentationSettings.masterSlideCanHaveLockableLayers
            text: qsTr("Master slide can have lockable layers.")

            onCheckedChanged: {
                PresentationSettings.masterSlideCanHaveLockableLayers = checked;
                PresentationSettings.save();
            }
        }
        Item {
            // spacer item
            Layout.fillWidth: true
        }

        Item {
            Layout.preferredHeight: 1
            Layout.preferredWidth: 1
        }
        CheckBox {
            checked: PresentationSettings.customSlidesCanHaveLockableLayers
            text: qsTr("Custom slides can have lockable layers.")

            onCheckedChanged: {
                PresentationSettings.customSlidesCanHaveLockableLayers = checked;
                PresentationSettings.save();
            }
        }
        Item {
            // spacer item
            Layout.fillWidth: true
        }

        Item {
            Layout.preferredHeight: 1
            Layout.preferredWidth: 1
        }
        CheckBox {
            checked: PresentationSettings.preLoadLayers
            text: qsTr("Pre-load all layers at startup instead of on-demand.")

            onCheckedChanged: {
                PresentationSettings.preLoadLayers = checked;
                PresentationSettings.save();
                CPlay.slides.preLoadLayers = checked;
            }
        }
        Item {
            // spacer item
            Layout.fillWidth: true
        }

        Item {
            Layout.preferredHeight: 1
            Layout.preferredWidth: 1
        }
        CheckBox {
            checked: PresentationSettings.showTipsAtStartup
            text: qsTr("Show tips at startup in the layers list.")

            onCheckedChanged: {
                PresentationSettings.showTipsAtStartup = checked;
                PresentationSettings.save();
            }
        }
        Item {
            // spacer item
            Layout.fillWidth: true
        }

        Label {
            Layout.alignment: Qt.AlignRight
            text: qsTr("Number of upcoming slides to preload:")
        }
        DeferredSpinBox {
            editable: true
            from: 0
            to: 10
            value: PresentationSettings.updateUpcomingSlideCount
            enabled: !PresentationSettings.preLoadLayers

            onValueChanged: {
                PresentationSettings.updateUpcomingSlideCount = value.toFixed(0);
                PresentationSettings.save();
            }
        }
        Item {
            // spacer item
            Layout.fillWidth: true
        }

        Label {
            Layout.alignment: Qt.AlignRight
            text: qsTr("Default visibility for new layer:")
        }
        DeferredSpinBox {
            editable: true
            from: 0
            to: 100
            value: PresentationSettings.defaultLayerVisibility

            onValueChanged: {
                PresentationSettings.defaultLayerVisibility = value.toFixed(0);
                PresentationSettings.save();
            }
        }
        Item {
            // spacer item
            Layout.fillWidth: true
        }
        
        Label {
            visible: CPlay.hasPdf
            Layout.alignment: Qt.AlignRight
            text: qsTr("DPI (dots per inch) for rendering PDF pages:")
        }
        DeferredSpinBox {
            visible: CPlay.hasPdf
            editable: true
            from: 0
            to: 1000
            value: PresentationSettings.pdfDpi

            onValueChanged: {
                PresentationSettings.pdfDpi = value.toFixed(0);
                PresentationSettings.save();
            }
        }
        Item {
            visible: CPlay.hasPdf
            // spacer item
            Layout.fillWidth: true
        }

        Label {
            Layout.alignment: Qt.AlignRight
            text: qsTr("Slide fade duration (in msec) when moving to previous slide:")
        }
        DeferredSpinBox {
            editable: true
            from: 20
            to: 20000
            value: PresentationSettings.fadeDurationToPreviousSlide

            onValueChanged: {
                PresentationSettings.fadeDurationToPreviousSlide = value.toFixed(0);
                PresentationSettings.save();
            }
        }
        Item {
            // spacer item
            Layout.fillWidth: true
        }

        Label {
            Layout.alignment: Qt.AlignRight
            text: qsTr("Slide fade duration (in msec) when moving to next slide:")
        }
        DeferredSpinBox {
            editable: true
            from: 20
            to: 20000
            value: PresentationSettings.fadeDurationToNextSlide

            onValueChanged: {
                PresentationSettings.fadeDurationToNextSlide = value.toFixed(0);
                PresentationSettings.save();
            }
        }
        Item {
            // spacer item
            Layout.fillWidth: true
        }

        Label {
            Layout.alignment: Qt.AlignRight
            text: qsTr("Delay (in msec) between clearing and loading new presentation:")
        }
        DeferredSpinBox {
            editable: true
            from: 0
            to: 20000
            value: PresentationSettings.clearAndLoadDelay

            onValueChanged: {
                PresentationSettings.clearAndLoadDelay = value.toFixed(0);
                PresentationSettings.save();
            }
        }
        Item {
            // spacer item
            Layout.fillWidth: true
        }

        Label {
            Layout.alignment: Qt.AlignRight
            text: qsTr("Delay (in msec) between presentation load and syncing:")
        }
        DeferredSpinBox {
            editable: true
            from: 0
            to: 20000
            value: PresentationSettings.syncAfterLoadDelay

            onValueChanged: {
                PresentationSettings.syncAfterLoadDelay = value.toFixed(0);
                PresentationSettings.save();
            }
        }
        Item {
            // spacer item
            Layout.fillWidth: true
        }

        Label {
            Layout.alignment: Qt.AlignRight
            text: qsTr("Delay (in msec) between presentation load and start:")
        }
        DeferredSpinBox {
            editable: true
            from: 0
            to: 20000
            value: PresentationSettings.startAfterLoadDelay

            onValueChanged: {
                PresentationSettings.startAfterLoadDelay = value.toFixed(0);
                PresentationSettings.save();
            }
        }
        Item {
            // spacer item
            Layout.fillWidth: true
        }

        Label {
            Layout.alignment: Qt.AlignRight
            text: qsTr("Presentation change sync iterations:")
        }
        RowLayout {
            DeferredSpinBox {
                editable: true
                from: 0
                to: 20000
                value: PresentationSettings.networkSyncIterations

                onValueChanged: {
                    PresentationSettings.networkSyncIterations = value.toFixed(0);
                    PresentationSettings.save();
                }
            }
            Label {
                Layout.alignment: Qt.AlignLeft
                Layout.fillWidth: true
                text: qsTr("(To compensate for network packet loss)")
            }
        }
        Item {
            // spacer item
            Layout.fillWidth: true
        }

    }
}
