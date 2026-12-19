/*
 * SPDX-FileCopyrightText:
 * 2024-2026 Erik Sunden <eriksunden85@gmail.com>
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

Kirigami.ApplicationWindow {
    id: root

    required property Main hostWindow

    color: Kirigami.Theme.alternateBackgroundColor
    height: 700
    title: qsTr("REST Commands Editor")
    visible: false
    width: 700

    property int selectedCommandIndex: -1
    property var methodNames: ["GET", "POST", "PUT", "DELETE", "WS", "WSS"]
    property var obsActionNames: [qsTr("Set Profile"), qsTr("Set Scene"), qsTr("Set Scene Collection")]

    onVisibilityChanged: {
        if (visible) {
            // Center over the main application window. From this nested component "window" is
            // that outer window, not this one. The top edge is clamped so a dialog taller than
            // the main window never rises above its top corner.
            x = root.hostWindow.x + (root.hostWindow.width - width) / 2;
            y = Math.max(root.hostWindow.y, root.hostWindow.y + (root.hostWindow.height - height) / 2);
            CPlay.httpClientModel.updateCommandsList();
            selectedCommandIndex = -1;
            clearEditFields();
        }
    }

    Connections {
        target: CPlay.httpClientModel
        function onResponseChanged() {
            var status = CPlay.httpClientModel.lastStatusCode;
            if (status > 0) {
                statusLabel.text = "Status: " + status;
                statusLabel.color = (status >= 200 && status < 300) ? "green" : "orange";
                responseArea.text = CPlay.httpClientModel.lastResponseBody;
            } else {
                statusLabel.text = "Error: " + CPlay.httpClientModel.lastError;
                statusLabel.color = "red";
                responseArea.text = "";
            }
        }
    }

    Connections {
        target: CPlay.wwsClientModel
        function onResponseChanged() {
            var status = CPlay.wwsClientModel.lastStatusCode;
            if (status > 0) {
                statusLabel.text = "Status: " + status;
                statusLabel.color = (status >= 200 && status < 300) ? "green" : "orange";
                responseArea.text = CPlay.wwsClientModel.lastResponseBody;
            } else {
                statusLabel.text = "Error: " + CPlay.wwsClientModel.lastError;
                statusLabel.color = "red";
                responseArea.text = "";
            }
        }
    }

    function requestInProgress() {
        return CPlay.httpClientModel.requestInProgress || CPlay.wwsClientModel.requestInProgress;
    }

    function sendCommand(url, method, parameters, ignoreStatus) {
        if (method === 4 || method === 5 || url.indexOf("ws://") === 0 || url.indexOf("wss://") === 0) {
            CPlay.wwsClientModel.sendRequest(url, parameters, ignoreStatus);
        } else {
            CPlay.httpClientModel.sendRequest(url, method, parameters, ignoreStatus);
        }
    }

    function clearEditFields() {
        editTitle.text = "";
        editUrl.text = "";
        editMethod.currentIndex = 0;
        editIgnoreStatus.checked = false;
        obsConnectCheckBox.checked = false;
        obsActionComboBox.currentIndex = 0;
        obsOptionComboBox.currentIndex = -1;
        obsCustomRequestType.text = "SetCurrentProgramScene";
        paramsModel.clear();
        responseArea.text = "";
        statusLabel.text = "";
    }

    function loadCommand(index) {
        if (index < 0 || index >= CPlay.httpClientModel.numberOfCommands)
            return;
        var m = CPlay.httpClientModel;
        editTitle.text = m.data(m.index(index, 0), Qt.UserRole);
        editUrl.text = m.data(m.index(index, 0), Qt.UserRole + 1);
        editMethod.currentIndex = Math.max(0, Math.min(m.data(m.index(index, 0), Qt.UserRole + 2), root.methodNames.length - 1));
        loadParametersFromJson(m.data(m.index(index, 0), Qt.UserRole + 3));
        editIgnoreStatus.checked = m.data(m.index(index, 0), Qt.UserRole + 4);
        updateObsOptions();
        responseArea.text = "";
        statusLabel.text = "";
    }

    function loadParametersFromJson(jsonStr) {
        paramsModel.clear();
        obsConnectCheckBox.checked = false;
        obsActionComboBox.currentIndex = -1;
        obsOptionComboBox.currentIndex = -1;
        obsCustomRequestType.text = "SetCurrentProgramScene";
        if (!jsonStr || jsonStr === "")
            return;
        try {
            let arr = JSON.parse(jsonStr);
            if (Array.isArray(arr)) {
                for (let i = 0; i < arr.length; i++) {
                    let name = arr[i].name || "";
                    let value = arr[i].value || "";
                    if (name === "requestType") {
                        obsConnectCheckBox.checked = true;
                        obsCustomRequestType.text = value;
                        setObsHelperFromRequestType(value);
                    } else if (name.indexOf("requestData.") === 0) {
                        let dataName = name.substring(12);
                        paramsModel.append({"paramName": dataName, "paramValue": value});
                        if (dataName === obsOptionParameterName()) {
                            obsOptionComboBox.editText = value;
                        }
                    } else {
                        paramsModel.append({"paramName": name, "paramValue": value});
                    }
                }
            }
        } catch(e) {
            // Backward compatibility: try old format
            let pairs = jsonStr.split("&");
            for (let j = 0; j < pairs.length; j++) {
                let eqIdx = pairs[j].indexOf("=");
                if (eqIdx >= 0) {
                    paramsModel.append({"paramName": pairs[j].substring(0, eqIdx), "paramValue": pairs[j].substring(eqIdx + 1)});
                } else if (pairs[j] !== "") {
                    paramsModel.append({"paramName": pairs[j], "paramValue": ""});
                }
            }
        }
    }

    function getParametersAsJson() {
        var arr = [];
        if (isObsCommand()) {
            let requestType = obsCustomRequestType.text;
            if (requestType !== "") {
                arr.push({"name": "requestType", "value": requestType});
            }
        }
        for (let i = 0; i < paramsModel.count; i++) {
            let item = paramsModel.get(i);
            if (item.paramName !== "") {
                let paramName = isObsCommand() && obsCustomRequestType.text !== "" ? "requestData." + item.paramName : item.paramName;
                arr.push({"name": paramName, "value": item.paramValue});
            }
        }
        if (arr.length === 0)
            return "";
        return JSON.stringify(arr);
    }

    function methodName(method) {
        return (method >= 0 && method < root.methodNames.length) ? root.methodNames[method] : "";
    }

    function isObsCommand() {
        return obsConnectCheckBox.checked && editMethod.currentIndex === 4;
    }

    function obsRequestType() {
        if (!isObsCommand())
            return "";
        return obsCustomRequestType.text;
    }

    function obsRequestTypeForAction(actionIndex) {
        if (actionIndex === 0)
            return "SetCurrentProfile";
        if (actionIndex === 1)
            return "SetCurrentProgramScene";
        if (actionIndex === 2)
            return "SetCurrentSceneCollection";
        return "";
    }

    function obsOptionParameterName() {
        return obsOptionParameterNameForAction(obsActionComboBox.currentIndex);
    }

    function obsOptionParameterNameForAction(actionIndex) {
        if (actionIndex === 0)
            return "profileName";
        if (actionIndex === 1)
            return "sceneName";
        if (actionIndex === 2)
            return "sceneCollectionName";
        return "";
    }

    function setOrAppendParameter(paramName, paramValue) {
        if (paramName === "")
            return;
        for (let i = 0; i < paramsModel.count; i++) {
            if (paramsModel.get(i).paramName === paramName) {
                paramsModel.setProperty(i, "paramValue", paramValue);
                return;
            }
        }
        paramsModel.append({"paramName": paramName, "paramValue": paramValue});
    }

    function removeObsHelperParametersExcept(paramNameToKeep) {
        for (let i = paramsModel.count - 1; i >= 0; i--) {
            let paramName = paramsModel.get(i).paramName;
            if (paramName !== paramNameToKeep && (paramName === "profileName" || paramName === "sceneName" || paramName === "sceneCollectionName")) {
                paramsModel.remove(i);
            }
        }
    }

    function applyObsHelperAction() {
        if (!isObsCommand() || obsActionComboBox.currentIndex < 0)
            return;
        obsCustomRequestType.text = obsRequestTypeForAction(obsActionComboBox.currentIndex);
        var optionParameterName = obsOptionParameterName();
        removeObsHelperParametersExcept(optionParameterName);
        setOrAppendParameter(optionParameterName, obsOptionComboBox.currentText);
        updateObsOptions();
    }

    function applyObsHelperTarget() {
        if (!isObsCommand() || obsActionComboBox.currentIndex < 0)
            return;
        setOrAppendParameter(obsOptionParameterName(), obsOptionComboBox.currentText);
    }

    function setObsHelperFromRequestType(requestType) {
        if (requestType === "SetCurrentProfile") {
            obsActionComboBox.currentIndex = 0;
        } else if (requestType === "SetCurrentProgramScene") {
            obsActionComboBox.currentIndex = 1;
        } else if (requestType === "SetCurrentSceneCollection") {
            obsActionComboBox.currentIndex = 2;
        } else {
            obsActionComboBox.currentIndex = -1;
        }
    }

    function updateObsOptions() {
        if (!isObsCommand() || obsActionComboBox.currentIndex < 0 || editUrl.text === "")
            return;
        CPlay.wwsClientModel.updateObsOptions(editUrl.text, obsActionComboBox.currentIndex);
    }

    ListModel {
        id: paramsModel
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 10
        spacing: 8

        RowLayout {
            Layout.fillWidth: true

            Rectangle {
                color: Kirigami.Theme.alternateBackgroundColor
                Layout.preferredHeight: 1
                Layout.preferredWidth: Kirigami.Units.gridUnit
            }
            Kirigami.Heading {
                text: qsTr("Predefined REST Commands")
            }
            Rectangle {
                Layout.fillWidth: true
                color: Kirigami.Theme.alternateBackgroundColor
                Layout.preferredHeight: 1
            }
        }

        // Command list
        RowLayout {
            Layout.fillWidth: true
            Layout.preferredHeight: 170
            Layout.bottomMargin: 10
            spacing: 8

            ColumnLayout {
                Layout.alignment: Qt.AlignTop
                Layout.preferredWidth: moveUpButton.implicitWidth
                Layout.fillHeight: true
                Layout.maximumWidth: Layout.preferredWidth
                spacing: 4

                ToolButton {
                    id: moveUpButton
                    icon.name: "go-up"
                    visible: true
                    enabled: root.selectedCommandIndex > 0
                    ToolTip.visible: hovered
                    ToolTip.text: qsTr("Move up")
                    onClicked: {
                        CPlay.httpClientModel.moveCommand(root.selectedCommandIndex, root.selectedCommandIndex - 1);
                        root.selectedCommandIndex = root.selectedCommandIndex - 1;
                        commandsList.currentIndex = root.selectedCommandIndex;
                        root.loadCommand(root.selectedCommandIndex);
                    }
                }
                ToolButton {
                    id: moveDownButton
                    icon.name: "go-down"
                    visible: true
                    enabled: root.selectedCommandIndex >= 0 && root.selectedCommandIndex < CPlay.httpClientModel.numberOfCommands - 1
                    ToolTip.visible: hovered
                    ToolTip.text: qsTr("Move down")
                    onClicked: {
                        CPlay.httpClientModel.moveCommand(root.selectedCommandIndex, root.selectedCommandIndex + 1);
                        root.selectedCommandIndex = root.selectedCommandIndex + 1;
                        commandsList.currentIndex = root.selectedCommandIndex;
                        root.loadCommand(root.selectedCommandIndex);
                    }
                }
            }

            ListView {
                id: commandsList
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                model: CPlay.httpClientModel
                currentIndex: root.selectedCommandIndex

                delegate: ItemDelegate {
                    id: commandRow
                    required property var model
                    required property int index
                    width: commandsList.width
                    highlighted: commandRow.index === root.selectedCommandIndex
                    contentItem: RowLayout {
                        Label {
                            Layout.fillWidth: true
                            text: commandRow.model.title
                            elide: Text.ElideRight
                        }
                        Label {
                            text: root.methodName(commandRow.model.method) + " "
                            font.bold: true
                            color: Kirigami.Theme.disabledTextColor
                        }
                        Label {
                            text: commandRow.model.url
                            elide: Text.ElideMiddle
                            Layout.preferredWidth: 250
                            color: Kirigami.Theme.disabledTextColor
                        }
                    }
                    onClicked: {
                        root.selectedCommandIndex = commandRow.index;
                        root.loadCommand(commandRow.index);
                    }
                }

                ScrollBar.vertical: ScrollBar {}
            }
        }

        // Edit area
        RowLayout {
            Layout.fillWidth: true

            Rectangle {
                color: Kirigami.Theme.alternateBackgroundColor
                Layout.preferredHeight: 1
                Layout.preferredWidth: Kirigami.Units.gridUnit
            }
            Kirigami.Heading {
                level: 3
                text: root.selectedCommandIndex >= 0 ? qsTr("Edit Command") : qsTr("New Command")
            }
            Rectangle {
                Layout.fillWidth: true
                color: Kirigami.Theme.alternateBackgroundColor
                Layout.preferredHeight: 1
            }
        }

        GridLayout {
            Layout.fillWidth: true
            columns: 2
            columnSpacing: 8
            rowSpacing: 6

            Label { text: qsTr("Title:"); Layout.alignment: Qt.AlignRight }
            TextField {
                id: editTitle
                Layout.fillWidth: true
                placeholderText: "Command name"
            }

            Label { text: qsTr("URL:"); Layout.alignment: Qt.AlignRight }
            TextField {
                id: editUrl
                Layout.fillWidth: true
                placeholderText: "http://host:port/path or ws://host:port/path"
            }

            Label { text: qsTr("Method:"); Layout.alignment: Qt.AlignRight }
            ComboBox {
                id: editMethod
                Layout.fillWidth: true
                model: root.methodNames
                currentIndex: 0
            }

            Label {
                text: qsTr("OBS:")
                Layout.alignment: Qt.AlignRight
                visible: editMethod.currentIndex === 4
            }
            CheckBox {
                id: obsConnectCheckBox
                Layout.fillWidth: true
                text: qsTr("Connecting to OBS")
                visible: editMethod.currentIndex === 4
                onToggled: {
                    if (checked && obsCustomRequestType.text === "") {
                        obsCustomRequestType.text = "SetCurrentProgramScene";
                    }
                    root.updateObsOptions();
                }
            }

            Label {
                text: qsTr("OBS helper:")
                Layout.alignment: Qt.AlignRight
                visible: root.isObsCommand()
            }
            ComboBox {
                id: obsActionComboBox
                Layout.fillWidth: true
                model: root.obsActionNames
                visible: root.isObsCommand()
                onActivated: {
                    obsOptionComboBox.currentIndex = -1;
                    obsOptionComboBox.editText = "";
                    root.applyObsHelperAction();
                }
            }

            Label {
                text: ""
                visible: root.isObsCommand()
            }
            Label {
                Layout.fillWidth: true
                text: qsTr("Helper only: choosing a preset fills the request and data fields below. Only those fields are saved and loaded.")
                wrapMode: Text.WordWrap
                color: Kirigami.Theme.disabledTextColor
                visible: root.isObsCommand()
            }

            Label {
                text: qsTr("OBS target helper:")
                Layout.alignment: Qt.AlignRight
                visible: root.isObsCommand() && obsActionComboBox.currentIndex >= 0
            }
            RowLayout {
                Layout.fillWidth: true
                visible: root.isObsCommand() && obsActionComboBox.currentIndex >= 0

                ComboBox {
                    id: obsOptionComboBox
                    Layout.fillWidth: true
                    editable: true
                    model: CPlay.wwsClientModel.obsOptions
                    enabled: !CPlay.wwsClientModel.obsOptionsInProgress
                    onActivated: root.applyObsHelperTarget()
                    onAccepted: root.applyObsHelperTarget()
                    onEditTextChanged: root.applyObsHelperTarget()
                }
                ToolButton {
                    icon.name: "view-refresh"
                    icon.height: 16
                    enabled: editUrl.text !== "" && !CPlay.wwsClientModel.obsOptionsInProgress
                    onClicked: root.updateObsOptions()
                }
            }

            Label {
                text: qsTr("OBS request:")
                Layout.alignment: Qt.AlignRight
                visible: root.isObsCommand()
            }
            TextField {
                id: obsCustomRequestType
                Layout.fillWidth: true
                text: "SetCurrentProgramScene"
                visible: root.isObsCommand()
            }

            Label { text: qsTr("Ignore Status:"); Layout.alignment: Qt.AlignRight }
            CheckBox {
                id: editIgnoreStatus
                checked: false
                text: qsTr("Do not wait for response (assume OK)")
            }

            Label {
                text: root.isObsCommand() && root.obsRequestType() !== "" ? qsTr("Request data:") : qsTr("Parameters:")
                Layout.alignment: Qt.AlignRight | Qt.AlignTop
            }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 4

                Repeater {
                    model: paramsModel
                    delegate: RowLayout {
                        id: parameterRow
                        required property int index
                        required property string paramValue
                        required property string paramName
                        Layout.fillWidth: true
                        spacing: 4

                        TextField {
                            Layout.preferredWidth: 150
                            placeholderText: root.isObsCommand() && root.obsRequestType() !== "" ? "Name" : "Name"
                            text: parameterRow.paramName
                            onTextChanged: paramsModel.setProperty(parameterRow.index, "paramName", text)
                        }
                        Label { text: "=" }
                        TextField {
                            Layout.fillWidth: true
                            placeholderText: "Value"
                            text: parameterRow.paramValue
                            onTextChanged: paramsModel.setProperty(parameterRow.index, "paramValue", text)
                        }
                        ToolButton {
                            icon.name: "list-remove"
                            icon.height: 16
                            onClicked: paramsModel.remove(parameterRow.index)
                        }
                    }
                }

                Button {
                    text: qsTr("+ Add Parameter")
                    icon.name: "list-add"
                    onClicked: paramsModel.append({"paramName": "", "paramValue": ""})
                }
            }
        }

        // Action buttons
        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            Button {
                text: qsTr("Add New")
                icon.name: "list-add"
                enabled: editTitle.text !== "" && editUrl.text !== ""
                onClicked: {
                    CPlay.httpClientModel.addCommand(editTitle.text, editUrl.text,
                        editMethod.currentIndex, root.getParametersAsJson(),
                        editIgnoreStatus.checked);
                    root.selectedCommandIndex = CPlay.httpClientModel.numberOfCommands - 1;
                }
            }
            Button {
                text: qsTr("Update")
                icon.name: "document-save"
                enabled: root.selectedCommandIndex >= 0 && editTitle.text !== "" && editUrl.text !== ""
                onClicked: {
                    CPlay.httpClientModel.updateCommand(root.selectedCommandIndex,
                        editTitle.text, editUrl.text,
                        editMethod.currentIndex, root.getParametersAsJson(),
                        editIgnoreStatus.checked);
                }
            }
            Button {
                text: qsTr("Remove")
                icon.name: "list-remove"
                enabled: root.selectedCommandIndex >= 0
                onClicked: {
                    CPlay.httpClientModel.removeCommand(root.selectedCommandIndex);
                    root.selectedCommandIndex = -1;
                    root.clearEditFields();
                }
            }
            Item { Layout.fillWidth: true }
            Button {
                text: root.requestInProgress() ? qsTr("Sending...") : qsTr("Trigger")
                icon.name: "media-playback-start"
                enabled: editUrl.text !== "" && !root.requestInProgress()
                onClicked: {
                    statusLabel.text = "Sending...";
                    statusLabel.color = Kirigami.Theme.disabledTextColor;
                    responseArea.text = "";
                    root.sendCommand(editUrl.text, editMethod.currentIndex,
                        root.getParametersAsJson(), editIgnoreStatus.checked);
                }
            }
        }

        // Response section
        RowLayout {
            Layout.fillWidth: true

            Rectangle {
                color: Kirigami.Theme.alternateBackgroundColor
                Layout.preferredHeight: 1
                Layout.preferredWidth: Kirigami.Units.gridUnit
            }
            Kirigami.Heading {
                level: 3
                text: qsTr("Response")
            }
            Label {
                id: statusLabel
                text: ""
                font.bold: true
            }
            Rectangle {
                Layout.fillWidth: true
                color: Kirigami.Theme.alternateBackgroundColor
                Layout.preferredHeight: 1
            }
        }

        ScrollView {
            Layout.fillWidth: true
            Layout.fillHeight: true

            TextArea {
                id: responseArea
                readOnly: true
                wrapMode: TextEdit.Wrap
                font.family: "monospace"
                placeholderText: "Response will appear here after triggering a command..."
            }
        }
    }
}
