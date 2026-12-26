/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts

import org.kde.kirigami as Kirigami
import org.ctoolbox.cplay

// Panel of a Shader layer in the layer view: its time and texture size, and a control for each
// parameter the shader has.
Rectangle {
    id: root

    required property LayerQtItem layerView

    color: Qt.alpha(Kirigami.Theme.backgroundColor, 0.92)
    radius: 5

    // The image below has its own mouse handling.
    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.AllButtons
        onWheel: wheel => wheel.accepted = true
    }

    ColorDialog {
        id: colorDialog

        property string inputName: ""

        options: ColorDialog.ShowAlphaChannel

        onAccepted: root.layerView.setLayerShaderInput(inputName, [selectedColor.r, selectedColor.g, selectedColor.b, selectedColor.a])
    }

    // One number: a slider for quick changes and a field for exact ones.
    component NumberControl: RowLayout {
        id: numberControl

        property real from: 0
        property real to: 1
        property real value: 0
        property string prefix: ""
        readonly property real range: to - from

        signal modified(real newValue)

        spacing: Kirigami.Units.smallSpacing

        Label {
            text: numberControl.prefix
            visible: text !== ""
        }
        Slider {
            Layout.fillWidth: true
            focusPolicy: Qt.NoFocus
            from: numberControl.from
            to: numberControl.to
            value: numberControl.value

            onMoved: numberControl.modified(value)
        }
        DecimalSpinBox {
            Layout.preferredWidth: Kirigami.Units.gridUnit * 6
            decimals: numberControl.range > 500 ? 0 : (numberControl.range > 20 ? 1 : (numberControl.range > 2 ? 2 : 3))
            editable: true
            realFrom: numberControl.from
            realTo: numberControl.to
            realStepSize: numberControl.range > 500 ? 1 : numberControl.range / 100
            realValue: numberControl.value

            onRealValueModified: newValue => numberControl.modified(newValue)
        }
    }

    ScrollView {
        id: scrollView

        anchors.fill: parent
        anchors.margins: Kirigami.Units.largeSpacing
        contentWidth: availableWidth

        ColumnLayout {
            width: scrollView.availableWidth
            spacing: Kirigami.Units.smallSpacing

            Label {
                Layout.fillWidth: true
                font.pointSize: 9
                text: root.layerView.layerShaderDescription
                textFormat: Text.PlainText
                visible: text !== ""
                wrapMode: Text.Wrap
            }

            RowLayout {
                spacing: Kirigami.Units.smallSpacing

                ToolButton {
                    focusPolicy: Qt.NoFocus
                    icon.name: root.layerView.layerShaderPaused ? "media-playback-start" : "media-playback-pause"
                    text: root.layerView.layerShaderPaused ? qsTr("Run") : qsTr("Pause")

                    onClicked: root.layerView.layerShaderPaused = !root.layerView.layerShaderPaused

                    ToolTip.visible: hovered
                    ToolTip.text: qsTr("Hold the time of the shader, on the nodes too. Not saved with the presentation.")
                }
                ToolButton {
                    focusPolicy: Qt.NoFocus
                    icon.name: "media-skip-backward"
                    text: qsTr("Restart")

                    onClicked: root.layerView.restartLayerShader()

                    ToolTip.visible: hovered
                    ToolTip.text: qsTr("Start from time 0")
                }
                ToolButton {
                    focusPolicy: Qt.NoFocus
                    icon.name: "view-refresh"
                    text: qsTr("Reload")

                    onClicked: root.layerView.reloadLayerShader()

                    ToolTip.visible: hovered
                    ToolTip.text: qsTr("Read the shader file again. This also happens by itself when the file changes.")
                }
            }

            GridLayout {
                Layout.fillWidth: true
                columnSpacing: Kirigami.Units.smallSpacing
                columns: 2
                rowSpacing: Kirigami.Units.smallSpacing

                Label {
                    Layout.alignment: Qt.AlignRight
                    text: qsTr("Speed:")
                }
                RowLayout {
                    DecimalSpinBox {
                        decimals: 2
                        editable: true
                        realFrom: 0
                        realTo: 100
                        realStepSize: 0.1
                        realValue: root.layerView.layerShaderSpeed
                        suffix: "x"

                        onRealValueModified: newValue => root.layerView.layerShaderSpeed = newValue
                    }
                    CheckBox {
                        checked: root.layerView.layerShaderRestart
                        focusPolicy: Qt.NoFocus
                        text: qsTr("Restart when shown")

                        onToggled: root.layerView.layerShaderRestart = checked

                        ToolTip.visible: hovered
                        ToolTip.text: qsTr("Start from time 0 each time the layer is shown. When off, the time keeps running while the layer is hidden.")
                    }
                }

                Label {
                    Layout.alignment: Qt.AlignRight
                    text: qsTr("Size:")
                }
                RowLayout {
                    DeferredSpinBox {
                        id: widthSpinBox

                        editable: true
                        from: 16
                        to: 16384
                        stepSize: 256
                        value: root.layerView.layerShaderSize.width

                        onValueModified: root.layerView.layerShaderSize = Qt.size(value, heightSpinBox.value)

                        ToolTip.visible: hovered
                        ToolTip.text: qsTr("Size of the picture the shader draws, in pixels. Square for a dome, 2:1 for a sphere (EQR). A larger picture is sharper but takes more of the graphics card on every machine.")
                    }
                    Label {
                        text: "x"
                    }
                    DeferredSpinBox {
                        id: heightSpinBox

                        editable: true
                        from: 16
                        to: 16384
                        stepSize: 256
                        value: root.layerView.layerShaderSize.height

                        onValueModified: root.layerView.layerShaderSize = Qt.size(widthSpinBox.value, value)
                    }
                    ToolButton {
                        focusPolicy: Qt.NoFocus
                        icon.name: "edit-reset"

                        onClicked: root.layerView.defaultLayerShaderSize()

                        ToolTip.visible: hovered
                        ToolTip.text: qsTr("Use the size that suits the grid of the layer")
                    }
                }
            }

            RowLayout {
                Layout.topMargin: Kirigami.Units.smallSpacing

                Label {
                    Layout.fillWidth: true
                    font.bold: true
                    text: qsTr("Parameters")
                }
                ToolButton {
                    enabled: root.layerView.layerShaderInputs.length > 0
                    focusPolicy: Qt.NoFocus
                    icon.name: "edit-reset"

                    onClicked: root.layerView.resetLayerShaderInputs()

                    ToolTip.visible: hovered
                    ToolTip.text: qsTr("Set all parameters to the values in the shader file")
                }
            }
            Label {
                Layout.fillWidth: true
                font.pointSize: 9
                opacity: 0.7
                text: qsTr("This shader has no parameters.")
                visible: root.layerView.layerShaderInputs.length === 0 && !root.layerView.layerHasError
                wrapMode: Text.Wrap
            }

            Repeater {
                model: root.layerView.layerShaderInputs

                delegate: ColumnLayout {
                    id: inputRow

                    required property var modelData
                    readonly property string type: modelData.type
                    // An event has no value.
                    readonly property var values: root.layerView.layerShaderValues[modelData.name] ?? [0, 0, 0, 0]
                    // A point without a range is in pixels of the picture.
                    readonly property bool inPixels: type === "point2D" && !modelData.hasRange

                    function set(newValues) {
                        root.layerView.setLayerShaderInput(modelData.name, newValues);
                    }

                    Layout.fillWidth: true
                    spacing: 0

                    Label {
                        Layout.fillWidth: true
                        elide: Text.ElideRight
                        font.pointSize: 9
                        text: inputRow.modelData.label
                        textFormat: Text.PlainText
                        visible: inputRow.type !== "bool" && inputRow.type !== "event"
                    }
                    NumberControl {
                        Layout.fillWidth: true
                        from: inputRow.modelData.minimum[0]
                        to: inputRow.modelData.maximum[0]
                        value: inputRow.values[0]
                        visible: inputRow.type === "float"

                        onModified: newValue => inputRow.set([newValue])
                    }
                    CheckBox {
                        checked: inputRow.values[0] !== 0
                        focusPolicy: Qt.NoFocus
                        text: inputRow.modelData.label
                        visible: inputRow.type === "bool"

                        onToggled: inputRow.set([checked ? 1 : 0])
                    }
                    ComboBox {
                        Layout.fillWidth: true
                        currentIndex: inputRow.modelData.choices.findIndex(choice => choice.value === inputRow.values[0])
                        focusPolicy: Qt.NoFocus
                        model: inputRow.modelData.choices
                        textRole: "text"
                        valueRole: "value"
                        visible: inputRow.type === "long" && inputRow.modelData.choices.length > 0

                        onActivated: index => inputRow.set([inputRow.modelData.choices[index].value])
                    }
                    DeferredSpinBox {
                        editable: true
                        from: inputRow.type === "long" ? inputRow.modelData.minimum[0] : 0
                        to: inputRow.type === "long" ? inputRow.modelData.maximum[0] : 0
                        value: inputRow.type === "long" ? inputRow.values[0] : 0
                        visible: inputRow.type === "long" && inputRow.modelData.choices.length === 0

                        onValueModified: inputRow.set([value])
                    }
                    Button {
                        Layout.preferredHeight: Kirigami.Units.gridUnit * 1.6
                        Layout.preferredWidth: Kirigami.Units.gridUnit * 6
                        focusPolicy: Qt.NoFocus
                        visible: inputRow.type === "color"

                        background: Rectangle {
                            border.color: Kirigami.Theme.textColor
                            border.width: 1
                            color: Qt.rgba(inputRow.values[0], inputRow.values[1] ?? 0, inputRow.values[2] ?? 0, inputRow.values[3] ?? 1)
                            radius: 4
                        }

                        onClicked: {
                            colorDialog.inputName = inputRow.modelData.name;
                            colorDialog.selectedColor = Qt.rgba(inputRow.values[0], inputRow.values[1], inputRow.values[2], inputRow.values[3]);
                            colorDialog.open();
                        }

                        ToolTip.visible: hovered
                        ToolTip.text: qsTr("Choose the color")
                    }
                    NumberControl {
                        Layout.fillWidth: true
                        from: inputRow.inPixels ? 0 : inputRow.modelData.minimum[0]
                        prefix: "x"
                        to: inputRow.inPixels ? root.layerView.layerShaderSize.width : inputRow.modelData.maximum[0]
                        value: inputRow.values[0]
                        visible: inputRow.type === "point2D"

                        onModified: newValue => inputRow.set([newValue, inputRow.values[1]])
                    }
                    NumberControl {
                        Layout.fillWidth: true
                        from: inputRow.inPixels || inputRow.type !== "point2D" ? 0 : inputRow.modelData.minimum[1]
                        prefix: "y"
                        to: inputRow.inPixels ? root.layerView.layerShaderSize.height : (inputRow.type === "point2D" ? inputRow.modelData.maximum[1] : 1)
                        value: inputRow.values[1] ?? 0
                        visible: inputRow.type === "point2D"

                        onModified: newValue => inputRow.set([inputRow.values[0], newValue])
                    }
                    Button {
                        focusPolicy: Qt.NoFocus
                        icon.name: "media-playback-start"
                        text: inputRow.modelData.label
                        visible: inputRow.type === "event"

                        onClicked: root.layerView.triggerLayerShaderEvent(inputRow.modelData.name)

                        ToolTip.visible: hovered
                        ToolTip.text: qsTr("Trigger this now, on all machines")
                    }
                }
            }
        }
    }
}
