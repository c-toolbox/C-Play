/*
 * SPDX-FileCopyrightText:
 * 2024-2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

import QtQuick
import QtQuick.Window
import QtQuick.Layouts
import QtQuick.Controls
import org.kde.kirigami as Kirigami
import org.ctoolbox.cplay

Kirigami.ApplicationWindow {
    id: root

    required property Main hostWindow
    readonly property LayerQtItem layerItem: hostWindow.layerEditor.layerItem

    color: Kirigami.Theme.alternateBackgroundColor
    // Grows only when the content (e.g. with the missing-properties warning) needs more room than the default.
    height: Math.max(612, mainLayout.implicitHeight + 2 * mainLayout.anchors.margins)
    title: qsTr("Add new layer")
    visible: false
    width: 400

    Component.onCompleted: {
        if (root.hostWindow.x > width) {
            x = root.hostWindow.x - width;
        } else {
            x = root.hostWindow.x;
        }
        y = root.hostWindow.y;
    }
    // Set by a click on "Add new layer"; from then on the warning follows the fields as they are filled in.
    property bool showMissingProperties: false

    // The stereo mode a video file is tagged with is preselected, unless one was picked by hand.
    property bool stereoChosenByUser: false
    property bool stereoFromTag: false
    readonly property string videoFileToProbe: visible && layerCoreProps.typeComboBox.currentText === "Video"
        ? layerCoreProps.fileForLayer.text : ""
    onVideoFileToProbeChanged: {
        if (videoFileToProbe !== "")
            hostWindow.video.probeLayoutForFile(videoFileToProbe, false);
    }

    Connections {
        function onLayoutProbed(file, guessedGridMode, taggedStereoMode) {
            if (file !== root.videoFileToProbe || root.stereoChosenByUser)
                return;
            // The entries of the combo box are in the order of their values.
            if (taggedStereoMode >= 0)
                layerCoreProps.stereoscopicModeForLayer.currentIndex = taggedStereoMode;
            else if (root.stereoFromTag)
                layerCoreProps.stereoscopicModeForLayer.currentIndex = PresentationSettings.defaultStereoModeForLayers;
            root.stereoFromTag = taggedStereoMode >= 0;
        }

        target: root.hostWindow.video
    }
    Connections {
        function onActivated() {
            root.stereoChosenByUser = true;
        }

        target: layerCoreProps.stereoscopicModeForLayer
    }

    // Moves a just-added layer to the top of the list when the presentation setting asks for it,
    // makes it the selected layer in the layers list, and returns the row the layer ends up on
    // (-1 stays -1 when adding failed).
    function placeNewLayer(layerIdx) {
        if (layerIdx < 0)
            return layerIdx;
        if (layerIdx > 0 && PresentationSettings.addNewLayersToTop) {
            CPlay.slides.selected.moveLayerTop(layerIdx);
            layerIdx = 0;
        }
        // Marked rows would take over the highlight, so drop them and select only the new layer.
        root.hostWindow.layersPanel.clearMarked();
        root.hostWindow.layersPanel.layersView.currentIndex = layerIdx;
        root.layerItem.layerIdx = layerIdx;
        root.hostWindow.layersPanel.layersView.positionViewAtIndex(layerIdx, ListView.Contain);
        return layerIdx;
    }

    // Names of the properties that must be filled in before the layer can be added (empty when complete).
    function missingProperties() {
        var p = layerCoreProps;
        var type = p.typeComboBox.currentText;
        var missing = [];
        // A TCP layer without a title is named after its command.
        if (p.layerTitle.text === "" && type !== "TCP")
            missing.push(qsTr("Title"));
        switch (type) {
        case "NDI":
        case "Spout":
        case "OMT":
        case "Stream":
        case "Text":
        case "Control":
        case "REST":
            break;
        case "DirectShow":
            if (!p.captureNodeTargeted && !p.directShowPresetsLayout.customEntry && p.directShowPresetAvailable) {
                if (!p.getDirectShowPresetDevices())
                    missing.push(qsTr("Setup"));
            } else if (p.directShowVideoDeviceComboBox.currentText === "" && p.fileForLayer.text === "") {
                missing.push(qsTr("Video device or File"));
            }
            break;
        case "Capture":
            if (p.getCaptureSourceString() === "" && !p.captureUsesPreset())
                missing.push(qsTr("Input"));
            break;
        case "YouTube":
            if (p.youtubeUrlField.text.trim() === "")
                missing.push(qsTr("URL"));
            break;
        case "TCP":
            if (p.tcpCommandsComboBox.currentIndex < 0)
                missing.push(qsTr("TCP command"));
            break;
        case "WebRTC":
            if (p.whepUrlField.text.trim() === "")
                missing.push(qsTr("WHEP URL"));
            break;
        case "Web":
            if (p.webUrlField.text.trim() === "")
                missing.push(qsTr("URL"));
            break;
        default:
            if (p.fileForLayer.text === "")
                missing.push(qsTr("File"));
            break;
        }
        return missing;
    }

    onVisibilityChanged: {
        // Cleared on close too, so the warning (and the extra height) is gone before the next open.
        showMissingProperties = false;
        stereoChosenByUser = false;
        stereoFromTag = false;
        if (visible) {
            layerCoreProps.resetValues();
        } else {
            // Cancel any in-flight YouTube metadata fetch when the dialog closes.
            if (CPlay.ytdlpMetadataModel) {
                CPlay.ytdlpMetadataModel.clear();
            }
        }
    }

    GridLayout {
        id: mainLayout
        anchors.fill: parent
        anchors.margins: 15
        columnSpacing: 2
        columns: 2
        rowSpacing: 8

        RowLayout {
            Layout.bottomMargin: 5
            Layout.columnSpan: 2

            Rectangle {
                color: Kirigami.Theme.alternateBackgroundColor
                Layout.preferredHeight: 1
                Layout.preferredWidth: Kirigami.Units.gridUnit
            }
            Label {
                text: qsTr("Properties for the new layer")
            }
            Rectangle {
                Layout.fillWidth: true
                color: Kirigami.Theme.alternateBackgroundColor
                Layout.preferredHeight: 1
            }
        }

        LayerCoreProperties {
            id: layerCoreProps
            Layout.columnSpan: 2
        }

        Kirigami.InlineMessage {
            id: missingPropertiesMessage
            Layout.columnSpan: 2
            Layout.fillWidth: true
            type: Kirigami.MessageType.Warning
            visible: root.showMissingProperties && root.missingProperties().length > 0
            text: qsTr("Missing: %1").arg(root.missingProperties().join(", "))
        }

        RowLayout {
            Layout.bottomMargin: 5
            Layout.columnSpan: 2

            Button {
                Layout.fillWidth: true
                icon.name: "layer-new"
                text: qsTr("Add new layer")

                onClicked: {
                    root.showMissingProperties = true;
                    if (root.missingProperties().length === 0) {
                        if (layerCoreProps.typeComboBox.currentText === "NDI") {
                            root.layerItem.layerIdx = root.placeNewLayer(CPlay.slides.selected.addLayer(layerCoreProps.layerTitle.text, layerCoreProps.typeComboBox.currentIndex + 1, layerCoreProps.ndiSenderComboBox.currentText, layerCoreProps.stereoscopicModeForLayer.currentIndex, layerCoreProps.gridModeForLayer.currentIndex));
                            root.visible = false;
                            CPlay.slides.updateSelectedSlide();
                            root.hostWindow.video.focus = true;
                        } else if (layerCoreProps.typeComboBox.currentText === "Spout") {
                            root.layerItem.layerIdx = root.placeNewLayer(CPlay.slides.selected.addLayer(layerCoreProps.layerTitle.text, layerCoreProps.typeComboBox.currentIndex + 1, layerCoreProps.spoutSenderComboBox.currentText, layerCoreProps.stereoscopicModeForLayer.currentIndex, layerCoreProps.gridModeForLayer.currentIndex));
                            root.layerItem.layerCaptureTargetNode = layerCoreProps.captureTargetNode();
                            // "Master sends content to nodes" enables Node stream on the new layer immediately.
                            if (!layerCoreProps.captureNodeTargeted && !layerCoreProps.captureMasterOnly && layerCoreProps.nodeSourceComboBox.currentIndex === 1) {
                                root.layerItem.layerNodeStreamOutputEnabled = true;
                            } else if (layerCoreProps.captureMasterOnly) {
                                // "Master only": the layer captures on the master and is not synced to the nodes.
                                root.layerItem.layerExistOnMasterOnly = true;
                                CPlay.slides.needsSync = true;
                            }
                            root.visible = false;
                            CPlay.slides.updateSelectedSlide();
                            root.hostWindow.video.focus = true;
                        } else if (layerCoreProps.typeComboBox.currentText === "OMT") {
                            root.layerItem.layerIdx = root.placeNewLayer(CPlay.slides.selected.addLayer(layerCoreProps.layerTitle.text, layerCoreProps.typeComboBox.currentIndex + 1, layerCoreProps.omtSenderComboBox.currentText, layerCoreProps.stereoscopicModeForLayer.currentIndex, layerCoreProps.gridModeForLayer.currentIndex));
                            root.visible = false;
                            CPlay.slides.updateSelectedSlide();
                            root.hostWindow.video.focus = true;
                        } else if (layerCoreProps.typeComboBox.currentText === "DirectShow") {
                            // A chosen video device means capture mode - the parameter string carries
                            // "videoDevice|audioDevice" (the audio part may be empty for a video-only
                            // layer, i.e. "No audio capture"). Without a video device the layer plays
                            // back the media file instead.
                            let directShowParam = "";
                            let directShowPresetKey = "";
                            if (!layerCoreProps.captureNodeTargeted && !layerCoreProps.directShowPresetsLayout.customEntry && layerCoreProps.directShowPresetAvailable) {
                                // A predefined setup from data/predefined-directshows.json was chosen - it carries its own
                                // video/audio device combination (either part may be empty for audio-only/video-only setups,
                                // and both may be empty when the entry only defines per-machine "devices" overrides).
                                let preset = layerCoreProps.getDirectShowPresetDevices();
                                if (preset) {
                                    directShowParam = preset.video + "|" + preset.audio;
                                    // Remember which predefined entry this layer was created from (the entry title), so each machine in the cluster can resolve its own local capture devices from data/predefined-directshows.json. Custom selections keep an empty key and use the chosen devices verbatim.
                                    directShowPresetKey = layerCoreProps.directShowPresetsComboBox.currentText;
                                }
                            } else if (layerCoreProps.directShowVideoDeviceComboBox.currentText !== "") {
                                // directShowAudioDeviceSelection is empty when "No audio capture" is selected.
                                directShowParam = layerCoreProps.directShowVideoDeviceComboBox.currentText + "|" + layerCoreProps.directShowAudioDeviceSelection;
                            } else if (layerCoreProps.fileForLayer.text !== "") {
                                directShowParam = layerCoreProps.fileForLayer.text;
                            }
                            if (directShowParam !== "" || directShowPresetKey !== "") {
                                root.layerItem.layerIdx = root.placeNewLayer(CPlay.slides.selected.addLayer(layerCoreProps.layerTitle.text, layerCoreProps.typeComboBox.currentIndex + 1, directShowParam, layerCoreProps.stereoscopicModeForLayer.currentIndex, layerCoreProps.gridModeForLayer.currentIndex));
                                root.layerItem.layerCaptureTargetNode = layerCoreProps.captureTargetNode();
                                if (directShowPresetKey !== "") {
                                    root.layerItem.layerDirectShowPresetKey = directShowPresetKey;
                                }
                                // "Master sends content to nodes" enables Node stream on the new layer immediately.
                                if (!layerCoreProps.captureNodeTargeted && !layerCoreProps.captureMasterOnly && layerCoreProps.nodeSourceComboBox.currentIndex === 1) {
                                    root.layerItem.layerNodeStreamOutputEnabled = true;
                                } else if (layerCoreProps.captureMasterOnly) {
                                    // "Master only": the layer captures on the master and is not synced to the nodes.
                                    root.layerItem.layerExistOnMasterOnly = true;
                                    CPlay.slides.needsSync = true;
                                }
                                root.visible = false;
                                CPlay.slides.updateSelectedSlide();
                                root.hostWindow.video.focus = true;
                            }
                        } else if (layerCoreProps.typeComboBox.currentText === "Capture") {
                            // The file path holds the default capture source; a predefined setup also stores its
                            // title, which every machine resolves against its own data/predefined-captures.json.
                            let captureParam = layerCoreProps.getCaptureSourceString();
                            let capturePresetKey = layerCoreProps.captureUsesPreset() ? layerCoreProps.capturePresetsComboBox.currentText : "";
                            if (captureParam !== "" || capturePresetKey !== "") {
                                root.layerItem.layerIdx = root.placeNewLayer(CPlay.slides.selected.addLayer(layerCoreProps.layerTitle.text, layerCoreProps.typeComboBox.currentIndex + 1, captureParam, layerCoreProps.stereoscopicModeForLayer.currentIndex, layerCoreProps.gridModeForLayer.currentIndex));
                                if (capturePresetKey !== "") {
                                    root.layerItem.layerCapturePresetKey = capturePresetKey;
                                }
                                if (layerCoreProps.captureTargetNode() !== "") {
                                    root.layerItem.layerCaptureTargetNode = layerCoreProps.captureTargetNode();
                                }
                                // "Master sends content to nodes" enables Node stream on the new layer immediately.
                                if (!layerCoreProps.captureNodeTargeted && !layerCoreProps.captureMasterOnly && layerCoreProps.nodeSourceComboBox.currentIndex === 1) {
                                    root.layerItem.layerNodeStreamOutputEnabled = true;
                                } else if (layerCoreProps.captureMasterOnly) {
                                    // "Master only": the layer captures on the master and is not synced to the nodes.
                                    root.layerItem.layerExistOnMasterOnly = true;
                                    CPlay.slides.needsSync = true;
                                }
                                root.visible = false;
                                CPlay.slides.updateSelectedSlide();
                                root.hostWindow.video.focus = true;
                            }
                        } else if (layerCoreProps.typeComboBox.currentText === "Stream") {
                            if(layerCoreProps.streamsLayout.customEntry){
                                root.layerItem.layerIdx = root.placeNewLayer(CPlay.slides.selected.addLayer(layerCoreProps.layerTitle.text, layerCoreProps.typeComboBox.currentIndex + 1, layerCoreProps.streamCustomEntryField.text, layerCoreProps.stereoscopicModeForLayer.currentIndex, layerCoreProps.gridModeForLayer.currentIndex));
                            }
                            else if(layerCoreProps.streamsLayout.mediaMtxEntry){
                                // MediaMTX streams resolve to a plain RTSP URL, so they behave like a custom path.
                                root.layerItem.layerIdx = root.placeNewLayer(CPlay.slides.selected.addLayer(layerCoreProps.layerTitle.text, layerCoreProps.typeComboBox.currentIndex + 1, layerCoreProps.mediaMtxStreamsComboBox.currentValue, layerCoreProps.stereoscopicModeForLayer.currentIndex, layerCoreProps.gridModeForLayer.currentIndex));
                            }
                            else {
                                root.layerItem.layerIdx = root.placeNewLayer(CPlay.slides.selected.addLayer(layerCoreProps.layerTitle.text, layerCoreProps.typeComboBox.currentIndex + 1, layerCoreProps.streamsComboBox.currentValue, layerCoreProps.stereoscopicModeForLayer.currentIndex, layerCoreProps.gridModeForLayer.currentIndex));
                                // Remember which predefined entry this layer was created from (the entry title), so each machine in the cluster can resolve its own local path from data/predefined-streams.json. Custom paths keep an empty key and use the file path verbatim.
                                root.layerItem.layerStreamKey = layerCoreProps.streamsComboBox.currentText;
                            }
                            // "Master sends content to nodes" enables Node stream on the new layer immediately.
                            if (layerCoreProps.nodeSourceComboBox.currentIndex === 1) {
                                root.layerItem.layerNodeStreamOutputEnabled = true;
                            }
                            root.visible = false;
                            CPlay.slides.updateSelectedSlide();
                            root.hostWindow.video.focus = true;
                        } else if (layerCoreProps.typeComboBox.currentText === "YouTube") {
                            if (layerCoreProps.youtubeUrlField.text.trim() !== "") {
                                root.layerItem.layerIdx = root.placeNewLayer(CPlay.slides.selected.addLayer(layerCoreProps.layerTitle.text, layerCoreProps.typeComboBox.currentIndex + 1, layerCoreProps.youtubeUrlField.text.trim(), layerCoreProps.stereoscopicModeForLayer.currentIndex, layerCoreProps.gridModeForLayer.currentIndex));
                                // "Master sends content to nodes" enables Node stream on the new layer immediately.
                                if (layerCoreProps.nodeSourceComboBox.currentIndex === 1) {
                                    root.layerItem.layerNodeStreamOutputEnabled = true;
                                }
                                root.visible = false;
                                CPlay.slides.updateSelectedSlide();
                                root.hostWindow.video.focus = true;
                            }
                        } else if (layerCoreProps.typeComboBox.currentText === "Text") {
                            root.layerItem.layerIdx = root.placeNewLayer(CPlay.slides.selected.addLayer(layerCoreProps.layerTitle.text, layerCoreProps.typeComboBox.currentIndex + 1, layerCoreProps.textForLayer.text, layerCoreProps.stereoscopicModeForLayer.currentIndex, layerCoreProps.gridModeForLayer.currentIndex));
                            root.visible = false;
                            CPlay.slides.updateSelectedSlide();
                            root.hostWindow.video.focus = true;
                        } else if (layerCoreProps.typeComboBox.currentText === "MultiVideo") {
                            if (layerCoreProps.fileForLayer.text !== "") {
                                root.layerItem.layerIdx = root.placeNewLayer(CPlay.slides.selected.addLayer(layerCoreProps.layerTitle.text, layerCoreProps.typeComboBox.currentIndex + 1, layerCoreProps.fileForLayer.text, 0, 0));
                                root.visible = false;
                                CPlay.slides.updateSelectedSlide();
                                root.hostWindow.video.focus = true;
                            }
                        } else if (layerCoreProps.typeComboBox.currentText === "Control") {
                            let controlPath = layerCoreProps.controlOperationComboBox.currentText + ":" + layerCoreProps.controlParameterField.text;
                            root.layerItem.layerIdx = root.placeNewLayer(CPlay.slides.selected.addLayer(layerCoreProps.layerTitle.text, layerCoreProps.typeComboBox.currentIndex + 1, controlPath, 0, 0));
                            root.visible = false;
                            CPlay.slides.updateSelectedSlide();
                            root.hostWindow.video.focus = true;
                        } else if (layerCoreProps.typeComboBox.currentText === "TCP") {
                            if (layerCoreProps.tcpCommandsComboBox.currentIndex < 0)
                                return;
                            root.layerItem.layerIdx = root.placeNewLayer(CPlay.slides.selected.addTcpLayer(
                                layerCoreProps.layerTitle.text || layerCoreProps.tcpCommandsComboBox.currentText,
                                layerCoreProps.tcpCommandsComboBox.currentValue));
                            root.visible = false;
                            CPlay.slides.updateSelectedSlide();
                            root.hostWindow.video.focus = true;
                        } else if (layerCoreProps.typeComboBox.currentText === "REST") {
                            let restUrl;
                            if(layerCoreProps.restCommandsLayout.customEntry) {
                                restUrl = layerCoreProps.restCustomUrlField.text;
                            } else {
                                restUrl = layerCoreProps.restCommandsComboBox.currentValue;
                            }
                            root.layerItem.layerIdx = root.placeNewLayer(CPlay.slides.selected.addLayer(layerCoreProps.layerTitle.text, layerCoreProps.typeComboBox.currentIndex + 1, restUrl, 0, 0));
                            // Set method, parameters, ignoreStatus after creation
                            root.layerItem.layerRestMethod = layerCoreProps.restMethodComboBox.currentIndex;
                            root.layerItem.layerRestParameters = layerCoreProps.getRestParametersJson();
                            root.layerItem.layerRestIgnoreStatus = layerCoreProps.restIgnoreStatusCheckBox.checked;
                            root.visible = false;
                            CPlay.slides.updateSelectedSlide();
                            root.hostWindow.video.focus = true;
                        } else if (layerCoreProps.typeComboBox.currentText === "Web") {
                            if (layerCoreProps.webUrlField.text.trim() !== "") {
                                root.layerItem.layerIdx = root.placeNewLayer(CPlay.slides.selected.addLayer(layerCoreProps.layerTitle.text, layerCoreProps.typeComboBox.currentIndex + 1, layerCoreProps.webUrlField.text.trim(), layerCoreProps.stereoscopicModeForLayer.currentIndex, layerCoreProps.gridModeForLayer.currentIndex));
                                root.layerItem.layerWebWidth = layerCoreProps.webWidthSpinBox.value;
                                root.layerItem.layerWebHeight = layerCoreProps.webHeightSpinBox.value;
                                // "Master sends content to nodes" enables Node stream on the new layer immediately.
                                if (layerCoreProps.nodeSourceComboBox.currentIndex === 1) {
                                    root.layerItem.layerNodeStreamOutputEnabled = true;
                                }
                                root.visible = false;
                                CPlay.slides.updateSelectedSlide();
                                root.hostWindow.video.focus = true;
                            }
                        } else if (layerCoreProps.typeComboBox.currentText === "WebRTC") {
                            if (layerCoreProps.whepUrlField.text.trim() !== "") {
                                root.layerItem.layerIdx = root.placeNewLayer(CPlay.slides.selected.addLayer(layerCoreProps.layerTitle.text, layerCoreProps.typeComboBox.currentIndex + 1, layerCoreProps.whepUrlField.text.trim(), layerCoreProps.stereoscopicModeForLayer.currentIndex, layerCoreProps.gridModeForLayer.currentIndex));
                                // The relay is on by default; only an unchecked box changes that.
                                root.layerItem.layerMasterRelay = layerCoreProps.masterRelayCheckBox.checked;
                                root.visible = false;
                                CPlay.slides.updateSelectedSlide();
                                root.hostWindow.video.focus = true;
                            }
                        } else if (layerCoreProps.fileForLayer.text !== "") {
                            root.layerItem.layerIdx = root.placeNewLayer(CPlay.slides.selected.addLayer(layerCoreProps.layerTitle.text, layerCoreProps.typeComboBox.currentIndex + 1, layerCoreProps.fileForLayer.text, layerCoreProps.stereoscopicModeForLayer.currentIndex, layerCoreProps.gridModeForLayer.currentIndex));
                            root.visible = false;
                            CPlay.slides.updateSelectedSlide();
                            root.hostWindow.video.focus = true;
                        }
                    }
                }

                ToolTip {
                    text: PresentationSettings.addNewLayersToTop ? qsTr("Add layer to top of list") : qsTr("Add layer to bottom of list")
                }
            }
            Item {
                // spacer item
                Layout.fillWidth: true
            }
        }
    }
}
