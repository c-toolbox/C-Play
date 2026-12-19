/*
 * SPDX-FileCopyrightText:
 * 2021-2026 Erik Sunden <eriksunden85@gmail.com>
 * 2020 George Florea Bănuș <georgefb899@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import QtQuick.Controls

import org.kde.kirigami as Kirigami
import org.ctoolbox.cplay

SettingsBasePage {
    id: root
    property bool floatingWindowValuesNeedsSave: false

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: Kirigami.Units.largeSpacing
        spacing: Kirigami.Units.largeSpacing

        GridLayout {
            id: content

            columns: 3

            SettingsHeader {
                Layout.columnSpan: 3
                Layout.fillWidth: true
                text: qsTr("Window & UI")
            }

            Item {
                Layout.preferredHeight: 1
                Layout.preferredWidth: 1
            }
            CheckBox {
                checked: UserInterfaceSettings.mappingModeOnOpenFile
                text: qsTr("Specify mapping modes for \"Open File\" (if NOT a *.cplayfile).")

                onCheckedChanged: {
                    UserInterfaceSettings.mappingModeOnOpenFile = checked;
                    UserInterfaceSettings.save();
                }
            }
            Item {
                Layout.fillWidth: true
            }

            Item {
                Layout.preferredHeight: 1
                Layout.preferredWidth: 1
            }
            CheckBox {
                checked: UserInterfaceSettings.showLoadNotice
                text: qsTr("Show a notice when a file is loaded (Open File, drag and drop, playlist)")

                onCheckedChanged: {
                    UserInterfaceSettings.showLoadNotice = checked;
                    UserInterfaceSettings.save();
                }

                ToolTip.text: qsTr("Confirms the load in the master view, warns when media visibility is 0%, and shows whether the cluster nodes loaded the file.")
                ToolTip.visible: hovered
            }
            Item {
                Layout.fillWidth: true
            }

            Item {
                Layout.preferredHeight: 1
                Layout.preferredWidth: 1
            }
            CheckBox {
                checked: UserInterfaceSettings.showNavigationHint
                text: qsTr("Show navigation hints when a plane, dome or sphere video is loaded")

                onCheckedChanged: {
                    UserInterfaceSettings.showNavigationHint = checked;
                    UserInterfaceSettings.save();
                }

                ToolTip.text: qsTr("Shows at the bottom of the master view how to look around in the 3D views and how to move or turn the main video (not for pre-split files).")
                ToolTip.visible: hovered
            }
            Item {
                Layout.fillWidth: true
            }

            Item {
                Layout.preferredHeight: 1
                Layout.preferredWidth: 1
            }
            CheckBox {
                checked: UserInterfaceSettings.dragMovesMainVideo
                text: qsTr("Ctrl/Alt/Shift+drag moves the main video in the 3D master views")

                onCheckedChanged: {
                    UserInterfaceSettings.dragMovesMainVideo = checked;
                    UserInterfaceSettings.save();
                }

                ToolTip.text: qsTr("A flat main video moves like a flat layer (operations chosen in the Presentation settings), a dome or sphere video turns with the pointer. While the Layers panel is shown with a layer selected, the drag moves that layer instead. Save the placement with Save As C-Play File.")
                ToolTip.visible: hovered
            }
            Item {
                Layout.fillWidth: true
            }

            Item {
                Layout.preferredHeight: 1
                Layout.preferredWidth: 1
            }
            CheckBox {
                checked: UserInterfaceSettings.showSeekPreview
                text: qsTr("Show a seek preview picture when hovering over the progress bar")

                onCheckedChanged: {
                    UserInterfaceSettings.showSeekPreview = checked;
                    UserInterfaceSettings.save();
                }

                ToolTip.text: qsTr("A small picture of the video where the mouse is, made on the master by ffmpeg (the keyframe at or before that time). The nodes are not involved.")
                ToolTip.visible: hovered
            }
            Item {
                Layout.fillWidth: true
            }

            Item {
                Layout.preferredHeight: 1
                Layout.preferredWidth: 1
            }
            CheckBox {
                checked: UserInterfaceSettings.useNativeFileDialogs
                text: qsTr("Use native file/folder dialogs when available")

                onCheckedChanged: {
                    UserInterfaceSettings.useNativeFileDialogs = checked;
                    UserInterfaceSettings.save();
                }
            }
            Item {
                Layout.fillWidth: true
            }

            Label {
                Layout.alignment: Qt.AlignRight
                text: qsTr("Window fade duration:")
            }
            RowLayout {
                DeferredSpinBox {
                    id: winFadeDuration

                    from: 0
                    to: 20000
                    value: UserInterfaceSettings.windowFadeDuration

                    onValueChanged: {
                        UserInterfaceSettings.windowFadeDuration = value;
                        UserInterfaceSettings.save();
                    }
                }
                LabelWithTooltip {
                    Layout.fillWidth: true
                    elide: Text.ElideRight
                    text: {
                        qsTr("ms = Fades out/in %1 seconds").arg(Number((winFadeDuration.value * 1.0) / 1000.0).toFixed(3));
                    }
                }
            }
            Item {
                Layout.fillWidth: true
            }

            Label {
                Layout.alignment: Qt.AlignRight
                text: qsTr("Node window opacity mode:")
                enabled: ConfigModel.nodeWindowTransparencySupported
            }
            RowLayout {
                CheckBox {
                    id: nodeWindowOpacityContentBasedCheckBox

                    checked: CPlay.player.nodeWindowOpacityContentBased
                    text: qsTr("Content-based (alpha channel)")
                    enabled: ConfigModel.nodeWindowTransparencySupported

                    onCheckedChanged: {
                        // Connected nodes persist the synced choice for their next startup.
                        // Framebuffer transparency cannot change on an existing window.
                        CPlay.player.nodeWindowOpacityContentBased = checked;
                        UserInterfaceSettings.windowOpacityContentBased = checked;
                        UserInterfaceSettings.save();
                    }
                }
                LabelWithTooltip {
                    Layout.fillWidth: true
                    elide: Text.ElideRight
                    text: ConfigModel.nodeWindowTransparencySupported ?
                        qsTr("How the node window opacity is applied to the nodes. Unchecked fades the complete window uniformly, content included; checked only fades the unrendered/background areas between opaque black and fully transparent. Restart connected nodes after changing this mode. Nodes that were offline must reconnect to receive the setting, then restart.") :
                        qsTr("Unavailable: all node windows in the cluster configuration are fullscreen. Node window transparency/fading requires windowed (non-fullscreen) node windows.")
                }
            }
            Item {
                Layout.fillWidth: true
            }

            Item {
                Layout.preferredHeight: 1
                Layout.preferredWidth: 1
            }
            RowLayout {
                CheckBox {
                    checked: CPlay.player.nodeWindowsHideInsteadOfFade
                    text: qsTr("Hide node windows instead of fading their transparency")
                    enabled: ConfigModel.nodeWindowTransparencySupported

                    onCheckedChanged: {
                        // Synced to the nodes and applied at once; no restart needed.
                        CPlay.player.nodeWindowsHideInsteadOfFade = checked;
                        UserInterfaceSettings.windowHideInsteadOfFade = checked;
                        UserInterfaceSettings.save();
                    }
                }
                LabelWithTooltip {
                    Layout.fillWidth: true
                    elide: Text.ElideRight
                    text: qsTr("Fades the node output to black, then hides the node windows, and shows them again before fading back up. Works on every system, as it does not use desktop transparency, and replaces the opacity mode while checked. Applies immediately. Fullscreen node windows cannot be hidden: they fade to black.")
                }
            }
            Item {
                Layout.fillWidth: true
            }

            Item {
                Layout.preferredHeight: 1
                Layout.preferredWidth: 1
            }
            CheckBox {
                checked: UserInterfaceSettings.windowOnTopAtStartup
                text: qsTr("Node windows always on top at startup")
                enabled: ConfigModel.nodeWindowTransparencySupported

                onCheckedChanged: {
                    UserInterfaceSettings.windowOnTopAtStartup = checked;
                    UserInterfaceSettings.save();
                }
            }
            LabelWithTooltip {
                Layout.fillWidth: true
                elide: Text.ElideRight
                text: ConfigModel.nodeWindowTransparencySupported ?
                    "" :
                    qsTr("Unavailable: all node windows in the cluster configuration are fullscreen. The on-top feature requires windowed (non-fullscreen) node windows.")
            }

            Item {
                Layout.preferredHeight: 1
                Layout.preferredWidth: 1
            }
            CheckBox {
                checked: UserInterfaceSettings.fullScreenAtStartup
                text: qsTr("Start C-Play in full screen mode at startup")

                onCheckedChanged: {
                    UserInterfaceSettings.fullScreenAtStartup = checked;
                    UserInterfaceSettings.save();
                }
            }
            Item {
                Layout.fillWidth: true
            }

            Item {
                Layout.preferredHeight: 1
                Layout.preferredWidth: 1
            }
            CheckBox {
                checked: UserInterfaceSettings.showHeader
                text: qsTr("Show Top Bar / Header")

                onCheckedChanged: {
                    UserInterfaceSettings.showHeader = checked;
                    UserInterfaceSettings.save();
                }
            }
            Item {
                Layout.fillWidth: true
            }

            Item {
                Layout.preferredHeight: 1
                Layout.preferredWidth: 1
            }
            CheckBox {
                checked: UserInterfaceSettings.showFooter
                text: qsTr("Show Bottom Bar / Footer")

                onCheckedChanged: {
                    UserInterfaceSettings.showFooter = checked;
                    UserInterfaceSettings.save();
                }
            }
            Item {
                Layout.fillWidth: true
            }

            Item {
                Layout.preferredHeight: 1
                Layout.preferredWidth: 1
            }
            CheckBox {
                id: idleModeCheckBox
                checked: UserInterfaceSettings.idleModeOn
                text: qsTr("Enable idle mode to hide UI after inactivity")

                onCheckedChanged: {
                    UserInterfaceSettings.idleModeOn = checked;
                    UserInterfaceSettings.save();
                }
            }
            Item {
                Layout.fillWidth: true
            }

            Label {
                Layout.alignment: Qt.AlignRight
                text: qsTr("Idle mode time:")
                enabled: UserInterfaceSettings.idleModeOn
            }
            RowLayout {
                DeferredSpinBox {
                    editable: true
                    from: 1
                    to: 3600
                    value: UserInterfaceSettings.idleModeTime
                    enabled: UserInterfaceSettings.idleModeOn

                    onValueChanged: {
                        UserInterfaceSettings.idleModeTime = value.toFixed(0);
                        UserInterfaceSettings.save();
                    }
                }
                Label {
                    Layout.alignment: Qt.AlignLeft
                    text: qsTr("(seconds)")
                    enabled: UserInterfaceSettings.idleModeOn
                }
            }
            Item {
                Layout.fillWidth: true
            }

            Label {
                Layout.alignment: Qt.AlignRight
                text: qsTr("Color scheme")
            }
            ComboBox {
                id: colorThemeSwitcher

                model: CPlay.colorSchemesModel
                textRole: "display"

                delegate: ItemDelegate {
                    id: rowDelegate
                    required property var model
                    Kirigami.Theme.colorSet: Kirigami.Theme.View
                    highlighted: rowDelegate.model.display === UserInterfaceSettings.colorScheme
                    width: colorThemeSwitcher.width

                    contentItem: RowLayout {
                        Kirigami.Icon {
                            Layout.preferredHeight: Kirigami.Units.iconSizes.small
                            Layout.preferredWidth: Kirigami.Units.iconSizes.small
                            source: rowDelegate.model.decoration
                        }
                        Label {
                            color: rowDelegate.highlighted ? Kirigami.Theme.highlightedTextColor : Kirigami.Theme.textColor
                            text: rowDelegate.model.display
                        }
                    }
                }

                Component.onCompleted: currentIndex = find(UserInterfaceSettings.colorScheme)
                onActivated: function(index) {
                    UserInterfaceSettings.colorScheme = colorThemeSwitcher.textAt(index);
                    UserInterfaceSettings.save();
                    CPlay.activateColorScheme(UserInterfaceSettings.colorScheme);
                }
            }
            Item {
                Layout.fillWidth: true
            }

            Label {
                Layout.alignment: Qt.AlignRight
                text: qsTr("GUI Style")
            }
            ComboBox {
                id: guiStyleComboBox

                textRole: "key"

                model: ListModel {
                    id: stylesModel

                    ListElement {
                        key: "Breeeze Dark"
                    }
                }

                Component.onCompleted: {
                    // populate the model with the available styles
                    for (let i = 0; i < CPlay.availableGuiStyles().length; ++i) {
                        stylesModel.append({
                            key: CPlay.availableGuiStyles()[i]
                        });
                    }

                    // set the saved style as the current item in the combo box
                    for (let j = 0; j < stylesModel.count; ++j) {
                        if (stylesModel.get(j).key === UserInterfaceSettings.guiStyle) {
                            currentIndex = j;
                            break;
                        }
                    }
                }
                onActivated: function(index) {
                    UserInterfaceSettings.guiStyle = model.get(index).key;
                    CPlay.setGuiStyle(UserInterfaceSettings.guiStyle);
                    // some themes can cause a crash
                    // the timer prevents saving the crashing theme,
                    // which would cause the app to crash on startup
                    saveGuiStyleTimer.start();
                }

                Timer {
                    id: saveGuiStyleTimer

                    interval: 1000
                    repeat: false
                    running: false

                    onTriggered: UserInterfaceSettings.save()
                }
            }
            Item {
                Layout.fillWidth: true
            }

            Item {
                Layout.preferredHeight: 1
                Layout.preferredWidth: 1
            }
            CheckBox {
                checked: UserInterfaceSettings.useBreezeIconTheme
                text: qsTr("Use Breeze icon theme")

                onCheckedChanged: {
                    UserInterfaceSettings.useBreezeIconTheme = checked;
                    UserInterfaceSettings.save();
                }

                ToolTip {
                    text: qsTr("Sets the icon theme to breeze.\nRequires restart.")
                }
            }
            Item {
                Layout.fillWidth: true
            }

            // OSD Font Size
            Label {
                Layout.alignment: Qt.AlignRight
                text: qsTr("Osd font size")
            }
            Item {
                Layout.preferredHeight: osdFontSize.height

                DeferredSpinBox {
                    id: osdFontSize

                    // used to prevent osd showing when opening the page
                    property bool completed: false

                    editable: true
                    from: 0
                    to: 100
                    value: UserInterfaceSettings.osdFontSize

                    Component.onCompleted: completed = true
                    onValueChanged: {
                        if (completed) {
                            root.hostWindow.displayOverlay.label.font.pointSize = osdFontSize.value;
                            root.hostWindow.displayOverlay.message("Test osd font size");
                            UserInterfaceSettings.osdFontSize = osdFontSize.value;
                            UserInterfaceSettings.save();
                        }
                    }
                }
            }
            Item {
                Layout.fillWidth: true
            }

            SettingsHeader {
                Layout.columnSpan: 3
                Layout.fillWidth: true
                text: qsTr("Master view settings")
                level: 4
            }

            Label {
                Layout.alignment: Qt.AlignRight
                text: qsTr("Master view at startup:")
            }
            ComboBox {
                id: masterViewAtStartupComboBox

                // In the order of window.mainViewMode.
                model: [
                    qsTr("Only the main video"),
                    qsTr("3D view with perspective camera"),
                    qsTr("3D view with fisheye camera"),
                    qsTr("3D view mapped on a sphere")
                ]

                // The selection is kept in the existing settings, so that the configuration files
                // of earlier versions keep working. Read in the same order as in main.qml.
                Component.onCompleted: {
                    currentIndex = !UserInterfaceSettings.show3DviewAtStartup ? 0 :
                                   UserInterfaceSettings.renderAsFisheyeIn3DView ? 2 :
                                   UserInterfaceSettings.renderAsSphereIn3DView ? 3 : 1;
                }
                onActivated: {
                    UserInterfaceSettings.show3DviewAtStartup = currentIndex > 0;
                    UserInterfaceSettings.renderAsFisheyeIn3DView = currentIndex === 2;
                    UserInterfaceSettings.renderAsSphereIn3DView = currentIndex === 3;
                    UserInterfaceSettings.save();
                }
            }
            Item {
                Layout.fillWidth: true
            }

            Label {
                Layout.alignment: Qt.AlignRight
                text: qsTr("3D View FOV:")
            }
            RowLayout {
                DeferredSpinBox {
                    id: fov3Dview

                    from: 30
                    to: 150
                    value: UserInterfaceSettings.fov3Dview
                    enabled: !UserInterfaceSettings.renderAsFisheyeIn3DView && !UserInterfaceSettings.renderAsSphereIn3DView

                    onValueChanged: {
                        UserInterfaceSettings.fov3Dview = value;
                        UserInterfaceSettings.save();
                    }
                }
                LabelWithTooltip {
                    Layout.fillWidth: true
                    elide: Text.ElideRight
                    text: {
                        qsTr("degrees");
                    }
                }
            }
            Item {
                Layout.fillWidth: true
            }

            Label {
                Layout.alignment: Qt.AlignRight
                text: qsTr("3D view camera position:")
            }
            RowLayout {
                spacing: Kirigami.Units.smallSpacing

                Label { text: "X" }
                DeferredSpinBox {
                    id: camPosSpinX

                    editable: true
                    from: -100
                    to: 100
                    stepSize: 1
                    value: UserInterfaceSettings.cameraPosition3DviewX

                    onValueChanged: {
                        UserInterfaceSettings.cameraPosition3DviewX = value;
                        UserInterfaceSettings.save();
                    }
                }
                Label { text: "Y" }
                DeferredSpinBox {
                    id: camPosSpinY

                    editable: true
                    from: -100
                    to: 100
                    stepSize: 1
                    value: UserInterfaceSettings.cameraPosition3DviewY

                    onValueChanged: {
                        UserInterfaceSettings.cameraPosition3DviewY = value;
                        UserInterfaceSettings.save();
                    }
                }
                Label { text: "Z" }
                DeferredSpinBox {
                    id: camPosSpinZ

                    editable: true
                    from: -100
                    to: 100
                    stepSize: 1
                    value: UserInterfaceSettings.cameraPosition3DviewZ

                    onValueChanged: {
                        UserInterfaceSettings.cameraPosition3DviewZ = value;
                        UserInterfaceSettings.save();
                    }
                }
            }
            Item {
                Layout.fillWidth: true
            }

            Label {
                Layout.alignment: Qt.AlignRight
                text: qsTr("3D view camera rotation:")
            }
            RowLayout {
                spacing: Kirigami.Units.smallSpacing

                Label { text: "X" }
                DeferredSpinBox {
                    id: camRotSpinX

                    editable: true
                    from: -180
                    to: 180
                    stepSize: 1
                    value: UserInterfaceSettings.cameraRotation3DviewX

                    onValueChanged: {
                        UserInterfaceSettings.cameraRotation3DviewX = value;
                        UserInterfaceSettings.save();
                    }
                }
                Label { text: "Y" }
                DeferredSpinBox {
                    id: camRotSpinY

                    editable: true
                    from: -180
                    to: 180
                    stepSize: 1
                    value: UserInterfaceSettings.cameraRotation3DviewY

                    onValueChanged: {
                        UserInterfaceSettings.cameraRotation3DviewY = value;
                        UserInterfaceSettings.save();
                    }
                }
                Label { text: "Z" }
                DeferredSpinBox {
                    id: camRotSpinZ

                    editable: true
                    from: -180
                    to: 180
                    stepSize: 1
                    value: UserInterfaceSettings.cameraRotation3DviewZ

                    onValueChanged: {
                        UserInterfaceSettings.cameraRotation3DviewZ = value;
                        UserInterfaceSettings.save();
                    }
                }
            }
            Item {
                Layout.fillWidth: true
            }

            Label {
                Layout.alignment: Qt.AlignRight
                text: ""
            }
            RowLayout {
                Button {
                    id: getCamPosButton

                    text: qsTr("Get current position & rotation")

                    onClicked: {
                        // Capture the live 3D view camera pose; the spin boxes' onValueChanged
                        // handlers persist it to the settings (loaded at next startup). The
                        // spin boxes are integer-based, so round to the nearest value.
                        var pos = CPlay.layersCameraPosition();
                        var rot = CPlay.layersCameraRotation();
                        camPosSpinX.value = Math.round(pos.x);
                        camPosSpinY.value = Math.round(pos.y);
                        camPosSpinZ.value = Math.round(pos.z);
                        camRotSpinX.value = Math.round(rot.x);
                        camRotSpinY.value = Math.round(rot.y);
                        camRotSpinZ.value = Math.round(rot.z);
                    }
                }
                LabelWithTooltip {
                    Layout.fillWidth: true
                    elide: Text.ElideRight
                    text: qsTr("Capture 3D view pose and saves it as the startup position/rotation.")
                }
            }
            Item {
                Layout.fillWidth: true
            }

            Item {
                Layout.preferredHeight: 1
                Layout.preferredWidth: 1
            }
            CheckBox {
                id: hideMasterOnlyLayersCheckBox
                checked: UserInterfaceSettings.hideMasterOnlyLayersIn3DView
                text: qsTr("Hide master-only layers in 3D view")

                onCheckedChanged: {
                    UserInterfaceSettings.hideMasterOnlyLayersIn3DView = checked;
                    UserInterfaceSettings.save();
                }
            }
            Item {
                Layout.fillWidth: true
            }

            Item {
                Layout.preferredHeight: 1
                Layout.preferredWidth: 1
            }
            CheckBox {
                id: hideDomeOverflowCheckBox
                checked: UserInterfaceSettings.hideDomeOverflowIn3DView
                text: qsTr("Hide dome overflow in 3D view")

                onCheckedChanged: {
                    UserInterfaceSettings.hideDomeOverflowIn3DView = checked;
                    UserInterfaceSettings.save();
                }
            }
            Item {
                Layout.fillWidth: true
            }

            Label {
                Layout.alignment: Qt.AlignRight
                text: qsTr("Dome overflow opacity:")
                enabled: hideDomeOverflowCheckBox.checked
            }
            RowLayout {
                DeferredSpinBox {
                    id: domeOverflowOpacity

                    enabled: hideDomeOverflowCheckBox.checked
                    from: 0
                    to: 100
                    value: UserInterfaceSettings.domeOverflowOpacity * 100

                    onValueChanged: {
                        UserInterfaceSettings.domeOverflowOpacity = value / 100.0;
                        UserInterfaceSettings.save();
                    }
                }
                LabelWithTooltip {
                    Layout.fillWidth: true
                    elide: Text.ElideRight
                    enabled: hideDomeOverflowCheckBox.checked
                    text: {
                        qsTr("% (0 = transparent, 100 = fully opaque)");
                    }
                }
            }
            Item {
                Layout.fillWidth: true
            }
        }

        GridLayout {
            id: contentFloatingLayerWindow

            columns: 3

            SettingsHeader {
                Layout.columnSpan: 3
                Layout.fillWidth: true
                text: qsTr("Floating window layer settings")
                level: 4
            }
            
            RowLayout {
                Layout.columnSpan: 3
                Layout.leftMargin: 100
                Layout.rightMargin: 250

                Button {
                    icon.name: "layer-new"
                    text: qsTr("Update changes and save values.")
                    icon.color: root.floatingWindowValuesNeedsSave ? "orange" : "lime"

                    onClicked: {
                        if (layerCoreProps.typeComboBox.currentIndex >= 0) {
                            UserInterfaceSettings.floatingWindowLayerType = layerCoreProps.typeComboBox.currentIndex + 1;

                            if (layerCoreProps.typeComboBox.currentText === "NDI") {
                                UserInterfaceSettings.floatingWindowLayerPath = layerCoreProps.ndiSenderComboBox.currentText;
                            } else if (layerCoreProps.typeComboBox.currentText === "Spout") {
                                UserInterfaceSettings.floatingWindowLayerPath = layerCoreProps.spoutSenderComboBox.currentText;
                            } else if (layerCoreProps.typeComboBox.currentText === "OMT") {
                                UserInterfaceSettings.floatingWindowLayerPath = layerCoreProps.omtSenderComboBox.currentText;
                            } else if (layerCoreProps.typeComboBox.currentText === "Capture") {
                                UserInterfaceSettings.floatingWindowLayerPath = layerCoreProps.getCaptureSourceString();
                            } else if (layerCoreProps.typeComboBox.currentText === "Stream") {
                                if(layerCoreProps.streamsLayout.customEntry){
                                    UserInterfaceSettings.floatingWindowLayerPath = layerCoreProps.streamCustomEntryField.text;
                                } else {
                                    UserInterfaceSettings.floatingWindowLayerPath = layerCoreProps.streamsComboBox.currentValue;
                                }                            
                            } else if (layerCoreProps.typeComboBox.currentText === "YouTube") {
                                UserInterfaceSettings.floatingWindowLayerPath = layerCoreProps.youtubeUrlField.text;
                            } else if (layerCoreProps.typeComboBox.currentText === "Text") {
                                UserInterfaceSettings.floatingWindowLayerPath = layerCoreProps.textForLayer.text;
                            } else {
                                UserInterfaceSettings.floatingWindowLayerPath = layerCoreProps.fileForLayer.text;
                            }
                        } else {
                            UserInterfaceSettings.floatingWindowLayerType = -1;
                            UserInterfaceSettings.floatingWindowLayerPath = "";
                        }

                        UserInterfaceSettings.floatingWindowShownInScreen = defineWindowParametersFromScreenCheckBox.checked;
                        UserInterfaceSettings.floatingWindowScreenName = screensComboBox.currentText;
                        UserInterfaceSettings.floatingWindowWidth = floatingWindowWidth.value;
                        UserInterfaceSettings.floatingWindowHeight = floatingWindowHeight.value;
                        UserInterfaceSettings.floatingWindowPosX = floatingWindowPosX.value;
                        UserInterfaceSettings.floatingWindowPosY = floatingWindowPosY.value;
                        UserInterfaceSettings.floatingWindowVisibleAtStartup = showFloatingWindowAtStartupCheckBox.checked;
                        UserInterfaceSettings.floatingWindowVolume = floatingWindowVolume.value.toFixed(0);
                        UserInterfaceSettings.floatingWindowShowsMainVideoLayer = floatingWindowContentComboBox.currentIndex === 0;
                        UserInterfaceSettings.floatingWindowShows3DView = floatingWindowContentComboBox.currentIndex === 2;
                        UserInterfaceSettings.floatingWindowShowOnlyMainVideoInLayer = showFloatingWindowShowOnlyMainVideoInLayer.checked;
                        UserInterfaceSettings.save();
                        root.floatingWindowValuesNeedsSave = false;

                        if(UserInterfaceSettings.floatingWindowLayerType >= 0 && UserInterfaceSettings.floatingWindowLayerPath !== ""){
                            root.hostWindow.floatingLayer.createLayer(UserInterfaceSettings.floatingWindowLayerType, UserInterfaceSettings.floatingWindowLayerPath);
                            root.hostWindow.floatingLayer.layerVolume = UserInterfaceSettings.floatingWindowVolume;
                        }
                    }

                    Component.onCompleted: {
                        root.floatingWindowValuesNeedsSave = false;
                    }
                }
            }
            
            Item {
                Layout.preferredHeight: 1
                Layout.preferredWidth: 1
            }
            CheckBox {
                id: showFloatingWindowAtStartupCheckBox

                checked: UserInterfaceSettings.floatingWindowVisibleAtStartup
                enabled: true
                text: qsTr("Show floating window at startup")

                onCheckedChanged: {
                    root.floatingWindowValuesNeedsSave = true;
                }

                Component.onCompleted: {
                    checked = UserInterfaceSettings.floatingWindowVisibleAtStartup;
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
            RowLayout {
                CheckBox {
                    id: defineWindowParametersFromScreenCheckBox
                    Layout.alignment: Qt.AlignRight

                    checked: UserInterfaceSettings.floatingWindowShownInScreen
                    text: qsTr("Use screen parameters: ")

                    Component.onCompleted: {
                        checked = UserInterfaceSettings.floatingWindowShownInScreen;
                    }
                }
                ComboBox {
                    id: screensComboBox

                    enabled: defineWindowParametersFromScreenCheckBox.checked
                    model: CPlay.screensModel
                    currentIndex: 0
                    textRole: "name"
                    valueRole: "geometry"

                    Component.onCompleted: {
                        CPlay.screensModel.updateScreensList();

                        var floatingWindowScreenNameIdx = screensComboBox.find(UserInterfaceSettings.floatingWindowScreenName)
                        if(floatingWindowScreenNameIdx >= 0){
                            screensComboBox.currentIndex = floatingWindowScreenNameIdx;
                        }
                    }
                    onActivated: {
                        root.floatingWindowValuesNeedsSave = true;
                        floatingWindowWidth.value = screensComboBox.currentValue.width;
                        floatingWindowHeight.value = screensComboBox.currentValue.height;
                        floatingWindowPosX.value = screensComboBox.currentValue.x;
                        floatingWindowPosY.value = screensComboBox.currentValue.y;
                    }
                }
                ToolButton {
                    id: updateScreens

                    focusPolicy: Qt.NoFocus
                    icon.height: 16
                    icon.name: "view-refresh"
                    text: ""

                    onClicked: {
                        CPlay.screensModel.updateScreensList();

                        var floatingWindowScreenNameIdx = screensComboBox.find(UserInterfaceSettings.floatingWindowScreenName)
                        if(floatingWindowScreenNameIdx >= 0){
                            screensComboBox.currentIndex = floatingWindowScreenNameIdx;
                        }
                    }
                }
            }
            Item {
                // spacer item
                Layout.fillWidth: true
            }

            Label {
                Layout.alignment: Qt.AlignRight
                text: qsTr("Window size:")
            }
            RowLayout {
                enabled: !defineWindowParametersFromScreenCheckBox.checked
                DeferredSpinBox {
                    id: floatingWindowWidth
                    editable: true
                    from: 32
                    to: 8192

                    onValueChanged: {
                        root.floatingWindowValuesNeedsSave = true;
                    }

                    Component.onCompleted: {
                        floatingWindowWidth.value = UserInterfaceSettings.floatingWindowWidth;
                    }
                }
                Label {
                    Layout.alignment: Qt.AlignCenter
                    text: qsTr("x")
                }
                DeferredSpinBox {
                    id: floatingWindowHeight
                    editable: true
                    from: 32
                    to: 8192

                    onValueChanged: {
                        root.floatingWindowValuesNeedsSave = true;
                    }

                    Component.onCompleted: {
                        floatingWindowHeight.value = UserInterfaceSettings.floatingWindowHeight;
                    }
                }
            }
            Item {
                // spacer item
                Layout.fillWidth: true
            }

            Label {
                Layout.alignment: Qt.AlignRight
                text: qsTr("Window position:")
            }
            RowLayout {
                enabled: !defineWindowParametersFromScreenCheckBox.checked
                DeferredSpinBox {
                    id: floatingWindowPosX
                    editable: true
                    from: -8192
                    to: 8192

                    onValueChanged: {
                        root.floatingWindowValuesNeedsSave = true;
                    }

                    Component.onCompleted: {
                        floatingWindowPosX.value = UserInterfaceSettings.floatingWindowPosX;
                    }
                }
                Label {
                    Layout.alignment: Qt.AlignCenter
                    text: qsTr("x")
                }
                DeferredSpinBox {
                    id: floatingWindowPosY
                    editable: true
                    from: -8192
                    to: 8192

                    onValueChanged: {
                        root.floatingWindowValuesNeedsSave = true;
                    }

                    Component.onCompleted: {
                        floatingWindowPosY.value = UserInterfaceSettings.floatingWindowPosY;
                    }
                }
            }
            Item {
                // spacer item
                Layout.fillWidth: true
            }

            Label {
                Layout.alignment: Qt.AlignRight
                text: qsTr("Window content:")
            }
            ComboBox {
                id: floatingWindowContentComboBox

                // 0 = main video layer, 1 = custom layer, 2 = 3D master view (the view selected for the master UI)
                model: [qsTr("Main video layer"), qsTr("Custom layer"), qsTr("3D master view")]

                onActivated: {
                    root.floatingWindowValuesNeedsSave = true;
                }

                Component.onCompleted: {
                    currentIndex = UserInterfaceSettings.floatingWindowShows3DView ? 2 :
                                   UserInterfaceSettings.floatingWindowShowsMainVideoLayer ? 0 : 1;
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
                id: showFloatingWindowShowOnlyMainVideoInLayer

                checked: UserInterfaceSettings.floatingWindowShowOnlyMainVideoInLayer
                enabled: floatingWindowContentComboBox.currentIndex === 0
                text: qsTr("Show only main video layer in floating window.")

                onCheckedChanged: {
                    root.floatingWindowValuesNeedsSave = true;
                }

                Component.onCompleted: {
                    checked = UserInterfaceSettings.floatingWindowShowOnlyMainVideoInLayer;
                }
            }
            Item {
                // spacer item
                Layout.fillWidth: true
            }

            Label {
                Layout.alignment: Qt.AlignRight
                text: qsTr("Layer Volume:")
            }
            DeferredSpinBox {
                id: floatingWindowVolume
                editable: true
                enabled: floatingWindowContentComboBox.currentIndex === 1
                from: 0
                to: 100
                value: UserInterfaceSettings.floatingWindowVolume

                onValueChanged: {
                    root.floatingWindowValuesNeedsSave = true;
                    UserInterfaceSettings.floatingWindowVolume = value.toFixed(0);
                    root.hostWindow.floatingLayer.layerVolume = UserInterfaceSettings.floatingWindowVolume;
                }

                Component.onCompleted: {
                    root.hostWindow.floatingLayer.layerVolume = UserInterfaceSettings.floatingWindowVolume;
                }
            }
            Item {
                // spacer item
                Layout.fillWidth: true
            }
        }
            
        LayerCoreProperties {
            id: layerCoreProps
            columns: 3
            enabled: floatingWindowContentComboBox.currentIndex === 1
            Layout.leftMargin: 50
            Layout.rightMargin: 250

            showSpacers: true
            showTitleParams: false
            showGridParams: false
            showStereoParams: false
            // The "layer source for nodes" option only makes sense when adding a new layer, not in the floating window settings.
            showNodeSourceParams: false

            Component.onCompleted: {
                // set the saved values
                if (UserInterfaceSettings.floatingWindowLayerType > 0) {
                    typeComboBox.currentIndex = UserInterfaceSettings.floatingWindowLayerType - 1;
                } else {
                    typeComboBox.currentIndex = -1;
                }
                if (UserInterfaceSettings.floatingWindowLayerPath !== "") {
                    fileForLayer.text = UserInterfaceSettings.floatingWindowLayerPath;
                } else {
                    fileForLayer.text = "";
                }
            }
        }
    }
}

