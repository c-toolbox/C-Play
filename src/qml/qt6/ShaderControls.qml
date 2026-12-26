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
import QtQuick.Window

import org.kde.kirigami as Kirigami
import org.ctoolbox.cplay

// Panel of a Shader layer in the layer view: what it is used for, its time and texture size, and a
// control for each parameter the shader has, which can follow the sound.
Rectangle {
    id: root

    required property LayerQtItem layerView

    // As an effect: the layers it can change (see LayersModel::effectTargets()).
    property var targets: []
    readonly property bool followsSound: layerView.layerShaderSound.length > 0

    function updateTargets() {
        targets = layerView.layerShaderEffect ? CPlay.slides.selected.effectTargets(layerView.layerIdx) : [];
    }

    Component.onCompleted: updateTargets()

    Connections {
        function onLayerShaderChanged() {
            root.updateTargets();
        }

        target: root.layerView
    }
    Connections {
        function onDataChanged() {
            Qt.callLater(root.updateTargets);
        }
        function onModelReset() {
            Qt.callLater(root.updateTargets);
        }
        function onRowsInserted() {
            Qt.callLater(root.updateTargets);
        }
        function onRowsMoved() {
            Qt.callLater(root.updateTargets);
        }
        function onRowsRemoved() {
            Qt.callLater(root.updateTargets);
        }

        target: CPlay.slides.selected
    }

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

    Loader {
        id: shaderBrowserLoader

        active: false

        sourceComponent: ShaderBrowser {
            currentFile: root.layerView.layerFilePath
            parentWindow: root.Window.window

            onChosen: file => root.layerView.setLayerShaderFile(CPlay.player.checkAndCorrectPath(file))
            onVisibleChanged: {
                if (!visible)
                    Qt.callLater(() => shaderBrowserLoader.active = false);
            }
        }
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

            Button {
                Layout.fillWidth: true
                focusPolicy: Qt.NoFocus
                icon.name: "view-preview"
                text: qsTr("Change Shader")

                onClicked: {
                    shaderBrowserLoader.active = true;
                    shaderBrowserLoader.item.requestActivate();
                }

                ToolTip.visible: hovered
                ToolTip.text: qsTr("Choose another shader for this layer by what it looks like. The parameters start from the values in its file.")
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
                    text: qsTr("Use as:")
                }
                ComboBox {
                    Layout.fillWidth: true
                    currentIndex: root.layerView.layerShaderEffect ? 1 : 0
                    enabled: !root.layerView.layerShaderNeedsPicture
                    focusPolicy: Qt.NoFocus
                    model: [qsTr("A picture of its own"), qsTr("Effect on other layers")]

                    onActivated: index => root.layerView.layerShaderEffect = index === 1

                    ToolTip.visible: hovered
                    ToolTip.text: root.layerView.layerShaderNeedsPicture
                                  ? qsTr("This shader changes a picture, so it can only be an effect on other layers.")
                                  : qsTr("As an effect the shader is drawn over the pictures of the layers you choose. They keep their place, grid and fades.")
                }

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
                    text: qsTr("Detail:")
                    visible: root.layerView.layerShaderEffect
                }
                ComboBox {
                    Layout.fillWidth: true
                    currentIndex: root.layerView.layerShaderReduction === 4 ? 2 : root.layerView.layerShaderReduction === 2 ? 1 : 0
                    focusPolicy: Qt.NoFocus
                    model: [qsTr("As the layer"), qsTr("Half the size"), qsTr("A quarter of the size")]
                    visible: root.layerView.layerShaderEffect

                    onActivated: index => root.layerView.layerShaderReduction = 1 << index

                    ToolTip.visible: hovered
                    ToolTip.text: qsTr("Size of the picture the effect makes of each layer. A smaller one takes less of the graphics card on every machine.")
                }

                Label {
                    Layout.alignment: Qt.AlignRight
                    text: qsTr("Size:")
                    visible: !root.layerView.layerShaderEffect
                }
                RowLayout {
                    visible: !root.layerView.layerShaderEffect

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

            Label {
                Layout.fillWidth: true
                Layout.topMargin: Kirigami.Units.smallSpacing
                font.bold: true
                text: qsTr("Effect on")
                visible: root.layerView.layerShaderEffect
            }
            Repeater {
                model: root.targets

                delegate: CheckBox {
                    required property var modelData

                    Layout.fillWidth: true
                    checked: modelData.used
                    focusPolicy: Qt.NoFocus
                    text: qsTr("%1 (%2)").arg(modelData.title).arg(modelData.type)

                    onToggled: {
                        CPlay.slides.selected.setEffectTarget(root.layerView.layerIdx, modelData.row, checked);
                        CPlay.slides.needsSync = true;
                        Qt.callLater(root.updateTargets);
                    }
                }
            }
            Label {
                Layout.fillWidth: true
                font.pointSize: 9
                opacity: 0.7
                text: {
                    if (root.targets.length === 0)
                        return qsTr("There is no other layer with a picture in this slide.");
                    if (!root.targets.some(target => target.used))
                        return qsTr("Choose the layers that the effect changes.");
                    if (!root.layerView.layerShaderEffectShown)
                        return qsTr("Not seen now: show this layer and at least one of those it changes.");
                    return qsTr("The visibility of this layer is the strength of the effect.");
                }
                visible: root.layerView.layerShaderEffect
                wrapMode: Text.Wrap
            }

            // The sound as the shader gets it.
            RowLayout {
                Layout.fillWidth: true
                Layout.topMargin: Kirigami.Units.smallSpacing
                spacing: Kirigami.Units.smallSpacing
                visible: root.followsSound

                Repeater {
                    model: [qsTr("Level"), qsTr("Bass"), qsTr("Mid"), qsTr("Treble"), qsTr("Beat")]

                    delegate: ColumnLayout {
                        id: bandMeter

                        required property int index
                        required property string modelData

                        Layout.fillWidth: true
                        Layout.preferredWidth: 1
                        spacing: 2

                        Label {
                            font.pointSize: 8
                            text: bandMeter.modelData
                        }
                        Rectangle {
                            Layout.fillWidth: true
                            color: Qt.alpha(Kirigami.Theme.textColor, 0.2)
                            implicitHeight: 5
                            radius: 2

                            Rectangle {
                                color: Kirigami.Theme.highlightColor
                                height: parent.height
                                radius: 2
                                width: parent.width * (root.layerView.layerShaderSound[bandMeter.index] ?? 0)
                            }
                        }
                    }
                }
            }
            Label {
                Layout.fillWidth: true
                color: Kirigami.Theme.negativeTextColor
                font.pointSize: 9
                text: root.layerView.layerShaderSoundProblem
                textFormat: Text.PlainText
                visible: text !== ""
                wrapMode: Text.Wrap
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
                    readonly property bool canFollowSound: type === "float" || type === "event"
                    // Band and amount while it follows the sound.
                    readonly property var soundLink: root.layerView.layerShaderSoundLinks[modelData.name]

                    function set(newValues) {
                        root.layerView.setLayerShaderInput(modelData.name, newValues);
                    }

                    Layout.fillWidth: true
                    spacing: 0

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: Kirigami.Units.smallSpacing

                        Label {
                            Layout.fillWidth: true
                            elide: Text.ElideRight
                            font.pointSize: 9
                            text: inputRow.modelData.label
                            textFormat: Text.PlainText
                            visible: inputRow.type !== "bool" && inputRow.type !== "event"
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
                        ToolButton {
                            Layout.preferredHeight: Kirigami.Units.gridUnit * 1.4
                            checkable: true
                            checked: inputRow.soundLink !== undefined
                            focusPolicy: Qt.NoFocus
                            font.pointSize: 9
                            icon.height: Kirigami.Units.iconSizes.small
                            icon.name: "audio-volume-high"
                            icon.width: Kirigami.Units.iconSizes.small
                            text: inputRow.type === "event" ? qsTr("On each beat") : qsTr("Follow the sound")
                            visible: inputRow.canFollowSound

                            // The bass, by half of the range; an event uses neither.
                            onToggled: root.layerView.setLayerShaderSoundLink(inputRow.modelData.name, checked ? 1 : -1, 0.5)

                            ToolTip.visible: hovered
                            ToolTip.text: inputRow.type === "event"
                                          ? qsTr("Trigger this on each beat of the sound that the master plays")
                                          : qsTr("Move this parameter with the sound that the master plays")
                        }
                    }
                    NumberControl {
                        Layout.fillWidth: true
                        from: inputRow.modelData.minimum[0]
                        to: inputRow.modelData.maximum[0]
                        value: inputRow.values[0]
                        visible: inputRow.type === "float"

                        onModified: newValue => inputRow.set([newValue])
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: Kirigami.Units.smallSpacing
                        visible: inputRow.type === "float" && inputRow.soundLink !== undefined

                        ComboBox {
                            Layout.preferredWidth: Kirigami.Units.gridUnit * 6
                            currentIndex: inputRow.soundLink?.band ?? 0
                            focusPolicy: Qt.NoFocus
                            model: [qsTr("Level"), qsTr("Bass"), qsTr("Mid"), qsTr("Treble"), qsTr("Beat")]

                            onActivated: index => root.layerView.setLayerShaderSoundLink(inputRow.modelData.name, index, inputRow.soundLink.amount)

                            ToolTip.visible: hovered
                            ToolTip.text: qsTr("The part of the sound that moves the parameter")
                        }
                        Slider {
                            Layout.fillWidth: true
                            focusPolicy: Qt.NoFocus
                            from: -1
                            to: 1
                            value: inputRow.soundLink?.amount ?? 0

                            onMoved: root.layerView.setLayerShaderSoundLink(inputRow.modelData.name, inputRow.soundLink.band, value)

                            ToolTip.visible: hovered
                            ToolTip.text: qsTr("How far a loud sound moves the parameter from the value above, to the right up and to the left down")
                        }
                        Label {
                            Layout.preferredWidth: Kirigami.Units.gridUnit * 2.5
                            font.pointSize: 9
                            horizontalAlignment: Text.AlignRight
                            text: qsTr("%1 %").arg(Math.round((inputRow.soundLink?.amount ?? 0) * 100))
                        }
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
                }
            }
        }
    }
}
