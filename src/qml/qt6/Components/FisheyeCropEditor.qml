/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import QtQuick.Controls
import QtQml.Models

import org.ctoolbox.cplay

// Fisheye crop settings of a Dome layer or of the main video (see BaseLayer::FisheyeCrop):
// the video is a rectangle cut from a fisheye image aimed in any direction.
GridLayout {
    id: editor

    // The crop as a map with the keys enabled, fov, yaw, pitch, roll, left, right, bottom, top.
    property var crop: ({})
    // function (url) returning the fisheye windows of an SGCT config file as crop maps with a "name".
    property var readSgctConfig: null
    // Window the file dialog belongs to.
    property var dialogParent: null
    readonly property bool cropOn: !!crop && crop.enabled === true

    // A single value was edited.
    signal valueEdited(string key, var value)
    // All values were read from an SGCT config window.
    signal cropImported(var values)

    function applyWindows(windows) {
        if (windows.length === 0) {
            importStatus.text = qsTr("No fisheye windows with yaw, pitch and roll found in that config.");
        } else if (windows.length === 1) {
            applyWindow(windows[0]);
        } else {
            windowMenu.windows = windows;
            windowMenu.popup(importButton, 0, importButton.height);
        }
    }

    function applyWindow(w) {
        editor.cropImported(w);
        importStatus.text = qsTr("Imported %1.").arg(w.name);
    }

    columns: 2
    columnSpacing: 6
    rowSpacing: 8

    Label {
        text: qsTr("Fisheye crop:")
        Layout.alignment: Qt.AlignRight
    }
    RowLayout {
        Layout.fillWidth: true

        CheckBox {
            text: qsTr("Enabled")
            checked: editor.cropOn
            onToggled: editor.valueEdited("enabled", checked)

            ToolTip.text: qsTr("The video is a rectangle cut from a fisheye image aimed in any direction. It is placed back where it belongs on the dome, and it is transparent outside the video.")
            ToolTip.visible: hovered
            ToolTip.delay: 500
        }
        Item {
            Layout.fillWidth: true
        }
        Button {
            id: importButton

            text: qsTr("Import from SGCT config...")
            enabled: editor.readSgctConfig !== null
            onClicked: {
                importStatus.text = "";
                importDialog.open();
            }

            ToolTip.text: qsTr("Read the field of view, orientation and crop of a FisheyeProjection window in an SGCT config file.")
            ToolTip.visible: hovered
            ToolTip.delay: 500
        }
    }

    Label {
        visible: editor.cropOn
        text: qsTr("Field of view:")
        Layout.alignment: Qt.AlignRight
    }
    RowLayout {
        visible: editor.cropOn

        DecimalSpinBox {
            realFrom: 1
            realStepSize: 0.1
            realTo: 360
            realValue: editor.crop.fov !== undefined ? editor.crop.fov : 180
            onRealValueModified: (newValue) => editor.valueEdited("fov", newValue)
        }
        Label {
            text: qsTr("deg")
            Layout.fillWidth: true
        }
    }

    Label {
        visible: editor.cropOn
        text: qsTr("Yaw / pitch / roll:")
        Layout.alignment: Qt.AlignRight
    }
    RowLayout {
        visible: editor.cropOn

        Repeater {
            model: ["yaw", "pitch", "roll"]
            DecimalSpinBox {
                required property string modelData
                realFrom: -360
                realStepSize: 0.1
                realTo: 360
                realValue: editor.crop[modelData] !== undefined ? editor.crop[modelData] : 0
                onRealValueModified: (newValue) => editor.valueEdited(modelData, newValue)
            }
        }
        Label {
            text: qsTr("deg")
            Layout.fillWidth: true
        }
    }

    Label {
        visible: editor.cropOn
        text: qsTr("Crop left / right:")
        Layout.alignment: Qt.AlignRight
    }
    RowLayout {
        visible: editor.cropOn

        Repeater {
            model: ["left", "right"]
            DecimalSpinBox {
                required property string modelData
                decimals: 4
                realFrom: 0
                realStepSize: 0.001
                realTo: 1
                realValue: editor.crop[modelData] !== undefined ? editor.crop[modelData] : 0
                onRealValueModified: (newValue) => editor.valueEdited(modelData, newValue)
            }
        }
        Item {
            Layout.fillWidth: true
        }
    }

    Label {
        visible: editor.cropOn
        text: qsTr("Crop bottom / top:")
        Layout.alignment: Qt.AlignRight
    }
    RowLayout {
        visible: editor.cropOn

        Repeater {
            model: ["bottom", "top"]
            DecimalSpinBox {
                required property string modelData
                decimals: 4
                realFrom: 0
                realStepSize: 0.001
                realTo: 1
                realValue: editor.crop[modelData] !== undefined ? editor.crop[modelData] : 0
                onRealValueModified: (newValue) => editor.valueEdited(modelData, newValue)
            }
        }
        Item {
            Layout.fillWidth: true
        }
    }

    Label {
        id: importStatus

        visible: text !== ""
        Layout.columnSpan: 2
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
        font.italic: true
    }

    CPlayFileDialog {
        id: importDialog

        parentWindow: editor.dialogParent
        fileMode: CPlayFileDialog.OpenFile
        title: qsTr("Import fisheye crop from SGCT config")
        nameFilters: ["SGCT config (*.json)", "All files (*)"]

        onAccepted: editor.applyWindows(editor.readSgctConfig(importDialog.selectedFile))
    }

    Menu {
        id: windowMenu

        property var windows: []

        Instantiator {
            model: windowMenu.windows
            delegate: MenuItem {
                required property var modelData
                text: modelData.name
                onTriggered: editor.applyWindow(modelData)
            }
            onObjectAdded: (index, object) => windowMenu.insertItem(index, object)
            onObjectRemoved: (index, object) => windowMenu.removeItem(object)
        }
    }
}
