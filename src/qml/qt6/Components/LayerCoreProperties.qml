/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Window
import QtQuick.Layouts
import QtQuick.Controls

import org.kde.kirigami as Kirigami
import org.ctoolbox.cplay

GridLayout {
    id: root
    columnSpacing: 2
    columns: 2
    rowSpacing: 8

    // Only handle right clicks so the source control keeps its normal left-click behavior.
    component SourceCopyArea: MouseArea {
        id: copyArea
        acceptedButtons: Qt.RightButton
        property string identifier: ""
        property string copyText: qsTr("Copy source identifier")
        property bool showAudioIdentifier: false
        property string audioIdentifier: ""

        onClicked: (mouse) => copyMenu.popup(mouse.x, mouse.y)

        Menu {
            id: copyMenu
            objectName: "sourceIdentifierMenu"
            MenuItem {
                text: copyArea.copyText
                enabled: copyArea.identifier !== ""
                onTriggered: CPlay.copyToClipboard(copyArea.identifier)
            }
            MenuItem {
                text: qsTr("Copy audio device identifier")
                visible: copyArea.showAudioIdentifier
                enabled: copyArea.audioIdentifier !== ""
                onTriggered: CPlay.copyToClipboard(copyArea.audioIdentifier)
            }
        }
    }

    property bool showSpacers: false
    property bool showTitleParams: true
    property bool showGridParams: true
    property bool showStereoParams: true
    // Where the nodes get their content from for live source layers (DirectShow, Spout, Stream,
    // YouTube). Hidden in contexts where Node stream does not apply (e.g. the floating window).
    property bool showNodeSourceParams: true

    property alias typeComboBox: typeComboBoxItem
    property alias fileForLayer: fileForLayer
    property alias layerTitle: layerTitle
    property alias streamsLayout: streamsLayout
    property alias streamsComboBox: streamsComboBox
    property alias streamCustomEntryField: streamCustomEntryField
    property alias youtubeUrlField: youtubeUrlField
    property alias mediaMtxServerComboBox: mediaMtxServerComboBox
    property alias mediaMtxStreamsComboBox: mediaMtxStreamsComboBox
    property alias ndiSenderComboBox: ndiSenderComboBox
    property alias spoutSenderComboBox: spoutSenderComboBox
    property alias omtSenderComboBox: omtSenderComboBox
    property alias directShowVideoDeviceComboBox: directShowVideoDeviceComboBoxItem
    property alias directShowAudioDeviceComboBox: directShowAudioDeviceComboBoxItem
    property alias directShowPresetsLayout: directShowPresetsLayout
    property alias directShowPresetsComboBox: directShowPresetsComboBoxItem
    property alias whepUrlField: whepUrlField
    property alias webUrlField: webUrlField
    property alias webWidthSpinBox: webWidthSpinBox
    property alias webHeightSpinBox: webHeightSpinBox
    property alias masterRelayCheckBox: masterRelayCheckBox
    property alias stereoscopicModeForLayer: stereoscopicModeForLayer
    property alias gridModeForLayer: gridModeForLayer
    property alias textForLayer: textForLayer
    property alias controlOperationComboBox: controlOperationComboBoxItem
    property alias controlParameterField: controlParameterField
    property alias restCommandsLayout: restCommandsLayoutItem
    property alias restCommandsComboBox: restCommandsComboBox
    property alias tcpCommandsComboBox: tcpCommandsComboBox
    property alias restCustomUrlField: restCustomUrlFieldItem
    property alias restMethodComboBox: restMethodComboBoxItem
    property alias restIgnoreStatusCheckBox: restIgnoreStatusCheckBox
    property alias nodeSourceComboBox: nodeSourceComboBoxItem
    property alias capturePresetsLayout: capturePresetsLayout
    property alias capturePresetsComboBox: capturePresetsComboBoxItem
    property alias captureNodeComboBox: captureNodeComboBox

    // Local capture sources reported by the cluster nodes, available with any capture backend.
    property var captureNodes: CPlay.captureNodes
    property string selectedCaptureNodeRole: ""
    onSelectedCaptureNodeRoleChanged: Qt.callLater(updateCaptureNodeIndex)
    // "Master only": the master captures its own source (predefined setup or custom selection) and
    // the layer is created as a master only layer, so the nodes never get it.
    property bool captureMasterOnly: false
    onCaptureMasterOnlyChanged: Qt.callLater(updateCaptureNodeIndex)
    property string selectedRemoteSpout: ""
    property string selectedRemoteVideo: ""
    property string selectedRemoteAudio: ""
    property var captureTargetNodeRow: {
        for (let i = 0; i < captureNodes.length; ++i)
            if (captureNodes[i].role === selectedCaptureNodeRole) return captureNodes[i];
        return null;
    }
    property bool captureNodeTargeted: selectedCaptureNodeRole !== ""
    property bool nodeCaptureType: typeComboBoxItem.currentText === "Capture" || typeComboBoxItem.currentText === "Spout" || typeComboBoxItem.currentText === "DirectShow"
    property var directShowVideoDevices: captureNodeTargeted && typeComboBoxItem.currentText === "DirectShow"
        ? (captureTargetNodeRow ? captureTargetNodeRow.videoDevices : []) : (CPlay.directShowModel ? CPlay.directShowModel.videoDevices : [])
    property var directShowAudioDevices: captureNodeTargeted && typeComboBoxItem.currentText === "DirectShow"
        ? (captureTargetNodeRow ? captureTargetNodeRow.audioDevices : []) : (CPlay.directShowModel ? CPlay.directShowModel.audioDevices : [])

    // True when data/predefined-captures.json provides at least one enabled capture setup.
    property bool capturePresetAvailable: !!CPlay.capturePresetsModel && CPlay.capturePresetsModel.numberOfPresets > 0
    readonly property var captureGangingValues: ["", "off", "2x1", "1x2", "2x2", "3x1", "1x3", "4x1", "1x4"]
    // Capture backends compiled into this build ("datapath", "blackmagic"); ganging is Datapath only.
    readonly property var captureBackends: CPlay.captureModel && CPlay.captureModel.backends.length > 0 ? CPlay.captureModel.backends : ["datapath"]
    readonly property string captureBackend: captureBackendComboBox.currentIndex >= 0 && captureBackendComboBox.currentIndex < captureBackends.length
                                             ? captureBackends[captureBackendComboBox.currentIndex] : "datapath"
    readonly property bool captureDatapathOptions: captureBackend === "datapath"

    // True when data/predefined-directshows.json provides at least one enabled capture setup.
    property bool directShowPresetAvailable: CPlay.directShowPresetsModel && CPlay.directShowPresetsModel.numberOfPresets > 0

    // MediaMTX support is a build option (BUILD_CPLAY_WITH_MEDIA_MTX); in builds without it the
    // models simply do not exist on app, so this stays false and the MediaMTX stream picker is hidden.
    property bool mediaMtxAvailable: !!CPlay.mediaMtxServersModel && !!CPlay.mediaMtxModel

    // The audio device selected in the DirectShow section; an empty string means "No audio capture"
    // (the first entry of the audio combobox) or that no selection is available.
    property string directShowAudioDeviceSelection: {
        if (directShowAudioDeviceComboBoxItem.currentIndex <= 0)
            return "";
        return directShowAudioDeviceComboBoxItem.currentText;
    }

    property string restParametersJson: ""
    property var restObsActionNames: [qsTr("Set Profile"), qsTr("Set Scene"), qsTr("Set Scene Collection"), qsTr("Custom")]

    // The layer title auto-filled from the last fetched YouTube video ("" = none). While
    // layerTitle still holds this exact value, a newer fetch may replace it; any other content
    // is user input and must never be overwritten by later fetches.
    property string youtubeAutoFilledTitle: ""

    function resetValues() {
        typeComboBoxItem.currentIndex = 0;
        fileForLayer.text = "";
        layerTitle.text = "";
        masterRelayCheckBox.checked = true;
        restObsConnectCheckBox.checked = false;
        restObsActionComboBox.currentIndex = 0;
        restObsOptionComboBox.currentIndex = -1;
        restObsCustomRequestType.text = "SetCurrentProgramScene";
        restCoreParamsModel.clear();
        for (let sm = 0; sm < stereoscopicModeForLayerList.count; ++sm) {
            if (stereoscopicModeForLayerList.get(sm).value === PresentationSettings.defaultStereoModeForLayers) {
                stereoscopicModeForLayer.currentIndex = sm;
                break;
            }
        }
        for (let gm = 0; gm < gridModeForLayerList.count; ++gm) {
            if (gridModeForLayerList.get(gm).value === PresentationSettings.defaultGridModeForLayers) {
                gridModeForLayer.currentIndex = gm;
                break;
            }
        }
        directShowPresetsLayout.customEntry = false;
        capturePresetsLayout.customEntry = false;
        selectedCaptureNodeRole = "";
        captureMasterOnly = false;
        // Drop any in-flight YouTube metadata fetch and its auto-filled title.
        youtubeFetchTimer.stop();
        youtubeAutoFilledTitle = "";
        if (CPlay.ytdlpMetadataModel) {
            CPlay.ytdlpMetadataModel.clear();
        }

        resetNodeSourceDefault();
    }

    function resetNodeSourceDefault() {
        if (!nodeSourceComboBoxItem)
            return;
        var enabled = false;
        if (showNodeSourceParams && CPlay.hasNodeStream) {
            switch (typeComboBoxItem.currentText) {
            case "DirectShow": enabled = StreamSettings.nodeStreamDefaultDirectShow; break;
            case "Spout": enabled = StreamSettings.nodeStreamDefaultSpout; break;
            case "Stream": enabled = StreamSettings.nodeStreamDefaultStream; break;
            case "YouTube": enabled = StreamSettings.nodeStreamDefaultYouTube; break;
            // The master renders the page once and streams it, so all nodes show the same frame.
            // Each node can render the page itself instead (see the hint under the combo box).
            case "Web": enabled = true; break;
            }
        }
        nodeSourceComboBoxItem.currentIndex = enabled ? 1 : 0;
    }

    // True when the Capture layer is created from a predefined setup (rather than a custom input).
    function captureUsesPreset() {
        return capturePresetAvailable && !captureNodeTargeted && !capturePresetsLayout.customEntry && capturePresetsComboBoxItem.currentIndex >= 0;
    }

    // Index 0 is "All machines", 1 is "Master only" and the nodes follow.
    function updateCaptureNodeIndex() {
        var index = captureMasterOnly ? 1 : 0;
        for (let i = 0; i < captureNodes.length; ++i)
            if (captureNodes[i].role === selectedCaptureNodeRole) index = i + 2;
        captureNodeComboBox.currentIndex = index;
    }

    // Role of the only node that captures, or "" when every machine resolves its own source.
    function captureTargetNode() {
        return selectedCaptureNodeRole;
    }

    // Mirrors the selected node input onto the custom input number and the layer title.
    function applyCaptureNodeInput() {
        var row = captureTargetNodeRow;
        if (!row)
            return;
        var idx = captureNodeInputComboBox.currentIndex;
        if (idx >= 0 && idx < row.inputSources.length) {
            let m = /^(\w+):(\d+)/.exec(row.inputSources[idx]);
            if (m) {
                let backendIndex = root.captureBackends.indexOf(m[1].toLowerCase());
                if (backendIndex >= 0)
                    captureBackendComboBox.currentIndex = backendIndex;
                captureInputSpinBox.value = parseInt(m[2]);
            }
        }
        if (layerTitle.text === "" || layerTitle.text.startsWith("Capture:") || layerTitle.text === capturePresetsComboBoxItem.currentText)
            layerTitle.text = "Capture:" + row.role + ":" + captureInputSpinBox.value;
    }

    // The Capture layer file path: the selected setup's default source, or the custom selection.
    function getCaptureSourceString() {
        if (!CPlay.captureModel)
            return "";
        if (captureUsesPreset()) {
            let m = CPlay.capturePresetsModel;
            return m.data(m.index(capturePresetsComboBoxItem.currentIndex, 0), Qt.UserRole + 1);
        }
        var datapath = root.captureDatapathOptions;
        return CPlay.captureModel.sourceString(root.captureBackend, captureInputSpinBox.value,
                                             datapath ? captureGangingValues[captureGangingComboBox.currentIndex] : "",
                                             captureDirectGpuCheckBox.checked, captureAudioCheckBox.checked);
    }

    // Returns the video/audio device combination of the currently selected predefined DirectShow setup, or null when none is available.
    function getDirectShowPresetDevices() {
        var m = CPlay.directShowPresetsModel;
        if (!m || directShowPresetsComboBoxItem.currentIndex < 0)
            return null;
        var idx = directShowPresetsComboBoxItem.currentIndex;
        return { video: m.data(m.index(idx, 0), Qt.UserRole), audio: m.data(m.index(idx, 0), Qt.UserRole + 1) };
    }

    // Mirrors the selected predefined setup onto the custom device comboboxes so that switching to the
    // custom options starts from the same devices. Devices not present on this machine are left unselected.
    function applyDirectShowPresetToDevices() {
        var devices = getDirectShowPresetDevices();
        if (!devices || !CPlay.directShowModel)
            return;
        var vi = CPlay.directShowModel.videoDevices.indexOf(devices.video);
        directShowVideoDeviceComboBoxItem.currentIndex = vi >= 0 ? vi : -1;
        var ai = CPlay.directShowModel.audioDevices.indexOf(devices.audio);
        // Index 0 of the audio combobox is "No audio capture"; real devices start at index 1.
        directShowAudioDeviceComboBoxItem.currentIndex = ai >= 0 ? ai + 1 : (devices.audio === "" ? 0 : -1);
    }

    function getRestParametersJson() {
        var arr = [];
        if (isRestObsCommand()) {
            let requestType = restObsRequestType();
            if (requestType !== "") {
                arr.push({"name": "requestType", "value": requestType});
                let optionParameterName = restObsOptionParameterName();
                if (optionParameterName !== "" && restObsOptionComboBox.currentText !== "") {
                    arr.push({"name": "requestData." + optionParameterName, "value": restObsOptionComboBox.currentText});
                }
            }
        }
        for (let i = 0; i < restCoreParamsModel.count; i++) {
            let item = restCoreParamsModel.get(i);
            if (item.paramName !== "") {
                let paramName = isRestObsCommand() && restObsRequestType() !== "" ? "requestData." + item.paramName : item.paramName;
                arr.push({"name": paramName, "value": item.paramValue});
            }
        }
        if (arr.length === 0)
            return "";
        return JSON.stringify(arr);
    }

    function loadRestParametersFromJson(jsonStr) {
        restCoreParamsModel.clear();
        restObsConnectCheckBox.checked = false;
        restObsActionComboBox.currentIndex = 0;
        restObsOptionComboBox.currentIndex = -1;
        restObsCustomRequestType.text = "SetCurrentProgramScene";
        if (!jsonStr || jsonStr === "")
            return;
        try {
            let arr = JSON.parse(jsonStr);
            if (Array.isArray(arr)) {
                for (let i = 0; i < arr.length; i++) {
                    let name = arr[i].name || "";
                    let value = arr[i].value || "";
                    if (name === "requestType") {
                        restObsConnectCheckBox.checked = true;
                        setRestObsActionFromRequestType(value);
                    } else if (name.indexOf("requestData.") === 0) {
                        let dataName = name.substring(12);
                        if (dataName === "profileName" || dataName === "sceneName" || dataName === "sceneCollectionName") {
                            restObsOptionComboBox.editText = value;
                        } else {
                            restCoreParamsModel.append({"paramName": dataName, "paramValue": value});
                        }
                    } else {
                        restCoreParamsModel.append({"paramName": name, "paramValue": value});
                    }
                }
            }
        } catch(e) {
            let pairs = jsonStr.split("&");
            for (let j = 0; j < pairs.length; j++) {
                let eqIdx = pairs[j].indexOf("=");
                if (eqIdx >= 0) {
                    restCoreParamsModel.append({"paramName": pairs[j].substring(0, eqIdx), "paramValue": pairs[j].substring(eqIdx + 1)});
                } else if (pairs[j] !== "") {
                    restCoreParamsModel.append({"paramName": pairs[j], "paramValue": ""});
                }
            }
        }
    }

    ListModel {
        id: restCoreParamsModel
    }

    function isRestObsCommand() {
        return typeComboBoxItem.currentText === "REST" && restCommandsLayoutItem.customEntry === true
            && restObsConnectCheckBox.checked && restMethodComboBoxItem.currentIndex === 4;
    }

    function restObsRequestType() {
        if (!isRestObsCommand())
            return "";
        if (restObsActionComboBox.currentIndex === 0)
            return "SetCurrentProfile";
        if (restObsActionComboBox.currentIndex === 1)
            return "SetCurrentProgramScene";
        if (restObsActionComboBox.currentIndex === 2)
            return "SetCurrentSceneCollection";
        return restObsCustomRequestType.text;
    }

    function restObsOptionParameterName() {
        if (restObsActionComboBox.currentIndex === 0)
            return "profileName";
        if (restObsActionComboBox.currentIndex === 1)
            return "sceneName";
        if (restObsActionComboBox.currentIndex === 2)
            return "sceneCollectionName";
        return "";
    }

    function ensureRestCustomObsExample() {
        if (!isRestObsCommand() || restObsActionComboBox.currentIndex !== 3)
            return;
        if (restObsCustomRequestType.text === "")
            restObsCustomRequestType.text = "SetCurrentProgramScene";
        for (let i = 0; i < restCoreParamsModel.count; i++) {
            if (restCoreParamsModel.get(i).paramName === "sceneName")
                return;
        }
        restCoreParamsModel.append({"paramName": "sceneName", "paramValue": "Scene"});
    }

    function setRestObsActionFromRequestType(requestType) {
        if (requestType === "SetCurrentProfile") {
            restObsActionComboBox.currentIndex = 0;
        } else if (requestType === "SetCurrentProgramScene") {
            restObsActionComboBox.currentIndex = 1;
        } else if (requestType === "SetCurrentSceneCollection") {
            restObsActionComboBox.currentIndex = 2;
        } else {
            restObsActionComboBox.currentIndex = 3;
            restObsCustomRequestType.text = requestType;
            ensureRestCustomObsExample();
        }
    }

    function updateRestObsOptions() {
        if (!isRestObsCommand() || restObsActionComboBox.currentIndex === 3 || restCustomUrlFieldItem.text === "")
            return;
        CPlay.wwsClientModel.updateObsOptions(restCustomUrlFieldItem.text, restObsActionComboBox.currentIndex);
    }

    CPlayFileDialog {
        id: fileToLoadAsImageLayerDialog
        property bool acceptedOnes: false

        parentWindow: root.Window.window
        fileMode: CPlayFileDialog.OpenFile
        currentFolder: fileToLoadAsImageLayerDialog.acceptedOnes ? CPlay.pathToUrl(LocationSettings.imageFileDialogLastLocation) : CPlay.pathToUrl(LocationSettings.imageFileDialogLocation)
        nameFilters: [CPlay.player.supportedImageNameFilters()]
        title: "Choose image file"

        onAccepted: {
            fileForLayer.text = CPlay.player.checkAndCorrectPath(fileToLoadAsImageLayerDialog.selectedFile);
            layerTitle.text = CPlay.player.returnFileBaseName(fileForLayer.text);
            LocationSettings.imageFileDialogLastLocation = CPlay.parentUrl(fileToLoadAsImageLayerDialog.selectedFile);
            LocationSettings.save();
            fileToLoadAsImageLayerDialog.acceptedOnes = true;
        }
    }
    CPlayFileDialog {
        id: fileToLoadAsPdfLayerDialog
        property bool acceptedOnes: false

        parentWindow: root.Window.window
        fileMode: CPlayFileDialog.OpenFile
        currentFolder: fileToLoadAsPdfLayerDialog.acceptedOnes ? CPlay.pathToUrl(LocationSettings.pdfFileDialogLastLocation) : CPlay.pathToUrl(LocationSettings.pdfFileDialogLocation)
        nameFilters: ["PDF files (*.pdf)"]
        title: "Choose pdf file"

        onAccepted: {
            fileForLayer.text = CPlay.player.checkAndCorrectPath(fileToLoadAsPdfLayerDialog.selectedFile);
            layerTitle.text = CPlay.player.returnFileBaseName(fileForLayer.text);
            LocationSettings.pdfFileDialogLastLocation = CPlay.parentUrl(fileToLoadAsPdfLayerDialog.selectedFile);
            LocationSettings.save();
            fileToLoadAsPdfLayerDialog.acceptedOnes = true;
        }
    }
    CPlayFileDialog {
        id: fileToLoadAsVideoLayerDialog
        property bool acceptedOnes: false

        parentWindow: root.Window.window
        fileMode: CPlayFileDialog.OpenFile
        currentFolder: fileToLoadAsVideoLayerDialog.acceptedOnes ? CPlay.pathToUrl(LocationSettings.videoFileDialogLastLocation) : CPlay.pathToUrl(LocationSettings.videoFileDialogLocation)
        title: "Choose video file"

        onAccepted: {
            fileForLayer.text = CPlay.player.checkAndCorrectPath(fileToLoadAsVideoLayerDialog.selectedFile);
            layerTitle.text = CPlay.player.returnFileBaseName(fileForLayer.text);
            LocationSettings.videoFileDialogLastLocation = CPlay.parentUrl(fileToLoadAsVideoLayerDialog.selectedFile);
            LocationSettings.save();
            fileToLoadAsVideoLayerDialog.acceptedOnes = true;
        }
    }
    CPlayFileDialog {
        id: fileToLoadAsAudioLayerDialog
        property bool acceptedOnes: false

        parentWindow: root.Window.window
        fileMode: CPlayFileDialog.OpenFile
        currentFolder: fileToLoadAsAudioLayerDialog.acceptedOnes ? CPlay.pathToUrl(LocationSettings.audioFileDialogLastLocation) : CPlay.pathToUrl(LocationSettings.audioFileDialogLocation)
        title: "Choose audio file"

        onAccepted: {
            fileForLayer.text = CPlay.player.checkAndCorrectPath(fileToLoadAsAudioLayerDialog.selectedFile);
            layerTitle.text = CPlay.player.returnFileBaseName(fileForLayer.text);
            LocationSettings.audioFileDialogLastLocation = CPlay.parentUrl(fileToLoadAsAudioLayerDialog.selectedFile);
            LocationSettings.save();
            fileToLoadAsAudioLayerDialog.acceptedOnes = true;
        }
    }

    CPlayFileDialog {
        id: fileToLoadAsMultiVideoLayerDialog
        property bool acceptedOnes: false

        parentWindow: root.Window.window
        fileMode: CPlayFileDialog.OpenFile
        currentFolder: fileToLoadAsMultiVideoLayerDialog.acceptedOnes ? CPlay.pathToUrl(LocationSettings.videoFileDialogLastLocation) : CPlay.pathToUrl(LocationSettings.videoFileDialogLocation)
        nameFilters: ["Multi-Video composition files (*.cplaymulti *.json)", "All files (*)"]
        title: "Choose multi-video composition JSON"

        onAccepted: {
            fileForLayer.text = CPlay.player.checkAndCorrectPath(fileToLoadAsMultiVideoLayerDialog.selectedFile);
            layerTitle.text = CPlay.player.returnFileBaseName(fileForLayer.text);
            LocationSettings.videoFileDialogLastLocation = CPlay.parentUrl(fileToLoadAsMultiVideoLayerDialog.selectedFile);
            LocationSettings.save();
            fileToLoadAsMultiVideoLayerDialog.acceptedOnes = true;
        }
    }
    CPlayFileDialog {
        id: fileToLoadAsShaderLayerDialog

        parentWindow: root.Window.window
        fileMode: CPlayFileDialog.OpenFile
        currentFolder: CPlay.pathToUrl(LocationSettings.shaderFileDialogLastLocation)
        nameFilters: ["Shader files (*.fs *.isf *.frag *.glsl)", "All files (*)"]
        title: "Choose shader file"

        onAccepted: {
            fileForLayer.text = CPlay.player.checkAndCorrectPath(fileToLoadAsShaderLayerDialog.selectedFile);
            layerTitle.text = CPlay.player.returnFileBaseName(fileForLayer.text);
            LocationSettings.shaderFileDialogLastLocation = CPlay.parentUrl(fileToLoadAsShaderLayerDialog.selectedFile);
            LocationSettings.save();
        }
    }
    Loader {
        id: shaderBrowserLoader

        active: false
        visible: false

        sourceComponent: ShaderBrowser {
            currentFile: fileForLayer.text
            parentWindow: root.Window.window

            onChosen: file => {
                fileForLayer.text = CPlay.player.checkAndCorrectPath(file);
                layerTitle.text = CPlay.player.returnFileBaseName(file);
            }
            onVisibleChanged: {
                if (!visible)
                    Qt.callLater(() => shaderBrowserLoader.active = false);
            }
        }
    }

    Label {
        Layout.alignment: Qt.AlignRight
        font.pointSize: 9
        text: qsTr("Type:")
    }
    ComboBox {
        id: typeComboBoxItem

        Layout.fillWidth: true
        model: CPlay.slides.selected.layersTypeModel
        textRole: "typeName"

        onCurrentTextChanged: root.resetNodeSourceDefault()

        onActivated: {
            root.selectedCaptureNodeRole = "";
            root.captureMasterOnly = false;
            if (root.nodeCaptureType) CPlay.refreshCaptureNodes();
            // A layer-type switch invalidates any in-flight YouTube metadata fetch.
            youtubeFetchTimer.stop();
            if (typeComboBoxItem.currentText !== "YouTube") {
                root.youtubeAutoFilledTitle = "";
                if (CPlay.ytdlpMetadataModel) {
                    CPlay.ytdlpMetadataModel.clear();
                }
            }
            if (typeComboBoxItem.currentText === "NDI") {
                CPlay.ndiSendersModel.updateSendersList();
                ndiSenderComboBox.currentIndex = CPlay.ndiSendersModel.numberOfSenders - 1;
                layerTitle.text = ndiSenderComboBox.currentText;
            }
            else if (typeComboBoxItem.currentText === "Spout") {
                CPlay.spoutSendersModel.updateSendersList();
                spoutSenderComboBox.currentIndex = CPlay.spoutSendersModel.numberOfSenders - 1;
                layerTitle.text = spoutSenderComboBox.currentText;
            }
            else if (typeComboBoxItem.currentText === "OMT") {
                CPlay.omtSendersModel.updateSendersList();
                omtSenderComboBox.currentIndex = CPlay.omtSendersModel.numberOfSenders - 1;
                layerTitle.text = omtSenderComboBox.currentText;
            }
            else if (typeComboBoxItem.currentText === "DirectShow") {
                if (CPlay.directShowModel) {
                    CPlay.directShowModel.updateDeviceLists();
                    directShowVideoDeviceComboBoxItem.currentIndex = root.directShowVideoDevices.length - 1;
                    // Index 0 of the audio combobox is "No audio capture"; default to the last real device.
                    directShowAudioDeviceComboBoxItem.currentIndex = root.directShowAudioDevices.length;
                }
                if (root.directShowPresetAvailable) {
                    // Predefined setups exist: default to the first one, like Stream layers do.
                    directShowPresetsLayout.customEntry = false;
                    directShowPresetsComboBoxItem.currentIndex = 0;
                    root.applyDirectShowPresetToDevices();
                    layerTitle.text = directShowPresetsComboBoxItem.currentText;
                } else {
                    layerTitle.text = "DirectShow:" + (directShowVideoDeviceComboBoxItem.currentText || "");
                }
            }
            else if (typeComboBoxItem.currentText === "Capture") {
                if (CPlay.captureModel) {
                    CPlay.captureModel.updateInputList();
                    CPlay.captureModel.refreshNodes();
                }
                root.selectedCaptureNodeRole = "";
                if (CPlay.capturePresetsModel)
                    CPlay.capturePresetsModel.updatePresetsList();
                if (root.capturePresetAvailable) {
                    capturePresetsLayout.customEntry = false;
                    capturePresetsComboBoxItem.currentIndex = 0;
                    layerTitle.text = capturePresetsComboBoxItem.currentText;
                } else {
                    layerTitle.text = "Capture:" + captureInputSpinBox.value;
                }
            }
            else if (typeComboBoxItem.currentText === "Stream") {
                CPlay.streamsModel.updateStreamsList();
                streamsLayout.customEntry = false;
                streamsLayout.mediaMtxEntry = false;
                streamsComboBox.currentIndex = 0;
                streamCustomEntryField.text = "";
                layerTitle.text = streamsComboBox.currentText;
            }
            else if (typeComboBoxItem.currentText === "Control") {
                controlOperationComboBoxItem.currentIndex = 0;
                layerTitle.text = "Ctrl:" + controlOperationComboBoxItem.currentText;
            }
            else if (typeComboBoxItem.currentText === "REST") {
                CPlay.httpClientModel.updateCommandsList();
                restCommandsLayoutItem.customEntry = false;
                restCommandsComboBox.currentIndex = 0;
                layerTitle.text = restCommandsComboBox.currentText;
                let idx = restCommandsComboBox.currentIndex;
                restCustomUrlFieldItem.text = CPlay.httpClientModel.data(CPlay.httpClientModel.index(idx, 0), Qt.UserRole + 1);
                restMethodComboBoxItem.currentIndex = CPlay.httpClientModel.data(CPlay.httpClientModel.index(idx, 0), Qt.UserRole + 2);
                root.loadRestParametersFromJson(CPlay.httpClientModel.data(CPlay.httpClientModel.index(idx, 0), Qt.UserRole + 3));
                restIgnoreStatusCheckBox.checked = CPlay.httpClientModel.data(CPlay.httpClientModel.index(idx, 0), Qt.UserRole + 4) || false;
            }
            else if (typeComboBoxItem.currentText === "WebRTC") {
                whepUrlField.text = "";
            }
            else if (typeComboBoxItem.currentText === "Web") {
                webUrlField.text = "";
                layerTitle.text = "";
            }
            else if (typeComboBoxItem.currentText === "YouTube") {
                youtubeUrlField.text = "";
                layerTitle.text = "";
            }
            else {
                layerTitle.text = "";
                fileForLayer.text = "";
            }
        }
    }
    Item {
        visible: root.showSpacers
        Layout.fillWidth: true
    }

    Label {
        Layout.alignment: Qt.AlignRight
        font.pointSize: 9
        text: qsTr("File:")
        visible: typeComboBoxItem.currentText != "Stream" && typeComboBoxItem.currentText != "YouTube" && typeComboBoxItem.currentText != "DirectShow"&& typeComboBoxItem.currentText != "NDI" && typeComboBoxItem.currentText != "Spout" && typeComboBoxItem.currentText != "OMT" && typeComboBoxItem.currentText != "WebRTC" && typeComboBoxItem.currentText != "Text" && typeComboBoxItem.currentText != "Control" && typeComboBoxItem.currentText != "REST" && typeComboBoxItem.currentText != "TCP" && typeComboBoxItem.currentText != "Capture" && typeComboBoxItem.currentText != "Web"
    }
    RowLayout {
        Layout.fillWidth: true
        visible: typeComboBoxItem.currentText != "Stream" && typeComboBoxItem.currentText != "YouTube" && typeComboBoxItem.currentText != "DirectShow" && typeComboBoxItem.currentText != "NDI" && typeComboBoxItem.currentText != "Spout" && typeComboBoxItem.currentText != "OMT" && typeComboBoxItem.currentText != "WebRTC" && typeComboBoxItem.currentText != "Text" && typeComboBoxItem.currentText != "Control" && typeComboBoxItem.currentText != "REST" && typeComboBoxItem.currentText != "TCP" && typeComboBoxItem.currentText != "Capture" && typeComboBoxItem.currentText != "Web"

        TextField {
            id: fileForLayer

            Layout.fillWidth: true
            Layout.preferredWidth: font.pointSize * 17
            placeholderText: "Path to file"
            text: ""

            onEditingFinished: {}

            DropArea {
                id: dropAreaFileForLayer

                property int layerType: -1

                anchors.fill: parent
                keys: ["text/uri-list"]

                onDropped: function(drop) {
                    if(CPlay.slides.selected.layersEnabled){
                        layerType = CPlay.slides.selected.getLayerTypeBasedOnMime(drop.urls[0]);
                        if(layerType > 0 && layerType < typeComboBoxItem.count) {
                            if (layerType !== typeComboBoxItem.currentIndex + 1) {
                                typeComboBoxItem.currentIndex = layerType - 1;
                            }
                            fileForLayer.text = CPlay.player.checkAndCorrectPath(drop.urls[0]);
                            layerTitle.text = CPlay.player.returnFileBaseName(fileForLayer.text);
                        }
                    }
                }
            }

            ToolTip {
                text: qsTr("Path to file for layer")
            }
        }
        ToolButton {
            id: fileToLoadAsLayerButton

            focusPolicy: Qt.NoFocus
            icon.height: 16
            icon.name: "document-open"
            text: ""

            onClicked: {
                if (typeComboBoxItem.currentText === "Image")
                    fileToLoadAsImageLayerDialog.open();
                else if (typeComboBoxItem.currentText === "PDF")
                    fileToLoadAsPdfLayerDialog.open();
                else if (typeComboBoxItem.currentText === "Video")
                    fileToLoadAsVideoLayerDialog.open();
                else if (typeComboBoxItem.currentText === "Audio")
                    fileToLoadAsAudioLayerDialog.open();
                else if (typeComboBoxItem.currentText === "MultiVideo")
                    fileToLoadAsMultiVideoLayerDialog.open();
                else if (typeComboBoxItem.currentText === "Shader")
                    fileToLoadAsShaderLayerDialog.open();
            }
        }
        Button {
            focusPolicy: Qt.NoFocus
            icon.height: 16
            icon.name: "view-preview"
            text: qsTr("Browse")
            visible: typeComboBoxItem.currentText === "Shader"

            onClicked: {
                shaderBrowserLoader.active = true;
                shaderBrowserLoader.item.requestActivate();
            }

            ToolTip {
                text: qsTr("Choose a shader by what it looks like, from those that come with C-Play and your own")
            }
        }
    }

    Label {
        Layout.alignment: Qt.AlignRight
        text: qsTr("URL:")
        visible: typeComboBoxItem.currentText === "YouTube"
    }
    RowLayout {
        Layout.fillWidth: true
        visible: typeComboBoxItem.currentText === "YouTube"

        TextField {
            id: youtubeUrlField

            Layout.fillWidth: true
            Layout.preferredWidth: font.pointSize * 17
            placeholderText: "https://www.youtube.com/watch?v=..."
            text: ""

            // Debounced metadata fetch while the user types/pastes a URL; the fetched video
            // title is used to pre-fill the layer name (see youtubeTitleConnections below).
            onTextChanged: {
                // Any change invalidates the previous fetch - drop its state so the status line
                // never shows info for a URL that is no longer in the field, and "Fetching..."
                // appears immediately instead of a stale result.
                if (CPlay.ytdlpMetadataModel) {
                    CPlay.ytdlpMetadataModel.clear();
                }
                if (typeComboBoxItem.currentText === "YouTube" && CPlay.isYouTubeUrl(text.trim())) {
                    youtubeFetchTimer.restart();
                } else {
                    youtubeFetchTimer.stop();
                }
            }

            ToolTip {
                text: qsTr("Single YouTube video URL (watch / shorts / youtu.be)")
            }
        }
    }

    // Resolves the pasted YouTube URL ~0.7 s after the last keystroke so one yt-dlp process is
    // spawned per pause in typing, not per character.
    Timer {
        id: youtubeFetchTimer
        interval: 700
        repeat: false
        onTriggered: {
            if (CPlay.ytdlpMetadataModel) {
                CPlay.ytdlpMetadataModel.fetch(youtubeUrlField.text.trim());
            }
        }
    }

    // Pre-fills the layer name with the fetched video title. Only fills an empty field or one
    // that still holds a previously auto-filled title - never overwrites user input. The title
    // is truncated to fit the field's maximumLength (30 characters).
    Connections {
        id: youtubeTitleConnections
        target: CPlay.ytdlpMetadataModel

        function onDataChanged() {
            if (typeComboBoxItem.currentText !== "YouTube" || !CPlay.ytdlpMetadataModel)
                return;
            const fetchedTitle = CPlay.ytdlpMetadataModel.title;
            if (fetchedTitle === "")
                return; // fetch started or failed - keep whatever is in the field
            if (layerTitle.text === "" || layerTitle.text === root.youtubeAutoFilledTitle) {
                // fetchedTitle is a JS string - use substring(), not QString's left().
                const t = fetchedTitle.length > layerTitle.maximumLength ? fetchedTitle.substring(0, layerTitle.maximumLength) : fetchedTitle;
                layerTitle.text = t;
                root.youtubeAutoFilledTitle = t;
            }
        }
    }

    Label {
        Layout.alignment: Qt.AlignRight
        text: qsTr("Path:")
        visible: typeComboBoxItem.currentText === "Stream"
    }
    RowLayout {
        id: streamsLayout
        Layout.fillWidth: true
        visible: typeComboBoxItem.currentText === "Stream"
        property bool customEntry: false
        property bool mediaMtxEntry: false

        ComboBox {
            id: streamsComboBox

            SourceCopyArea {
                anchors.fill: parent
                identifier: streamsComboBox.currentValue ?? ""
            }

            Layout.fillWidth: true
            model: CPlay.streamsModel
            currentIndex: 0
            textRole: "title"
            valueRole: "path"
            visible: streamsLayout.customEntry === false && streamsLayout.mediaMtxEntry === false

            Component.onCompleted: {
                CPlay.streamsModel.updateStreamsList();
                streamsLayout.customEntry = false;
                streamsComboBox.currentIndex = 0;
                layerTitle.text = streamsComboBox.currentText;
            }
            onActivated: {
                layerTitle.text = streamsComboBox.currentText;
            }
        }
        TextField {
            id: streamCustomEntryField

            Layout.fillWidth: true
            Layout.preferredWidth: font.pointSize * 17
            placeholderText: "Stream path (see mpv docs).."
            text: ""
            visible: streamsLayout.customEntry === true

            onEditingFinished: {}

            ToolTip {
                text: qsTr("Stream path (see mpv docs)..")
            }
        }
        ComboBox {
            id: mediaMtxServerComboBox

            Layout.fillWidth: true
            Layout.preferredWidth: font.pointSize * 8
            model: CPlay.mediaMtxServersModel
            textRole: "name"
            currentIndex: 0
            visible: root.mediaMtxAvailable && streamsLayout.mediaMtxEntry === true

            onActivated: {
                CPlay.mediaMtxModel.refresh(mediaMtxServerComboBox.currentIndex);
            }

            ToolTip {
                text: qsTr("MediaMTX server (configured in Settings -> MediaMTX Streams)")
            }
        }
        ComboBox {
            id: mediaMtxStreamsComboBox

            Layout.fillWidth: true
            Layout.preferredWidth: font.pointSize * 12
            model: CPlay.mediaMtxModel
            textRole: "name"
            valueRole: "rtspUrl"
            currentIndex: 0
            visible: root.mediaMtxAvailable && streamsLayout.mediaMtxEntry === true

            onActivated: {
                layerTitle.text = mediaMtxStreamsComboBox.currentText;
            }

            ToolTip {
                text: qsTr("Streams published on the selected MediaMTX server")
            }
        }
        ToolButton {
            id: mediaMtxRefreshButton

            focusPolicy: Qt.NoFocus
            icon.height: 16
            icon.name: "view-refresh"
            text: ""
            visible: root.mediaMtxAvailable && streamsLayout.mediaMtxEntry === true
            enabled: root.mediaMtxAvailable && !CPlay.mediaMtxModel.refreshInProgress && CPlay.mediaMtxServersModel.numberOfServers > 0

            onClicked: {
                CPlay.mediaMtxModel.refresh(mediaMtxServerComboBox.currentIndex);
            }

            ToolTip {
                text: qsTr("Fetch stream list from the MediaMTX server")
            }
        }
        ToolButton {
            id: streamComboOrFieldButton

            focusPolicy: Qt.NoFocus
            icon.height: 16
            icon.name: streamsLayout.customEntry ? (root.mediaMtxAvailable ? "network-server" : "gnumeric-object-combo") : (streamsLayout.mediaMtxEntry ? "gnumeric-object-combo" : "text-field")
            text: ""

            onClicked: {
                if(streamsLayout.customEntry) {
                    streamsLayout.customEntry = false;
                    if (root.mediaMtxAvailable) {
                        // custom -> MediaMTX
                        streamsLayout.mediaMtxEntry = true;
                        CPlay.mediaMtxServersModel.updateServersList();
                        layerTitle.text = mediaMtxStreamsComboBox.currentText;
                    } else {
                        // custom -> predefined list (no MediaMTX in this build)
                        CPlay.streamsModel.updateStreamsList();
                        streamsComboBox.currentIndex = 0;
                        layerTitle.text = streamsComboBox.currentText;
                    }
                }
                else if(streamsLayout.mediaMtxEntry) {
                    // MediaMTX -> predefined list
                    streamsLayout.mediaMtxEntry = false;
                    CPlay.streamsModel.updateStreamsList();
                    streamsComboBox.currentIndex = 0;
                    layerTitle.text = streamsComboBox.currentText;
                }
                else {
                    // predefined list -> custom
                    streamsLayout.customEntry = true;
                    layerTitle.text = ""
                }

            }

            ToolTip {
                text: streamsLayout.customEntry ? (root.mediaMtxAvailable ? qsTr("Use MediaMTX server") : qsTr("Use predefined stream list")) : (streamsLayout.mediaMtxEntry ? qsTr("Use predefined stream list") : qsTr("Use custom stream path"))
            }
        }
    }

    // YouTube hint for custom stream paths: mpv resolves YouTube URLs through the external
    // yt-dlp tool, which must be available on each machine opening the URL.
    Label {
        id: youtubeHintLabel

        Layout.columnSpan: 2
        Layout.fillWidth: true
        Layout.leftMargin: 4
        font.pointSize: 9
        font.italic: true
        wrapMode: Text.WordWrap
        visible: typeComboBoxItem.currentText === "Stream" && streamsLayout.customEntry
                 && streamCustomEntryField.text.length > 0
                 && CPlay.isYouTubeUrl(streamCustomEntryField.text)
        color: youtubeHintLabel.text.startsWith("!") ? "crimson" : Kirigami.Theme.neutralTextColor
        text: {
            if (CPlay.resolveYtdlpPath() === "") {
                return qsTr("! YouTube URL - yt-dlp not found. Add yt-dlp.exe next to C-Play.exe (or into <working directory>/plugins/), "
                          + "add it to PATH, or set the path in Settings -> Playback.");
            }
            return qsTr("Each machine that opens the YouTube URL needs yt-dlp. Use a YouTube layer to stream audio and video from the master.");
        }
    }

    Label {
        Layout.alignment: Qt.AlignRight
        text: qsTr("Name:")
        visible: typeComboBoxItem.currentText === "NDI" || typeComboBoxItem.currentText === "Spout" || typeComboBoxItem.currentText === "OMT"
    }
    RowLayout {
        Layout.fillWidth: true
        visible: typeComboBoxItem.currentText === "NDI"

        ComboBox {
            id: ndiSenderComboBox

            SourceCopyArea {
                anchors.fill: parent
                identifier: ndiSenderComboBox.currentIndex >= 0 ? ndiSenderComboBox.currentText : ""
            }

            Layout.fillWidth: true
            model: CPlay.ndiSendersModel
            currentIndex: (CPlay.ndiSendersModel ? CPlay.ndiSendersModel.numberOfSenders - 1 : -1)
            textRole: "typeName"

            Component.onCompleted: {
                if(CPlay.ndiSendersModel){
                    CPlay.ndiSendersModel.updateSendersList();
                    ndiSenderComboBox.currentIndex = CPlay.ndiSendersModel.numberOfSenders - 1;
                    layerTitle.text = ndiSenderComboBox.currentText;
                }
            }
            onActivated: {
                layerTitle.text = ndiSenderComboBox.currentText;
            }
        }
        ToolButton {
            id: updateNdiSendersBox

            focusPolicy: Qt.NoFocus
            icon.height: 16
            icon.name: "view-refresh"
            text: ""

            onClicked: {
                if(CPlay.ndiSendersModel){
                    CPlay.ndiSendersModel.updateSendersList();
                    ndiSenderComboBox.currentIndex = CPlay.ndiSendersModel.numberOfSenders - 1;
                    layerTitle.text = ndiSenderComboBox.currentText;
                }
            }
        }
    }
    RowLayout {
        Layout.fillWidth: true
        visible: typeComboBoxItem.currentText === "Spout"

        ComboBox {
            id: spoutSenderComboBox

            SourceCopyArea {
                anchors.fill: parent
                identifier: spoutSenderComboBox.currentIndex >= 0 ? spoutSenderComboBox.currentText : ""
            }

            Layout.fillWidth: true
            model: root.captureNodeTargeted ? (root.captureTargetNodeRow ? root.captureTargetNodeRow.spoutSenders : []) : CPlay.spoutSendersModel
            currentIndex: root.captureNodeTargeted ? (root.captureTargetNodeRow && root.captureTargetNodeRow.spoutSenders.length > 0 ? 0 : -1) : (CPlay.spoutSendersModel ? CPlay.spoutSendersModel.numberOfSenders - 1 : -1)
            textRole: root.captureNodeTargeted ? "" : "typeName"

            Component.onCompleted: {
                if (root.captureNodeTargeted) {
                    CPlay.refreshCaptureNodes();
                } else if(CPlay.spoutSendersModel){
                    CPlay.spoutSendersModel.updateSendersList();
                    spoutSenderComboBox.currentIndex = CPlay.spoutSendersModel.numberOfSenders - 1;
                    layerTitle.text = spoutSenderComboBox.currentText;
                }
            }
            onModelChanged: {
                if (root.captureNodeTargeted) {
                    currentIndex = root.selectedRemoteSpout === "" ? (count > 0 ? 0 : -1) : model.indexOf(root.selectedRemoteSpout);
                    if (currentIndex >= 0 && root.selectedRemoteSpout === "") {
                        root.selectedRemoteSpout = currentText;
                        layerTitle.text = currentText;
                    }
                }
            }
            onActivated: {
                if (root.captureNodeTargeted) root.selectedRemoteSpout = currentText;
                layerTitle.text = spoutSenderComboBox.currentText;
            }
        }
        ToolButton {
            id: updateSpoutSendersBox

            focusPolicy: Qt.NoFocus
            icon.height: 16
            icon.name: "view-refresh"
            text: ""

            onClicked: {
                if (root.captureNodeTargeted) {
                    CPlay.refreshCaptureNodes();
                } else if(CPlay.spoutSendersModel){
                    CPlay.spoutSendersModel.updateSendersList();
                    spoutSenderComboBox.currentIndex = CPlay.spoutSendersModel.numberOfSenders - 1;
                    layerTitle.text = spoutSenderComboBox.currentText;
                }
            }
        }
    }
    Item {
        visible: root.showSpacers && typeComboBoxItem.currentText === "Spout"
        Layout.fillWidth: true
    }
    RowLayout {
        Layout.fillWidth: true
        visible: typeComboBoxItem.currentText === "OMT"

        ComboBox {
            id: omtSenderComboBox

            SourceCopyArea {
                anchors.fill: parent
                identifier: omtSenderComboBox.currentIndex >= 0 ? omtSenderComboBox.currentText : ""
            }

            Layout.fillWidth: true
            model: CPlay.omtSendersModel
            currentIndex: (CPlay.omtSendersModel ? CPlay.omtSendersModel.numberOfSenders - 1 : -1)
            textRole: "typeName"

            Component.onCompleted: {
                if(CPlay.omtSendersModel){
                    CPlay.omtSendersModel.updateSendersList();
                    omtSenderComboBox.currentIndex = CPlay.omtSendersModel.numberOfSenders - 1;
                    layerTitle.text = omtSenderComboBox.currentText;
                }
            }
            onActivated: {
                layerTitle.text = omtSenderComboBox.currentText;
            }
        }
        ToolButton {
            id: updateOmtSendersBox

            focusPolicy: Qt.NoFocus
            icon.height: 16
            icon.name: "view-refresh"
            text: ""

            onClicked: {
                if(CPlay.omtSendersModel){
                    CPlay.omtSendersModel.updateSendersList();
                    omtSenderComboBox.currentIndex = CPlay.omtSendersModel.numberOfSenders - 1;
                    layerTitle.text = omtSenderComboBox.currentText;
                }
            }
        }
    }
    Item {
        visible: root.showSpacers && typeComboBoxItem.currentText === "OMT"
        Layout.fillWidth: true
    }

    Label {
        Layout.alignment: Qt.AlignRight
        text: qsTr("Setup:")
        visible: typeComboBoxItem.currentText === "DirectShow" && root.directShowPresetAvailable && !root.captureNodeTargeted
    }
    RowLayout {
        id: directShowPresetsLayout

        Layout.fillWidth: true
        property bool customEntry: false
        visible: typeComboBoxItem.currentText === "DirectShow" && root.directShowPresetAvailable && !root.captureNodeTargeted

        ComboBox {
            id: directShowPresetsComboBoxItem

            SourceCopyArea {
                anchors.fill: parent
                property var devices: root.getDirectShowPresetDevices()
                identifier: devices?.video ?? ""
                copyText: qsTr("Copy video device identifier")
                showAudioIdentifier: true
                audioIdentifier: devices?.audio ?? ""
            }

            Layout.fillWidth: true
            model: CPlay.directShowPresetsModel ? CPlay.directShowPresetsModel : []
            currentIndex: 0
            textRole: "title"
            visible: directShowPresetsLayout.customEntry === false

            Component.onCompleted: {
                if (CPlay.directShowPresetsModel) {
                    CPlay.directShowPresetsModel.updatePresetsList();
                    directShowPresetsLayout.customEntry = false;
                    directShowPresetsComboBoxItem.currentIndex = 0;
                    layerTitle.text = directShowPresetsComboBoxItem.currentText;
                }
            }
            onActivated: {
                layerTitle.text = directShowPresetsComboBoxItem.currentText;
                root.applyDirectShowPresetToDevices();
            }
        }
        ToolButton {
            id: directShowPresetComboOrFieldButton

            focusPolicy: Qt.NoFocus
            icon.height: 16
            icon.name: directShowPresetsLayout.customEntry ? "gnumeric-object-combo" : "text-field"
            text: ""

            onClicked: {
                if (directShowPresetsLayout.customEntry) {
                    CPlay.directShowPresetsModel.updatePresetsList();
                    directShowPresetsComboBoxItem.currentIndex = 0;
                    root.applyDirectShowPresetToDevices();
                    directShowPresetsLayout.customEntry = false;
                    layerTitle.text = directShowPresetsComboBoxItem.currentText;
                } else {
                    directShowPresetsLayout.customEntry = true;
                    layerTitle.text = "DirectShow:" + (directShowVideoDeviceComboBoxItem.currentText || "");
                }
            }

            ToolTip {
                text: directShowPresetsLayout.customEntry ? qsTr("Use predefined setup list") : qsTr("Use custom capture devices")
            }
        }
    }

    Label {
        Layout.alignment: Qt.AlignRight
        text: qsTr("Video device:")
        visible: typeComboBoxItem.currentText === "DirectShow" && (root.captureNodeTargeted || !root.directShowPresetAvailable || directShowPresetsLayout.customEntry)
    }
    RowLayout {
        Layout.fillWidth: true
        visible: typeComboBoxItem.currentText === "DirectShow" && (root.captureNodeTargeted || !root.directShowPresetAvailable || directShowPresetsLayout.customEntry)

        ComboBox {
            id: directShowVideoDeviceComboBoxItem

            SourceCopyArea {
                anchors.fill: parent
                identifier: directShowVideoDeviceComboBoxItem.currentIndex >= 0 ? directShowVideoDeviceComboBoxItem.currentText : ""
                copyText: qsTr("Copy video device identifier")
            }

            Layout.fillWidth: true
            model: root.directShowVideoDevices
            currentIndex: (CPlay.directShowModel && root.directShowVideoDevices.length > 0) ? root.directShowVideoDevices.length - 1 : -1

            Component.onCompleted: {
                if (root.captureNodeTargeted) {
                    CPlay.refreshCaptureNodes();
                } else if (CPlay.directShowModel) {
                    CPlay.directShowModel.updateDeviceLists();
                    if (root.directShowPresetAvailable) {
                        // A predefined setup is shown by default - mirror its devices onto the custom comboboxes.
                        root.applyDirectShowPresetToDevices();
                    } else {
                        directShowVideoDeviceComboBoxItem.currentIndex = root.directShowVideoDevices.length - 1;
                        layerTitle.text = "DirectShow:" + (directShowVideoDeviceComboBoxItem.currentText || "");
                    }
                }
            }
            onModelChanged: {
                if (root.captureNodeTargeted) {
                    currentIndex = root.selectedRemoteVideo === "" ? (count > 0 ? 0 : -1) : model.indexOf(root.selectedRemoteVideo);
                    if (currentIndex >= 0 && root.selectedRemoteVideo === "") root.selectedRemoteVideo = currentText;
                }
            }
            onActivated: {
                if (root.captureNodeTargeted) root.selectedRemoteVideo = currentText;
                layerTitle.text = "DirectShow:" + (directShowVideoDeviceComboBoxItem.currentText || "");
            }
        }
        ToolButton {
            id: updateDirectShowDevicesBox

            focusPolicy: Qt.NoFocus
            icon.height: 16
            icon.name: "view-refresh"
            text: ""

            onClicked: {
                if (root.captureNodeTargeted) {
                    CPlay.refreshCaptureNodes();
                } else if (CPlay.directShowModel) {
                    CPlay.directShowModel.updateDeviceLists();
                    directShowVideoDeviceComboBoxItem.currentIndex = root.directShowVideoDevices.length - 1;
                    // Index 0 of the audio combobox is "No audio capture"; default to the last real device.
                    directShowAudioDeviceComboBoxItem.currentIndex = root.directShowAudioDevices.length;
                    layerTitle.text = "DirectShow:" + (directShowVideoDeviceComboBoxItem.currentText || "");
                }
            }

            ToolTip {
                text: qsTr("Rescan capture devices")
            }
        }
    }
    Item {
        visible: root.showSpacers && typeComboBoxItem.currentText === "DirectShow" && (root.captureNodeTargeted || !root.directShowPresetAvailable || directShowPresetsLayout.customEntry)
        Layout.fillWidth: true
    }

    Label {
        Layout.alignment: Qt.AlignRight
        text: qsTr("Audio device:")
        visible: typeComboBoxItem.currentText === "DirectShow" && (root.captureNodeTargeted || !root.directShowPresetAvailable || directShowPresetsLayout.customEntry)
    }
    RowLayout {
        Layout.fillWidth: true
        visible: typeComboBoxItem.currentText === "DirectShow" && (root.captureNodeTargeted || !root.directShowPresetAvailable || directShowPresetsLayout.customEntry)

        ComboBox {
            id: directShowAudioDeviceComboBoxItem

            SourceCopyArea {
                anchors.fill: parent
                identifier: root.directShowAudioDeviceSelection
                copyText: qsTr("Copy audio device identifier")
            }

            Layout.fillWidth: true
            // Index 0 is the explicit "No audio capture" option (video-only layer); real devices start at index 1.
            // Note: use .concat(), not "+", which would stringify both arrays into one long string.
            model: [qsTr("No audio capture")].concat(root.directShowAudioDevices)
            currentIndex: (CPlay.directShowModel && root.directShowAudioDevices.length > 0) ? root.directShowAudioDevices.length : 0

            onModelChanged: {
                if (root.captureNodeTargeted)
                    currentIndex = root.selectedRemoteAudio === "" ? 0 : model.indexOf(root.selectedRemoteAudio);
            }
            onActivated: {
                if (root.captureNodeTargeted) root.selectedRemoteAudio = currentIndex > 0 ? currentText : "";
            }

            Component.onCompleted: {
                if (CPlay.directShowModel) {
                    // Default to the last real device; index 0 is "No audio capture".
                    directShowAudioDeviceComboBoxItem.currentIndex = root.directShowAudioDevices.length;
                }
            }
        }
    }
    Item {
        visible: root.showSpacers && typeComboBoxItem.currentText === "DirectShow" && (root.captureNodeTargeted || !root.directShowPresetAvailable || directShowPresetsLayout.customEntry)
        Layout.fillWidth: true
    }

    // --- Capture layer section (capture card SDKs, e.g. Datapath RGBEasy) ---
    Label {
        Layout.alignment: Qt.AlignRight
        text: qsTr("Capture on:")
        visible: root.showNodeSourceParams && root.nodeCaptureType
    }
    RowLayout {
        Layout.fillWidth: true
        visible: root.showNodeSourceParams && root.nodeCaptureType

        ComboBox {
            id: captureNodeComboBox

            onModelChanged: Qt.callLater(root.updateCaptureNodeIndex)

            Layout.fillWidth: true
            currentIndex: 0
            model: {
                var items = [qsTr("All machines"), qsTr("Master only")];
                for (let i = 0; i < root.captureNodes.length; ++i) {
                    let n = root.captureNodes[i];
                    let suffix = !n.reported ? qsTr(" - no report") : (!n.online ? qsTr(" - offline") : qsTr(" - %n input(s)", "", typeComboBoxItem.currentText === "Spout" ? n.spoutSenders.length : typeComboBoxItem.currentText === "DirectShow" ? n.videoDevices.length : n.inputNames.length));
                    items.push(n.label + suffix);
                }
                return items;
            }

            onActivated: {
                root.selectedRemoteSpout = "";
                root.selectedRemoteVideo = "";
                root.selectedRemoteAudio = "";
                root.selectedCaptureNodeRole = currentIndex > 1 ? root.captureNodes[currentIndex - 2].role : "";
                root.captureMasterOnly = currentIndex === 1;
                nodeSourceComboBoxItem.currentIndex = 0;
                if (root.captureNodeTargeted && typeComboBoxItem.currentText === "Spout") {
                    spoutSenderComboBox.currentIndex = root.captureTargetNodeRow && root.captureTargetNodeRow.spoutSenders.length > 0 ? 0 : -1;
                    root.selectedRemoteSpout = spoutSenderComboBox.currentText;
                    layerTitle.text = spoutSenderComboBox.currentText;
                } else if (root.captureNodeTargeted && typeComboBoxItem.currentText === "DirectShow") {
                    directShowPresetsLayout.customEntry = true;
                    directShowVideoDeviceComboBoxItem.currentIndex = root.directShowVideoDevices.length > 0 ? 0 : -1;
                    directShowAudioDeviceComboBoxItem.currentIndex = 0;
                    root.selectedRemoteVideo = directShowVideoDeviceComboBoxItem.currentText;
                    layerTitle.text = "DirectShow:" + directShowVideoDeviceComboBoxItem.currentText;
                } else if (root.captureNodeTargeted) {
                    capturePresetsLayout.customEntry = true;
                    captureNodeInputComboBox.currentIndex = root.captureTargetNodeRow.inputSources.length > 0 ? 0 : -1;
                    root.applyCaptureNodeInput();
                }
            }

            ToolTip {
                text: qsTr("All machines: each machine captures its own input (predefined setup or custom input). Master only: only the master captures its input (predefined setup or custom input) and the layer exists on the master only, it is not synced to the nodes. A node: only that node captures, using the inputs it reported; the master shows a text placeholder with the layer name and node that moves the layer.")
            }
        }
        ToolButton {
            focusPolicy: Qt.NoFocus
            icon.height: 16
            icon.name: "view-refresh"
            text: ""

            onClicked: {
                CPlay.refreshCaptureNodes();
            }

            ToolTip {
                text: qsTr("Ask the nodes (data/nodes.json) to report their capture inputs again")
            }
        }
    }
    Item {
        visible: root.showSpacers && root.showNodeSourceParams && root.nodeCaptureType
        Layout.fillWidth: true
    }

    Label {
        Layout.alignment: Qt.AlignRight
        text: qsTr("Node input:")
        visible: typeComboBoxItem.currentText === "Capture" && root.captureNodeTargeted
    }
    ComboBox {
        id: captureNodeInputComboBox

        SourceCopyArea {
            anchors.fill: parent
            identifier: root.captureTargetNodeRow && captureNodeInputComboBox.currentIndex >= 0
                        && captureNodeInputComboBox.currentIndex < root.captureTargetNodeRow.inputSources.length
                        ? root.captureTargetNodeRow.inputSources[captureNodeInputComboBox.currentIndex] : ""
        }

        Layout.fillWidth: true
        model: root.captureTargetNodeRow ? root.captureTargetNodeRow.inputNames : []
        visible: typeComboBoxItem.currentText === "Capture" && root.captureNodeTargeted
        displayText: currentIndex >= 0 ? currentText : qsTr("No inputs reported - set the input number below")

        onActivated: root.applyCaptureNodeInput()
    }
    Item {
        visible: root.showSpacers && typeComboBoxItem.currentText === "Capture" && root.captureNodeTargeted
        Layout.fillWidth: true
    }

    Label {
        Layout.alignment: Qt.AlignRight
        text: qsTr("Setup:")
        visible: typeComboBoxItem.currentText === "Capture" && root.capturePresetAvailable && !root.captureNodeTargeted
    }
    RowLayout {
        id: capturePresetsLayout

        Layout.fillWidth: true
        property bool customEntry: false
        visible: typeComboBoxItem.currentText === "Capture" && root.capturePresetAvailable && !root.captureNodeTargeted

        ComboBox {
            id: capturePresetsComboBoxItem

            SourceCopyArea {
                anchors.fill: parent
                identifier: capturePresetsComboBoxItem.currentIndex >= 0 ? root.getCaptureSourceString() : ""
            }

            Layout.fillWidth: true
            model: CPlay.capturePresetsModel ? CPlay.capturePresetsModel : []
            currentIndex: 0
            textRole: "title"
            visible: capturePresetsLayout.customEntry === false

            Component.onCompleted: {
                if (CPlay.capturePresetsModel)
                    CPlay.capturePresetsModel.updatePresetsList();
            }
            onActivated: {
                layerTitle.text = capturePresetsComboBoxItem.currentText;
            }

            ToolTip {
                text: qsTr("Predefined capture setup from data/predefined-captures.json. Each machine resolves its own input from its local copy, so the master and the nodes may capture different inputs.")
            }
        }
        ToolButton {
            focusPolicy: Qt.NoFocus
            icon.height: 16
            icon.name: capturePresetsLayout.customEntry ? "gnumeric-object-combo" : "text-field"
            text: ""

            onClicked: {
                if (capturePresetsLayout.customEntry) {
                    CPlay.capturePresetsModel.updatePresetsList();
                    capturePresetsComboBoxItem.currentIndex = 0;
                    capturePresetsLayout.customEntry = false;
                    layerTitle.text = capturePresetsComboBoxItem.currentText;
                } else {
                    capturePresetsLayout.customEntry = true;
                    layerTitle.text = "Capture:" + captureInputSpinBox.value;
                }
            }

            ToolTip {
                text: capturePresetsLayout.customEntry ? qsTr("Use predefined setup list") : qsTr("Use custom capture input")
            }
        }
    }
    Item {
        visible: root.showSpacers && typeComboBoxItem.currentText === "Capture" && root.capturePresetAvailable && !root.captureNodeTargeted
        Layout.fillWidth: true
    }

    Label {
        Layout.alignment: Qt.AlignRight
        text: qsTr("Input:")
        visible: typeComboBoxItem.currentText === "Capture" && (!root.capturePresetAvailable || capturePresetsLayout.customEntry)
    }
    RowLayout {
        Layout.fillWidth: true
        visible: typeComboBoxItem.currentText === "Capture" && (!root.capturePresetAvailable || capturePresetsLayout.customEntry)

        ComboBox {
            id: captureBackendComboBox

            model: root.captureBackends.map(function (backend) {
                return backend === "datapath" ? "Datapath" : backend === "blackmagic" ? "Blackmagic" : backend;
            })
            currentIndex: 0

            ToolTip {
                text: qsTr("Capture card SDK: Datapath (RGBEasy) or Blackmagic (DeckLink / Desktop Video)")
            }
        }
        DeferredSpinBox {
            id: captureInputSpinBox

            SourceCopyArea {
                anchors.fill: parent
                identifier: root.getCaptureSourceString()
            }

            from: 1
            to: 64
            value: 1
            editable: true

            onValueModified: {
                if (layerTitle.text === "" || layerTitle.text.startsWith("Capture:"))
                    layerTitle.text = "Capture:" + value;
            }

            ToolTip {
                text: qsTr("Capture input number (1 = first input; Datapath: as in the Datapath Vision utility, Blackmagic: the order of the capture devices in Blackmagic Desktop Video Setup). The input does not need to exist on this machine - nodes open their own.")
            }
        }
        ToolButton {
            focusPolicy: Qt.NoFocus
            icon.height: 16
            icon.name: "view-refresh"
            text: ""

            onClicked: {
                if (CPlay.captureModel)
                    CPlay.captureModel.updateInputList();
            }

            ToolTip {
                text: qsTr("Rescan capture inputs on this machine")
            }
        }
    }
    Item {
        visible: root.showSpacers && typeComboBoxItem.currentText === "Capture" && (!root.capturePresetAvailable || capturePresetsLayout.customEntry)
        Layout.fillWidth: true
    }

    Label {
        Layout.alignment: Qt.AlignRight
        text: qsTr("Ganging:")
        visible: typeComboBoxItem.currentText === "Capture" && (!root.capturePresetAvailable || capturePresetsLayout.customEntry) && root.captureDatapathOptions
    }
    ComboBox {
        id: captureGangingComboBox

        Layout.fillWidth: true
        model: [qsTr("Leave as configured"), qsTr("Off"), "2x1", "1x2", "2x2", "3x1", "1x3", "4x1", "1x4"]
        currentIndex: 0
        visible: typeComboBoxItem.currentText === "Capture" && (!root.capturePresetAvailable || capturePresetsLayout.customEntry) && root.captureDatapathOptions

        ToolTip {
            text: qsTr("Combine several inputs of the card into one larger image (columns x rows)")
        }
    }
    Item {
        visible: root.showSpacers && typeComboBoxItem.currentText === "Capture" && (!root.capturePresetAvailable || capturePresetsLayout.customEntry) && root.captureDatapathOptions
        Layout.fillWidth: true
    }

    Label {
        Layout.alignment: Qt.AlignRight
        text: qsTr("GPU direct:")
        visible: typeComboBoxItem.currentText === "Capture" && (!root.capturePresetAvailable || capturePresetsLayout.customEntry)
    }
    CheckBox {
        id: captureDirectGpuCheckBox

        checked: true
        focusPolicy: Qt.NoFocus
        visible: typeComboBoxItem.currentText === "Capture" && (!root.capturePresetAvailable || capturePresetsLayout.customEntry)

        ToolTip {
            text: qsTr("DMA frames straight into GPU memory (NVIDIA GPUDirect for Video; AMD DirectGMA for Datapath, AMD pinned memory for Blackmagic). Falls back to a copy through system memory when the GPU does not support it.")
        }
    }
    Item {
        visible: root.showSpacers && typeComboBoxItem.currentText === "Capture" && (!root.capturePresetAvailable || capturePresetsLayout.customEntry)
        Layout.fillWidth: true
    }

    Label {
        Layout.alignment: Qt.AlignRight
        text: qsTr("Audio:")
        visible: typeComboBoxItem.currentText === "Capture" && (!root.capturePresetAvailable || capturePresetsLayout.customEntry)
    }
    CheckBox {
        id: captureAudioCheckBox

        checked: false
        focusPolicy: Qt.NoFocus
        visible: typeComboBoxItem.currentText === "Capture" && (!root.capturePresetAvailable || capturePresetsLayout.customEntry)

        ToolTip {
            text: qsTr("Also capture the input's audio. With a custom input every machine that captures plays it; use a predefined setup (\"audio\" per machine in data/predefined-captures.json) to choose where audio plays.")
        }
    }
    Item {
        visible: root.showSpacers && typeComboBoxItem.currentText === "Capture" && (!root.capturePresetAvailable || capturePresetsLayout.customEntry)
        Layout.fillWidth: true
    }

    Label {
        Layout.columnSpan: 2
        Layout.fillWidth: true
        Layout.leftMargin: 4
        font.pointSize: 9
        wrapMode: Text.WordWrap
        visible: typeComboBoxItem.currentText === "Capture" && !!CPlay.captureModel && CPlay.captureModel.inputNames.length > 0
        text: CPlay.captureModel ? qsTr("Inputs on this machine:") + "\n" + CPlay.captureModel.inputNames.join("\n") : ""
    }
    Item {
        visible: root.showSpacers && typeComboBoxItem.currentText === "Capture" && !!CPlay.captureModel && CPlay.captureModel.inputNames.length > 0
        Layout.fillWidth: true
    }

    // Capture prerequisites on this machine: a card driver, and a professional GPU for GPU direct transfer.
    Label {
        id: captureWarningLabel

        Layout.columnSpan: 2
        Layout.fillWidth: true
        Layout.leftMargin: 4
        font.pointSize: 9
        font.italic: true
        wrapMode: Text.WordWrap
        color: Kirigami.Theme.neutralTextColor
        visible: typeComboBoxItem.currentText === "Capture" && text !== ""
        text: {
            if (!CPlay.captureModel)
                return "";
            var lines = [];
            if (CPlay.captureModel.availableSdks.length === 0)
                lines.push(qsTr("! No capture card driver (Datapath RGBEasy or Blackmagic Desktop Video) found on this machine - only machines with the driver capture."));
            if (!CPlay.captureModel.professionalGpu)
                lines.push(qsTr("! No professional GPU detected (%1). Frames are copied through system memory; GPU direct capture needs an NVIDIA Quadro/RTX professional GPU (GPUDirect for Video) or an AMD Radeon Pro/FirePro GPU (DirectGMA for Datapath, pinned memory for Blackmagic).")
                           .arg(CPlay.captureModel.gpuName !== "" ? CPlay.captureModel.gpuName : qsTr("unknown GPU")));
            return lines.join("\n");
        }
    }
    Item {
        visible: root.showSpacers && captureWarningLabel.visible
        Layout.fillWidth: true
    }

    Label {
        Layout.alignment: Qt.AlignRight
        font.pointSize: 9
        text: qsTr("URL:")
        visible: typeComboBoxItem.currentText === "Web"
    }
    TextField {
        id: webUrlField

        Layout.fillWidth: true
        Layout.preferredWidth: font.pointSize * 17
        placeholderText: "https://example.com/dome-app/"
        text: ""
        visible: typeComboBoxItem.currentText === "Web"

        onEditingFinished: {
            // Default the layer title to the page's host when the user did not set one.
            if (layerTitle.text === "" && text.trim() !== "") {
                let noScheme = text.trim().replace(/^[a-zA-Z]+:\/\//, "");
                layerTitle.text = noScheme.split(/[/?#]/)[0];
            }
        }

        ToolTip {
            text: qsTr("Web page to show, rendered with Qt WebEngine. By default the master renders it and streams it to the nodes.")
        }
    }
    Item {
        visible: root.showSpacers && typeComboBoxItem.currentText === "Web"
        Layout.fillWidth: true
    }

    Label {
        Layout.alignment: Qt.AlignRight
        font.pointSize: 9
        text: qsTr("Page size:")
        visible: typeComboBoxItem.currentText === "Web"
    }
    RowLayout {
        Layout.fillWidth: true
        visible: typeComboBoxItem.currentText === "Web"

        SpinBox {
            id: webWidthSpinBox

            ToolTip.visible: hovered
            ToolTip.text: qsTr("Texture size in pixels. Square for a fisheye domemaster, 2:1 for equirectangular.")

            editable: true
            from: 16
            to: 8192
            stepSize: 256
            value: 2048
        }
        Label {
            text: "x"
        }
        SpinBox {
            id: webHeightSpinBox

            ToolTip.visible: hovered
            ToolTip.text: qsTr("Texture size in pixels. Square for a fisheye domemaster, 2:1 for equirectangular.")

            editable: true
            from: 16
            to: 8192
            stepSize: 256
            value: 2048
        }
    }
    Item {
        visible: root.showSpacers && typeComboBoxItem.currentText === "Web"
        Layout.fillWidth: true
    }

    Label {
        Layout.alignment: Qt.AlignRight
        font.pointSize: 9
        text: qsTr("WHEP URL:")
        visible: typeComboBoxItem.currentText === "WebRTC"
    }
    TextField {
        id: whepUrlField

        Layout.fillWidth: true
        Layout.preferredWidth: font.pointSize * 17
        placeholderText: "http://host:8889/live/stream/whep"
        text: ""
        visible: typeComboBoxItem.currentText === "WebRTC"

        onEditingFinished: {
            // Default the layer title to the stream name when the user did not set one.
            if (layerTitle.text === "" && text.trim() !== "") {
                let noQuery = text.trim().split("?")[0];
                let segments = noQuery.split("/");
                for (let i = segments.length - 1; i >= 0; --i) {
                    if (segments[i] !== "" && segments[i].toLowerCase() !== "whep") {
                        layerTitle.text = segments[i];
                        break;
                    }
                }
            }
        }

        ToolTip {
            text: qsTr("WHEP endpoint URL, e.g. http://mediamtx:8889/live/mystream/whep")
        }
    }
    Item {
        visible: root.showSpacers && typeComboBoxItem.currentText === "WebRTC"
        Layout.fillWidth: true
    }

    Label {
        Layout.alignment: Qt.AlignRight
        font.pointSize: 9
        text: qsTr("Master relay:")
        visible: typeComboBoxItem.currentText === "WebRTC"
    }
    CheckBox {
        id: masterRelayCheckBox

        checked: true
        focusPolicy: Qt.NoFocus
        visible: typeComboBoxItem.currentText === "WebRTC"

        ToolTip {
            text: qsTr("The master pulls the stream once and relays it to all nodes. When off, every node with this layer pulls its own copy of the stream.")
        }
    }

    Label {
        visible: root.showTitleParams
        Layout.alignment: Qt.AlignRight
        font.pointSize: 9
        text: qsTr("Title:")
    }
    TextField {
        id: layerTitle
        visible: root.showTitleParams
        Layout.fillWidth: true
        font.pointSize: 9
        maximumLength: 30
        placeholderText: "Layer title"
        text: ""

        // Any content other than the auto-filled YouTube title is user input (or a programmatic
        // name from another layer type) - stop auto-filling so later fetches leave it alone.
        onTextChanged: {
            if (root.youtubeAutoFilledTitle !== "" && text !== root.youtubeAutoFilledTitle) {
                root.youtubeAutoFilledTitle = "";
            }
        }
    }
    Item {
        visible: root.showTitleParams && root.showSpacers
        Layout.fillWidth: true
    }

    Label {
        Layout.alignment: Qt.AlignRight
        text: qsTr("Stereo:")
        visible: root.showStereoParams && typeComboBoxItem.currentText !== "Audio" && typeComboBoxItem.currentText !== "Text" && typeComboBoxItem.currentText !== "Control" && typeComboBoxItem.currentText !== "REST" && typeComboBoxItem.currentText !== "TCP" && typeComboBoxItem.currentText !== "Shader"
    }
    ComboBox {
        id: stereoscopicModeForLayer

        Layout.fillWidth: true
        focusPolicy: Qt.NoFocus
        textRole: "mode"
        visible: root.showStereoParams && typeComboBoxItem.currentText !== "Audio" && typeComboBoxItem.currentText !== "Text" && typeComboBoxItem.currentText !== "Control" && typeComboBoxItem.currentText !== "REST" && typeComboBoxItem.currentText !== "TCP" && typeComboBoxItem.currentText !== "Shader"

        model: ListModel {
            id: stereoscopicModeForLayerList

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


        Component.onCompleted: {}
        onActivated: {}
    }
    Item {
        visible: root.showSpacers && typeComboBoxItem.currentText !== "Audio" && typeComboBoxItem.currentText !== "Text" && typeComboBoxItem.currentText !== "Control" && typeComboBoxItem.currentText !== "REST" && typeComboBoxItem.currentText !== "TCP" && typeComboBoxItem.currentText !== "Shader"
        Layout.fillWidth: true
    }

    Label {
        Layout.alignment: Qt.AlignRight
        text: qsTr("Grid:")
        visible: root.showGridParams && typeComboBoxItem.currentText !== "Audio" && typeComboBoxItem.currentText !== "Text" && typeComboBoxItem.currentText !== "Control" && typeComboBoxItem.currentText !== "REST" && typeComboBoxItem.currentText !== "TCP"
    }
    ComboBox {
        id: gridModeForLayer

        Layout.fillWidth: true
        focusPolicy: Qt.NoFocus
        textRole: "mode"
        visible: root.showGridParams && typeComboBoxItem.currentText !== "Audio" && typeComboBoxItem.currentText !== "Text" && typeComboBoxItem.currentText !== "Control" && typeComboBoxItem.currentText !== "REST" && typeComboBoxItem.currentText !== "TCP"

        model: ListModel {
            id: gridModeForLayerList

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

        Component.onCompleted: {}
        onActivated: {}
    }
    Item {
        visible: root.showSpacers && typeComboBoxItem.currentText !== "Audio" && typeComboBoxItem.currentText !== "Text" && typeComboBoxItem.currentText !== "Control" && typeComboBoxItem.currentText !== "REST" && typeComboBoxItem.currentText !== "TCP"
        Layout.fillWidth: true
    }

    // --- Text layer section ---
    Label {
        Layout.alignment: Qt.AlignRight | Qt.AlignTop
        text: qsTr("Text:")
        visible: typeComboBoxItem.currentText == "Text"
    }
    ScrollView {
        id: view
        visible: typeComboBoxItem.currentText == "Text"

        TextArea {
            id: textForLayer
            visible: typeComboBoxItem.currentText == "Text"
            text: "Some text.\n...more text..."
        }

        Layout.fillHeight: true
        Layout.fillWidth: true
    }
    Item {
        visible: root.showSpacers && typeComboBoxItem.currentText == "Text"
        Layout.fillWidth: true
    }

    // --- Control layer section ---
    Label {
        Layout.alignment: Qt.AlignRight
        text: qsTr("Operation:")
        visible: typeComboBoxItem.currentText === "Control"
    }
    ComboBox {
        id: controlOperationComboBoxItem

        Layout.fillWidth: true
        visible: typeComboBoxItem.currentText === "Control"

        model: ["Play", "Pause", "Stop", "Rewind", "Seek", "SetPosition", 
                "FadeVolumeDown", "FadeVolumeUp", "FadeImageDown", "FadeImageUp",
                "LoadFromAudioTracks", "LoadFromPlaylist", "LoadFromSections", "LoadFromSlides", 
                "SetSpeed", "SetVolume", "SetSlideVolume", "FadeSlideVolumeDown", "FadeSlideVolumeUp",
                "SetSyncVolumeVisibilityFading",
                "SetBackgroundVisibility", "SetBackgroundMode", "SetBackgroundColor",
                "SetForegroundVisibility", "SetNodeWindowsOpacity",
                "SpinPitchUp", "SpinPitchDown", "SpinYawLeft", "SpinYawRight",
                "SpinRollCW", "SpinRollCCW", "OrientationAndSpinReset", "RunSurfaceTransition"]

        onActivated: {
            if (layerTitle.text === "" || layerTitle.text.startsWith("Ctrl:")) {
                layerTitle.text = "Ctrl:" + controlOperationComboBoxItem.currentText;
            }
            controlSlideVolumeParameter.adoptOperation();
        }
    }
    Item {
        visible: root.showSpacers && typeComboBoxItem.currentText === "Control"
        Layout.fillWidth: true
    }

    Label {
        Layout.alignment: Qt.AlignRight
        text: qsTr("Parameter:")
        visible: typeComboBoxItem.currentText === "Control" && root.controlNeedsParam()
    }
    TextField {
        id: controlParameterField

        Layout.fillWidth: true
        Layout.preferredWidth: font.pointSize * 17
        placeholderText: root.controlParamHint()
        text: ""
        visible: typeComboBoxItem.currentText === "Control" && root.controlNeedsParam()

        ToolTip {
            text: qsTr("Parameter value (name/identifier for list items)")
        }
    }
    Item {
        visible: root.showSpacers && typeComboBoxItem.currentText === "Control" && root.controlNeedsParam()
        Layout.fillWidth: true
    }

    Label {
        Layout.alignment: Qt.AlignRight
        text: controlSlideVolumeParameter.showLevel ? qsTr("Slide and volume:") : qsTr("Slide:")
        visible: controlSlideVolumeParameter.visible
    }
    SlideVolumeParameter {
        id: controlSlideVolumeParameter

        Layout.fillWidth: true
        parameter: controlParameterField.text
        showLevel: controlOperationComboBoxItem.currentText === "SetSlideVolume"
        visible: typeComboBoxItem.currentText === "Control"
                 && ["SetSlideVolume", "FadeSlideVolumeDown", "FadeSlideVolumeUp"].includes(controlOperationComboBoxItem.currentText)

        onEdited: function(parameter) { controlParameterField.text = parameter; }
    }
    Item {
        visible: root.showSpacers && controlSlideVolumeParameter.visible
        Layout.fillWidth: true
    }

    Label {
        text: qsTr("TCP command:")
        visible: typeComboBoxItem.currentText === "TCP"
    }
    ComboBox {
        id: tcpCommandsComboBox
        Layout.fillWidth: true
        visible: typeComboBoxItem.currentText === "TCP"
        model: CPlay.tcpControlManager.commands
        textRole: "name"
        valueRole: "id"
        onActivated: layerTitle.text = currentText
    }
    Label {
        Layout.columnSpan: 2
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
        visible: typeComboBoxItem.currentText === "TCP"
        text: tcpCommandsComboBox.currentIndex >= 0
            ? CPlay.tcpControlManager.commandDescription(tcpCommandsComboBox.currentValue)
            : qsTr("Define servers and commands in Settings → TCP control first.")
    }

    // --- REST layer section ---
    Label {
        Layout.alignment: Qt.AlignRight
        text: qsTr("Command:")
        visible: typeComboBoxItem.currentText === "REST"
    }
    RowLayout {
        id: restCommandsLayoutItem
        Layout.fillWidth: true
        visible: typeComboBoxItem.currentText === "REST"
        property bool customEntry: false

        ComboBox {
            id: restCommandsComboBox

            Layout.fillWidth: true
            model: CPlay.httpClientModel
            currentIndex: 0
            textRole: "title"
            valueRole: "url"
            visible: restCommandsLayoutItem.customEntry === false

            Component.onCompleted: {
                CPlay.httpClientModel.updateCommandsList();
                restCommandsLayoutItem.customEntry = false;
                restCommandsComboBox.currentIndex = 0;
                layerTitle.text = restCommandsComboBox.currentText;
                const idx = restCommandsComboBox.currentIndex;
                if (idx < 0 || idx >= restCommandsComboBox.count)
                    return;
                restCustomUrlFieldItem.text = CPlay.httpClientModel.data(CPlay.httpClientModel.index(idx, 0), Qt.UserRole + 1);
                restMethodComboBoxItem.currentIndex = CPlay.httpClientModel.data(CPlay.httpClientModel.index(idx, 0), Qt.UserRole + 2);
                root.loadRestParametersFromJson(CPlay.httpClientModel.data(CPlay.httpClientModel.index(idx, 0), Qt.UserRole + 3));
                restIgnoreStatusCheckBox.checked = CPlay.httpClientModel.data(CPlay.httpClientModel.index(idx, 0), Qt.UserRole + 4) || false;
            }
            onActivated: {
                layerTitle.text = restCommandsComboBox.currentText;
                var idx = restCommandsComboBox.currentIndex;
                restCustomUrlFieldItem.text = CPlay.httpClientModel.data(CPlay.httpClientModel.index(idx, 0), Qt.UserRole + 1);
                restMethodComboBoxItem.currentIndex = CPlay.httpClientModel.data(CPlay.httpClientModel.index(idx, 0), Qt.UserRole + 2);
                root.loadRestParametersFromJson(CPlay.httpClientModel.data(CPlay.httpClientModel.index(idx, 0), Qt.UserRole + 3));
                restIgnoreStatusCheckBox.checked = CPlay.httpClientModel.data(CPlay.httpClientModel.index(idx, 0), Qt.UserRole + 4) || false;
            }
        }
        TextField {
            id: restCustomUrlFieldItem

            Layout.fillWidth: true
            Layout.preferredWidth: font.pointSize * 17
            placeholderText: "http://host:port/path or ws://host:port/path"
            text: ""
            visible: restCommandsLayoutItem.customEntry === true

            ToolTip {
                text: qsTr("Custom REST API URL")
            }
        }
        ToolButton {
            id: restComboOrFieldButton

            focusPolicy: Qt.NoFocus
            icon.height: 16
            icon.name: restCommandsLayoutItem.customEntry ? "gnumeric-object-combo" : "text-field"
            text: ""

            onClicked: {
                if(restCommandsLayoutItem.customEntry) {
                    restCommandsComboBox.currentIndex = restCommandsComboBox.currentIndex;
                    restCommandsLayoutItem.customEntry = false;
                }
                else {
                    restCommandsLayoutItem.customEntry = true;
                }
            }

            ToolTip {
                text: restCommandsLayoutItem.customEntry ? qsTr("Use predefined command list") : qsTr("Use custom REST command")
            }
        }
    }
    Item {
        visible: root.showSpacers && typeComboBoxItem.currentText === "REST"
        Layout.fillWidth: true
    }

    Label {
        Layout.alignment: Qt.AlignRight
        text: qsTr("Method:")
        visible: typeComboBoxItem.currentText === "REST" && restCommandsLayoutItem.customEntry === true
    }
    ComboBox {
        id: restMethodComboBoxItem

        Layout.fillWidth: true
        visible: typeComboBoxItem.currentText === "REST" && restCommandsLayoutItem.customEntry === true
        model: ["GET", "POST", "PUT", "DELETE", "WS", "WSS"]
        currentIndex: 0
    }
    Item {
        visible: root.showSpacers && typeComboBoxItem.currentText === "REST"
        Layout.fillWidth: true
    }

    Label {
        Layout.alignment: Qt.AlignRight
        text: qsTr("OBS:")
        visible: typeComboBoxItem.currentText === "REST" && restCommandsLayoutItem.customEntry === true && restMethodComboBoxItem.currentIndex === 4
    }
    CheckBox {
        id: restObsConnectCheckBox

        Layout.fillWidth: true
        visible: typeComboBoxItem.currentText === "REST" && restCommandsLayoutItem.customEntry === true && restMethodComboBoxItem.currentIndex === 4
        text: qsTr("Connecting to OBS")
        onToggled: root.updateRestObsOptions()
    }
    Item {
        visible: root.showSpacers && typeComboBoxItem.currentText === "REST" && restCommandsLayoutItem.customEntry === true && restMethodComboBoxItem.currentIndex === 4
        Layout.fillWidth: true
    }

    Label {
        Layout.alignment: Qt.AlignRight
        text: qsTr("OBS command:")
        visible: root.isRestObsCommand()
    }
    ComboBox {
        id: restObsActionComboBox

        Layout.fillWidth: true
        visible: root.isRestObsCommand()
        model: root.restObsActionNames
        onActivated: {
            restObsOptionComboBox.currentIndex = -1;
            restObsOptionComboBox.editText = "";
            if (restObsActionComboBox.currentIndex === 3)
                root.ensureRestCustomObsExample();
            root.updateRestObsOptions();
        }
    }
    Item {
        visible: root.showSpacers && root.isRestObsCommand()
        Layout.fillWidth: true
    }

    Label {
        Layout.alignment: Qt.AlignRight
        text: qsTr("OBS target:")
        visible: root.isRestObsCommand() && restObsActionComboBox.currentIndex !== 3
    }
    RowLayout {
        Layout.fillWidth: true
        visible: root.isRestObsCommand() && restObsActionComboBox.currentIndex !== 3

        ComboBox {
            id: restObsOptionComboBox
            Layout.fillWidth: true
            editable: true
            model: CPlay.wwsClientModel.obsOptions
            enabled: !CPlay.wwsClientModel.obsOptionsInProgress
        }
        ToolButton {
            icon.name: "view-refresh"
            icon.height: 16
            enabled: restCustomUrlFieldItem.text !== "" && !CPlay.wwsClientModel.obsOptionsInProgress
            onClicked: root.updateRestObsOptions()
        }
    }
    Item {
        visible: root.showSpacers && root.isRestObsCommand() && restObsActionComboBox.currentIndex !== 3
        Layout.fillWidth: true
    }

    Label {
        Layout.alignment: Qt.AlignRight
        text: qsTr("OBS request:")
        visible: root.isRestObsCommand() && restObsActionComboBox.currentIndex === 3
    }
    TextField {
        id: restObsCustomRequestType

        Layout.fillWidth: true
        visible: root.isRestObsCommand() && restObsActionComboBox.currentIndex === 3
        text: "SetCurrentProgramScene"
    }
    Item {
        visible: root.showSpacers && root.isRestObsCommand() && restObsActionComboBox.currentIndex === 3
        Layout.fillWidth: true
    }

    Label {
        Layout.alignment: Qt.AlignRight
        text: qsTr("Ignore Status:")
        visible: typeComboBoxItem.currentText === "REST" && restCommandsLayoutItem.customEntry === true
    }
    CheckBox {
        id: restIgnoreStatusCheckBox

        Layout.fillWidth: true
        visible: typeComboBoxItem.currentText === "REST" && restCommandsLayoutItem.customEntry === true
        checked: false
        text: qsTr("Do not wait for response")
    }
    Item {
        visible: root.showSpacers && typeComboBoxItem.currentText === "REST"
        Layout.fillWidth: true
    }

    Label {
        Layout.alignment: Qt.AlignRight
        text: root.isRestObsCommand() && root.restObsRequestType() !== "" ? qsTr("Request data:") : qsTr("Parameters:")
        visible: typeComboBoxItem.currentText === "REST" && restCommandsLayoutItem.customEntry === true
    }
    ColumnLayout {
        Layout.fillWidth: true
        visible: typeComboBoxItem.currentText === "REST" && restCommandsLayoutItem.customEntry === true
        spacing: 4

        Repeater {
            model: restCoreParamsModel
            delegate: RowLayout {
                id: rowDelegate
                required property int index
                required property string paramValue
                required property string paramName
                Layout.fillWidth: true
                spacing: 4

                TextField {
                    Layout.preferredWidth: 120
                    placeholderText: "Name"
                    text: rowDelegate.paramName
                    onTextChanged: restCoreParamsModel.setProperty(rowDelegate.index, "paramName", text)
                }
                Label { text: "=" }
                TextField {
                    Layout.fillWidth: true
                    placeholderText: "Value"
                    text: rowDelegate.paramValue
                    onTextChanged: restCoreParamsModel.setProperty(rowDelegate.index, "paramValue", text)
                }
                ToolButton {
                    icon.name: "list-remove"
                    icon.height: 16
                    onClicked: restCoreParamsModel.remove(rowDelegate.index)
                }
            }
        }

        Button {
            text: qsTr("+ Add Parameter")
            icon.name: "list-add"
            onClicked: restCoreParamsModel.append({"paramName": "", "paramValue": ""})
        }
    }
    Item {
        visible: root.showSpacers && typeComboBoxItem.currentText === "REST" && restCommandsLayoutItem.customEntry === true
        Layout.fillWidth: true
    }

    // Where the nodes get this layer's content from, shown only for live source layers (DirectShow,
    // Spout, Stream, YouTube). "Nodes read from original source" keeps the default behaviour where
    // every node loads and decodes its own copy; "Master sends content to nodes" enables Node stream
    // on the layer so the master renders it once and streams the texture to all nodes.
    Label {
        Layout.alignment: Qt.AlignRight
        text: qsTr("Nodes:")
        visible: nodeSourceComboBoxItem.visible
    }
    ComboBox {
        id: nodeSourceComboBoxItem

        Layout.fillWidth: true
        model: [qsTr("Nodes read from original source"), qsTr("Master sends content to nodes")]
        currentIndex: 0
        visible: root.showNodeSourceParams && CPlay.hasNodeStream && !root.captureNodeTargeted && !root.captureMasterOnly
            && (typeComboBoxItem.currentText === "DirectShow" || typeComboBoxItem.currentText === "Spout"
                || typeComboBoxItem.currentText === "Stream" || typeComboBoxItem.currentText === "YouTube"
                || typeComboBoxItem.currentText === "Capture" || typeComboBoxItem.currentText === "Web")

        ToolTip {
            text: qsTr("Choose where the nodes get this layer's content from. 'Nodes read from original source' loads and decodes the layer on every node; 'Master sends content to nodes' enables Node stream, so the master renders the layer once and streams its texture to all nodes.")
        }
    }
    Label {
        Layout.columnSpan: 2
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
        visible: nodeSourceComboBoxItem.visible && typeComboBoxItem.currentText === "YouTube"
        text: nodeSourceComboBoxItem.currentIndex === 1
            ? qsTr("Only the master needs yt-dlp and access to YouTube. Enable Nodes / Clients in Audio settings to send sound to the nodes’ live layer output.")
            : qsTr("Each node needs yt-dlp and access to YouTube to play the video and audio.")
    }
    Item {
        visible: root.showSpacers && webNodeSourceHint.visible
        Layout.fillWidth: true
    }

    // Web layers stream from the master by default; tells what turning that off means.
    Label {
        id: webNodeSourceHint

        Layout.columnSpan: 2
        Layout.fillWidth: true
        Layout.leftMargin: 4
        font.pointSize: 9
        font.italic: true
        wrapMode: Text.WordWrap
        color: Kirigami.Theme.neutralTextColor
        visible: nodeSourceComboBoxItem.visible && typeComboBoxItem.currentText === "Web"
        text: nodeSourceComboBoxItem.currentIndex === 1
            ? qsTr("Default: the master renders the page and streams it to the nodes (Node stream), so every node shows the same frame. You can turn this off (choose 'Nodes read from original source' here, or the Nodes button in the layer's properties later) to let each node render the page itself: sharper and without stream delay, but each node then runs its own browser, so only static pages or pages that synchronize themselves look the same on all nodes.")
            : qsTr("Each node renders the page itself (muted, only the master plays sound). Mouse and keyboard input from the layer's Interact mode is replayed on every node, but animations, video and timing are not synchronized: use this only for static pages or pages that synchronize themselves. The URL has to be reachable from every node.")
    }
    Item {
        visible: root.showSpacers && webNodeSourceHint.visible
        Layout.fillWidth: true
    }

    function controlNeedsParam() {
        var op = controlOperationComboBoxItem.currentText;
        return op === "Seek" || op === "SetPosition"
            || op === "LoadFromAudioTracks" || op === "LoadFromPlaylist"
            || op === "LoadFromSections" || op === "LoadFromSlides"
            || op === "SetSpeed" || op === "SetVolume"
            || op === "SetSyncVolumeVisibilityFading"
            || op === "SetBackgroundVisibility" || op === "SetForegroundVisibility"
            || op === "SetBackgroundMode" || op === "SetBackgroundColor"
            || op === "SetNodeWindowsOpacity"
            || op === "SpinPitchUp" || op === "SpinPitchDown"
            || op === "SpinYawLeft" || op === "SpinYawRight"
            || op === "SpinRollCW" || op === "SpinRollCCW";
    }

    function controlParamHint() {
        var op = controlOperationComboBoxItem.currentText;
        if (op === "Seek") return "Time in seconds";
        if (op === "SetPosition") return "Position (0.0-1.0)";
        if (op === "SetSpeed") return "Speed factor";
        if (op === "SetVolume") return "Volume level (0-100)";
        if (op === "SetSyncVolumeVisibilityFading") return "true/false";
        if (op === "SetBackgroundVisibility") return "Visibility (0.0-1.0)";
        if (op === "SetBackgroundMode") return "image/color";
        if (op === "SetBackgroundColor") return "Color (#RRGGBB)";
        if (op === "SetForegroundVisibility") return "Visibility (0.0-1.0)";
        if (op === "SetNodeWindowsOpacity") return "Opacity (0.0-1.0)";
        if (op === "LoadFromAudioTracks") return "Audio track name";
        if (op === "LoadFromPlaylist") return "Playlist item title/filename";
        if (op === "LoadFromSections") return "Section title";
        if (op === "LoadFromSlides") return "Slide name";
        if (op.startsWith("Spin")) return "true/false (run)";
        return "";
    }

    Item {
        enabled: typeComboBoxItem.currentText != "Text" && typeComboBoxItem.currentText != "Control" && typeComboBoxItem.currentText != "REST" && typeComboBoxItem.currentText != "TCP"
        Layout.columnSpan: 2
        Layout.fillHeight: true
        // spacer item
        Layout.fillWidth: true
    }
    Item {
        visible: root.showSpacers && typeComboBoxItem.currentText != "Text" && typeComboBoxItem.currentText != "Control" && typeComboBoxItem.currentText != "REST" && typeComboBoxItem.currentText != "TCP"
        Layout.fillWidth: true
    }

    // Status line for the YouTube metadata fetch, pinned to the bottom of the dialog by the
    // fill-height spacer above. Shows a spinner with "Fetching info from Youtube..." as soon as
    // a URL is in the field (the yt-dlp lookup can take a while), then reports the fetched video
    // title - which also pre-fills the layer name - together with the format that will be played,
    // or an error message.
    RowLayout {
        id: youtubeFetchStatus

        Layout.columnSpan: 2
        Layout.fillWidth: true
        spacing: 6
        visible: typeComboBoxItem.currentText === "YouTube" && CPlay.ytdlpMetadataModel
                 && CPlay.isYouTubeUrl(youtubeUrlField.text.trim())

        // True while a result is pending: during the debounce pause before the fetch starts and
        // for as long as yt-dlp runs. Once title or errorText arrives, the result is shown.
        property bool fetching: {
            if (!CPlay.ytdlpMetadataModel)
                return false;
            if (CPlay.ytdlpMetadataModel.isLoading)
                return true;
            return CPlay.ytdlpMetadataModel.title === "" && CPlay.ytdlpMetadataModel.errorText === "";
        }

        BusyIndicator {
            id: youtubeFetchSpinner

            Layout.alignment: Qt.AlignVCenter
            Layout.preferredWidth: 16
            Layout.preferredHeight: 16
            running: youtubeFetchStatus.fetching
            visible: running
        }
        Label {
            Layout.fillWidth: true
            font.pointSize: 9
            font.italic: true
            wrapMode: Text.WordWrap
            text: {
                if (!CPlay.ytdlpMetadataModel)
                    return "";
                if (youtubeFetchStatus.fetching)
                    return qsTr("Fetching info from Youtube...");
                if (CPlay.ytdlpMetadataModel.errorText !== "")
                    return CPlay.ytdlpMetadataModel.errorText;
                let t = qsTr("Fetched video: %1").arg(CPlay.ytdlpMetadataModel.title);
                if (CPlay.ytdlpMetadataModel.playbackFormat !== "")
                    t += "\n" + qsTr("Best format: %1").arg(CPlay.ytdlpMetadataModel.playbackFormat);
                return t;
            }
            color: CPlay.ytdlpMetadataModel && CPlay.ytdlpMetadataModel.errorText !== "" ? "crimson" : Kirigami.Theme.neutralTextColor
        }
    }
}
