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
    dim: !inView
    closePolicy: Popup.CloseOnEscape
    width: inView ? parent.width : Math.min(890, parent.width - 24)
    height: inView ? parent.height : Math.min(610, parent.height - 24)
    readonly property bool canPreview: hostWindow.mainViewMode > 0 && selection.names.length >= 2
    readonly property bool inView: visible && canPreview && projection.currentIndex === 2
    readonly property LayerArranger preview: inView && valid ? arranger : null
    // The layer list is on the side opposite the playlist.
    readonly property bool dockLeft: PlaylistSettings.position !== "left"
    readonly property real panelWidth: inView ? Math.min(380, width) : width
    header: null
    padding: 12
    leftPadding: 12 + (dockLeft ? 0 : width - panelWidth)
    rightPadding: 12 + (dockLeft ? width - panelWidth : 0)
    background: Item {
        Rectangle {
            x: root.dockLeft ? 0 : root.width - width
            width: root.panelWidth
            height: root.height
            color: Kirigami.Theme.backgroundColor
            border.color: Kirigami.Theme.disabledTextColor
        }
        // The modal surface intercepts camera gestures. Only the local pass
        // receives the offsets, even if the master view is being sent over NDI.
        MouseArea {
            id: navigation
            visible: root.inView
            x: root.dockLeft ? root.panelWidth : 0
            width: root.width - root.panelWidth
            height: root.height
            property point last
            cursorShape: root.hostWindow.mainViewMode === 2 ? Qt.ArrowCursor
                         : pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor
            onPressed: mouse => last = Qt.point(mouse.x, mouse.y)
            onPositionChanged: mouse => {
                if (!pressed || root.hostWindow.mainViewMode === 2)
                    return;
                const delta = arranger.cameraDelta;
                const direction = root.hostWindow.mainViewMode === 3 ? 1 : -1;
                arranger.cameraDelta = Qt.vector3d(delta.x + direction * (mouse.y - last.y) * 0.25,
                    delta.y + direction * (mouse.x - last.x) * 0.25, delta.z);
                last = Qt.point(mouse.x, mouse.y);
            }
            onWheel: wheel => {
                if (root.hostWindow.mainViewMode !== 1)
                    return;
                const delta = arranger.cameraDelta;
                const fov = root.hostWindow.layersRenderer.fieldOfView;
                const zoom = Math.max(5, Math.min(170, fov + delta.z - wheel.angleDelta.y / 24));
                arranger.cameraDelta = Qt.vector3d(delta.x, delta.y, zoom - fov);
            }
            onDoubleClicked: arranger.cameraDelta = Qt.vector3d(0, 0, 0)
        }
    }

    LayerArranger {
        id: arranger
        viewport: {
            if (!root.inView)
                return Qt.rect(0, 0, 0, 0);
            const view = root.hostWindow.layersRenderer;
            const area = view.parent.mapToItem(null, view.x, view.y, view.width, view.height);
            const left = Math.max(area.x, navigation.x);
            const right = Math.min(area.x + area.width, navigation.x + navigation.width);
            return Qt.rect(left, area.y, Math.max(0, right - left), area.height);
        }
    }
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
        arranger.cameraDelta = Qt.vector3d(0, 0, 0);
        projection.currentIndex = canPreview ? 2 : 0;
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
        spacing: 8
        RowLayout {
            Label { text: root.title; font.bold: true; Layout.fillWidth: true }
            ComboBox {
                id: projection
                model: root.canPreview ? [qsTr("Panorama"), qsTr("Dome"), qsTr("3D view")]
                                       : [qsTr("Panorama"), qsTr("Dome")]
            }
        }
        GridLayout {
            columns: root.inView ? 2 : 5
            Label { text: qsTr("Preset"); visible: !root.inView }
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

        GridLayout {
            columns: root.inView ? 1 : 2
            Layout.fillHeight: true
            columnSpacing: 16
            rowSpacing: 8
            ScrollView {
                id: controls
                Layout.preferredWidth: 305
                Layout.fillWidth: root.inView
                Layout.preferredHeight: 395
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
                Label {
                    Layout.fillWidth: true
                    text: root.inView ? qsTr("Master only · %1 planes").arg(root.selection.names.length)
                                      : qsTr("Live preview · %1 planes").arg(root.selection.names.length)
                    font.bold: true
                }
                ArrangementPreview {
                    visible: !root.inView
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
                Label {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    opacity: 0.8
                    visible: root.inView || root.hostWindow.mainViewMode === 0
                    text: !root.inView ? qsTr("Open Arrange Layers from a 3D view to preview the actual media.")
                        : root.hostWindow.mainViewMode === 2 ? qsTr("Loaded layers appear at full visibility.")
                        : qsTr("Loaded layers appear at full visibility. Drag to look around. Double-click to reset the preview camera.")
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
