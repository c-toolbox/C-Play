// SPDX-License-Identifier: GPL-3.0-or-later
pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.ctoolbox.cplay

Dialog {
    id: root
    required property Main hostWindow
    parent: Overlay.overlay
    anchors.centerIn: parent
    title: qsTr("Arrange Layers")
    modal: true
    closePolicy: Popup.CloseOnEscape
    width: Math.min(890, parent.width - 24)
    height: Math.min(610, parent.height - 24)

    LayerArranger { id: arranger }
    onClosed: arranger.clear()

    property var selection: ({ names: [], skipped: 0, converted: 0, estimated: 0 })
    property var presets: []
    property bool stale: false
    readonly property var options: ({
        layout: layoutChoice.currentIndex,
        centre: centre.realValue, span: span.realValue, gap: gap.realValue,
        elevation: elevation.realValue, distance: distance.realValue,
        columns: columns.value, focus: Math.max(0, focusChoice.currentIndex),
        reverse: reverseOrder.checked, equalWidth: sizing.currentIndex === 1
    })
    readonly property var planes: visible && !stale ? arranger.preview(options) : []
    readonly property bool valid: planes.length > 0
    readonly property int savedIndex: presets.findIndex(p => p.name === presetName.text.trim())

    function showFor(rows) {
        selection = arranger.begin(CPlay.slides, rows);
        stale = false;
        focusChoice.currentIndex = 0;
        columns.value = Math.max(1, Math.ceil(Math.sqrt(selection.names.length)));
        try {
            const saved = JSON.parse(PresentationSettings.layerArrangementPresets);
            presets = Array.isArray(saved) ? saved.filter(p => p && p.name && p.options) : [];
        } catch (error) {
            presets = [];
        }
        presetChoice.currentIndex = -1;
        presetName.clear();
        open();
    }

    function loadPreset(index) {
        const preset = presets[index];
        const o = preset.options;
        presetName.text = preset.name;
        layoutChoice.currentIndex = o.layout;
        centre.realValue = o.centre;
        span.realValue = o.span;
        gap.realValue = o.gap;
        elevation.realValue = o.elevation;
        distance.realValue = o.distance;
        columns.value = Math.min(columns.to, o.columns);
        focusChoice.currentIndex = Math.min(focusChoice.count - 1, o.focus);
        reverseOrder.checked = o.reverse;
        sizing.currentIndex = o.equalWidth ? 1 : 0;
    }

    function storePreset(remove: bool) {
        const name = presetName.text.trim();
        const updated = presets.filter(p => p.name !== name);
        if (!remove)
            updated.push({ name: name, options: options });
        presets = updated;
        PresentationSettings.layerArrangementPresets = JSON.stringify(updated);
        PresentationSettings.save();
        presetChoice.currentIndex = remove ? -1 : updated.length - 1;
        if (remove)
            presetName.clear();
    }

    function applyLayout() {
        if (!arranger.apply()) {
            stale = true;
            return;
        }
        const editor = hostWindow.layerEditor;
        editor.layerItem.refreshValues();
        editor.layerItem.updateRoi();
        if (editor.layerItem.layerIdx !== -1)
            editor.syncPlacementControls();
        hostWindow.displayOverlay.message(qsTr("Arranged %1 planes").arg(planes.length));
        accept();
    }

    component AngleBox: DecimalSpinBox {
        Layout.fillWidth: true
        suffix: "°"
        decimals: 1
        editable: true
        onRealValueModified: newValue => realValue = newValue
    }

    contentItem: ColumnLayout {
        spacing: 10
        RowLayout {
            Label { text: qsTr("Preset") }
            ComboBox {
                id: presetChoice
                Layout.fillWidth: true
                model: root.presets.map(p => p.name)
                displayText: currentIndex < 0 ? qsTr("Load preset…") : currentText
                enabled: count > 0
                onActivated: index => root.loadPreset(index)
            }
            TextField {
                id: presetName
                Layout.fillWidth: true
                placeholderText: qsTr("Preset name")
                maximumLength: 80
            }
            Button {
                text: root.savedIndex < 0 ? qsTr("Save preset") : qsTr("Update preset")
                enabled: root.valid && presetName.text.trim() !== ""
                onClicked: root.storePreset(false)
            }
            Button {
                text: qsTr("Delete")
                enabled: root.savedIndex >= 0
                onClicked: root.storePreset(true)
            }
        }

        RowLayout {
            Layout.fillHeight: true
            spacing: 16
            ScrollView {
                id: controls
                Layout.preferredWidth: 305
                Layout.fillHeight: true
                clip: true
                contentWidth: availableWidth
                ScrollBar.horizontal.policy: ScrollBar.AlwaysOff

                GridLayout {
                    width: controls.availableWidth - 14
                    columns: 2
                    rowSpacing: 8
                    columnSpacing: 10

                    Label { text: qsTr("Layout") }
                    ComboBox {
                        id: layoutChoice
                        Layout.fillWidth: true
                        model: [qsTr("Horizontal arc"), qsTr("Full circle"), qsTr("Grid"), qsTr("Focus")]
                    }
                    Label { visible: columns.visible; text: qsTr("Columns") }
                    SpinBox {
                        id: columns
                        visible: layoutChoice.currentIndex === 2
                        Layout.fillWidth: true
                        editable: true
                        from: 1
                        to: Math.max(1, root.selection.names.length)
                    }
                    Label { visible: focusChoice.visible; text: qsTr("Focus layer") }
                    ComboBox {
                        id: focusChoice
                        Layout.fillWidth: true
                        visible: layoutChoice.currentIndex === 3
                        model: root.selection.names
                    }
                    Label { text: qsTr("Sizing") }
                    ComboBox {
                        id: sizing
                        Layout.fillWidth: true
                        model: [qsTr("Equal height"), qsTr("Equal width")]
                    }
                    Label { text: layoutChoice.currentIndex === 1 ? qsTr("First azimuth") : qsTr("Centre azimuth") }
                    AngleBox {
                        id: centre
                        realFrom: -180
                        realTo: 180
                        realValue: ((GridSettings.plane_Azimuth_Degrees % 360 + 540) % 360) - 180
                    }
                    Label { visible: span.visible; text: qsTr("Span") }
                    AngleBox {
                        id: span
                        visible: layoutChoice.currentIndex !== 1
                        realFrom: 1
                        realTo: 360
                        realValue: 120
                    }
                    Label { text: qsTr("Minimum gap") }
                    AngleBox {
                        id: gap
                        realTo: 90
                        realValue: 3
                        realStepSize: 0.5
                    }
                    Label { text: qsTr("Elevation") }
                    AngleBox {
                        id: elevation
                        realFrom: -89
                        realTo: 89
                        realValue: Math.max(-89, Math.min(89, GridSettings.plane_Elevation_Degrees))
                    }
                    Label { text: qsTr("Distance") }
                    DecimalSpinBox {
                        id: distance
                        Layout.fillWidth: true
                        realFrom: 1
                        realTo: 100000
                        suffix: " cm"
                        editable: true
                        realStepSize: 10
                        realValue: Math.max(1, Math.min(100000, GridSettings.plane_Distance_CM))
                        onRealValueModified: newValue => realValue = newValue
                    }
                    CheckBox {
                        id: reverseOrder
                        Layout.columnSpan: 2
                        text: qsTr("Reverse layer order")
                    }
                    Label {
                        Layout.columnSpan: 2
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        opacity: 0.8
                        text: layoutChoice.currentIndex === 3
                            ? qsTr("The focus layer is centred and sized at 175%.")
                            : qsTr("Sizes follow the source aspect ratio. Layer stacking order stays the same.")
                    }
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                RowLayout {
                    Label {
                        Layout.fillWidth: true
                        text: qsTr("Live preview · %1 planes").arg(root.selection.names.length)
                        font.bold: true
                    }
                    ComboBox {
                        id: projection
                        model: [qsTr("Panorama"), qsTr("Dome")]
                    }
                }
                ArrangementPreview {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Layout.preferredHeight: 230
                    planes: root.planes
                    options: root.options
                    dome: projection.currentIndex === 1
                }
                ListView {
                    id: planeList
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Layout.preferredHeight: 125
                    clip: true
                    model: root.planes
                    ScrollBar.vertical: ScrollBar {}
                    delegate: RowLayout {
                        id: entry
                        required property int index
                        required property var modelData
                        width: planeList.width - 16
                        height: 28
                        Label {
                            Layout.preferredWidth: 24
                            text: entry.index + 1
                            font.bold: true
                        }
                        Label {
                            Layout.fillWidth: true
                            elide: Text.ElideRight
                            textFormat: Text.PlainText
                            text: root.selection.names[entry.index]
                        }
                        Label {
                            text: qsTr("%1° az   %2° el    %3 × %4 cm")
                                .arg(entry.modelData.azimuth.toFixed(1)).arg(entry.modelData.elevation.toFixed(1))
                                .arg(entry.modelData.width.toFixed(1)).arg(entry.modelData.height.toFixed(1))
                        }
                    }
                }
            }
        }
        Label {
            Layout.fillWidth: true
            color: root.valid ? Kirigami.Theme.textColor : Kirigami.Theme.negativeTextColor
            wrapMode: Text.Wrap
            text: {
                if (root.stale)
                    return qsTr("The selection changed. Close this dialog and select the layers again.");
                const info = [];
                if (root.selection.names.length < 2)
                    info.push(qsTr("Ctrl-click or Shift-click two or more visual layers, or select a Duplicate Mode layer."));
                else if (!root.valid)
                    info.push(qsTr("The planes do not fit. Reduce the gap or elevation, or increase the span."));
                if (root.selection.skipped)
                    info.push(qsTr("Skipped %1 locked, referenced or unsupported rows.").arg(root.selection.skipped));
                if (root.selection.estimated)
                    info.push(qsTr("Estimated %1 aspect ratios until media loads.").arg(root.selection.estimated));
                if (root.selection.converted)
                    info.push(qsTr("Apply switches %1 items to flat Plane mapping.").arg(root.selection.converted));
                if (root.valid)
                    info.push(qsTr("Apply resets roll and offsets. Undo restores the previous placements."));
                return info.join(" ");
            }
        }
        RowLayout {
            Item { Layout.fillWidth: true }
            Button { text: qsTr("Cancel"); onClicked: root.reject() }
            Button {
                text: qsTr("Apply")
                enabled: root.valid
                highlighted: true
                onClicked: root.applyLayout()
            }
        }
    }
}
