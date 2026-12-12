/*
 * SPDX-FileCopyrightText:
 * 2021-2026 Erik Sunden <eriksunden85@gmail.com>
 * 2020 George Florea Bănuș <georgefb899@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Qt5Compat.GraphicalEffects

import org.kde.kirigami as Kirigami
import org.ctoolbox.cplay

ItemDelegate {
    id: root

    property string iconName: "edit-select-all-layers"
    property int iconWidth: 0
    property string rowNumber: (index + 1).toString()

    // Read by the master Front/Back buttons in Layers.qml through layersView.currentItem.
    readonly property int layerHierarchy: model.hierarchy
    readonly property bool layerIsReference: model.isReference
    // For nested delegates, whose index is their own.
    readonly property int layerRow: index
    readonly property var duplicateVisibilities: model.duplicateVisibilities
    readonly property var duplicateNames: model.duplicateNames

    // Drag state for visual feedback
    property bool dragging: false
    property real originalY: 0
    // While dragging: the pointer is over the slides list, where a release gives the layer
    // (or the marked layers, when this one is marked) to the slide under it, not a reorder.
    property bool overSlides: false

    // transient insertion indicator instance (created on drag start)
    property var insertionIndicator: null

    // Slide row under the pointer (at x, y in item) in the shown slides list, -1 if none.
    // -2 over the list but not on a row the layer can go to.
    function slideRowUnderPointer(item, x, y) {
        if (!slides.visible || slides.state === "hidden")
            return -1;
        const view = slides.slidesView;
        const p = item.mapToItem(view, x, y);
        if (p.x < 0 || p.y < 0 || p.x >= view.width || p.y >= view.height)
            return -1;
        const c = item.mapToItem(view.contentItem, x, y);
        const row = view.indexAt(c.x, c.y);
        // Edge auto-scroll, so any slide can be reached.
        const edge = 25;
        if (p.y < edge)
            view.contentY = Math.max(view.originY, view.contentY - 8);
        else if (p.y > view.height - edge)
            view.contentY = Math.min(view.originY + Math.max(0, view.contentHeight - view.height), view.contentY + 8);
        if (row < 0 || row === app.slides.selectedSlideIdx || app.slides.selectedSlideIdx < 0
                || !app.slides.selected.layersEnabled)
            return -2;
        return row;
    }
    function endSlideDrop() {
        overSlides = false;
        slides.layerDropTarget = -1;
    }

    function layersNumText() {
        const rowNumber = pad(root.rowNumber, layersView.count.toString().length) + ". ";
        return rowNumber;
    }
    function pad(number, length) {
        while (number.length < length)
            number = "0" + number;
        return number;
    }
    function subText() {
        return baseSubText();
    }
    function baseSubText() {
        if(model.type === "Audio")
            return model.type;
        else if(model.type === "Control")
            return model.type + " - " + model.filepath;
        else if(model.type === "TCP") {
            var commands = app.tcpControlManager.commands;
            var servers = app.tcpControlManager.servers;
            return model.type + " - " + app.tcpControlManager.commandDescription(model.filepath);
        }
        else if(model.type === "REST")
            return model.type + " - " + model.filepath;
        else if(model.type === "MultiVideo")
            return model.type + " - " + model.filepath.split(/[\\/]/).pop();
        else
            return model.type + model.page + " - " + model.stereoVideo + " " + model.gridToMapOn;
    }
    function statusToolTipText(status) {
        if (model.type === "TCP") {
            if (status === 2) return qsTr("TCP command accepted by transport; device execution is not acknowledged.");
            if (status === 1) return qsTr("TCP command is being dispatched.");
            if (status === 0) return qsTr("TCP command rejected: check the command and server connection.");
            return qsTr("TCP command has not been triggered.");
        }
        if (status === 2)
            return qsTr("Layer status: Loaded and visible.");
        if (status === 1)
            return qsTr("Layer status: Loaded but not visible.");
        if (status === 0)
            return qsTr("Layer status: Not Loaded.");
        return qsTr("Layer status: Not available.");
    }

    font.pointSize: 9
    highlighted: layersView.currentIndex === index
    implicitWidth: ListView.view.width
    padding: 0

    Menu {
        id: copyLayerMenu
        MenuItem { 
            action: actions.layerCopyAction
            visible: actions.layerCopyAction.enabled
        }
        MenuItem { 
            action: actions.layerPastePropertiesAction
            visible: actions.layerPastePropertiesAction.enabled
        }
    }

    background: Rectangle {
        anchors.fill: parent
        color: {
            if (highlighted) {
                return Qt.alpha(Kirigami.Theme.highlightColor, 0.6);
            }
            if (hovered) {
                return Qt.alpha(Kirigami.Theme.hoverColor, 0.4);
            }
            if (down) {
                return Qt.alpha(Kirigami.Theme.positiveBackgroundColor, 0.8);
            }
            if (model.isReference) {
                return Kirigami.Theme.alternateBackgroundColor;
            }
            return Kirigami.Theme.backgroundColor;
        }

        // Marks rows that reference a layer owned by an earlier slide.
        Rectangle {
            anchors.left: parent.left
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            width: 3
            color: Kirigami.Theme.linkColor
            visible: model.isReference
        }
    }
    contentItem: Rectangle {
        color: "transparent"
        implicitHeight: 50 + (volumeControl.visible ? volumeControl.height + 4 : 0)
                        + (duplicateSelector.visible ? duplicateSelector.height + 4 : 0)
        implicitWidth: root.width

        MouseArea {
            id: layerIC_MA
            implicitHeight: 50
            implicitWidth: parent.width
            acceptedButtons: Qt.RightButton
            onClicked: {
                copyLayerMenu.popup();
                if(app.slides.selected.layersEnabled){
                    app.slides.selected.layerToCopy = index;
                }
            }

            Kirigami.IconTitleSubtitle {
                id: its

                anchors.bottomMargin: 15
                anchors.fill: parent
                color: root.hovered || root.highlighted ? Kirigami.Theme.highlightedTextColor : Kirigami.Theme.textColor
                icon.color: color
                icon.name: iconName
                icon.width: iconWidth
                implicitHeight: 50
                selected: root.down
                subtitle: subText()
                opacity: model.isReference ? 0.85 : 1.0
                title: (layersView.currentIndex === index ? layersNumText() : layersNumText() + model.title)
            }
            TextInput {
                id: slideTitleField

                anchors.left: parent.left
                anchors.leftMargin: layersView.count  > 9 ? 19 : 12
                anchors.top: parent.top
                anchors.topMargin: 3
                color: Kirigami.Theme.textColor
                font.pointSize: 9
                maximumLength: 30
                text: model.title
                visible: layersView.currentIndex === index

                onAccepted: {
                    layerView.layerItem.layerTitle = slideTitleField.text;
                }
            }
            Button  {
                flat: true
                visible: app.slides.selected.layersCanBeLocked && !model.isReference
                hoverEnabled: true
                anchors.right: layerVisibilityToggle.left
                anchors.rightMargin: 4
                anchors.verticalCenter: layerVisibilityToggle.verticalCenter
                padding: 0
                implicitWidth: 18
                implicitHeight: 18
                icon.name: model.locked ? "object-locked" : "object-unlocked"
                icon.color: model.locked ? "darkred" : "gray"
                icon.width: 14
                icon.height: 14

                onClicked: {
                    if(app.slides.selected.layersEnabled){
                        if(model.locked) {
                            app.slides.selected.unlockLayer(index);
                        }
                        else {
                            app.slides.selected.lockLayer(index)
                        }
                    }
                    if(layersView.currentIndex === index) {
                        layersView.currentIndex = -1;
                    }
                    layersView.currentIndex = index;
                    app.slides.updateSelectedSlide();
                }

                ToolTip {
                    text: model.locked ? qsTr("Layer is protected from deletion. Click to allow deletion.") : qsTr("Layer can be deleted. Click to protect it from deletion.")
                }
            }
            Label {
                // Master slide only: toggles whether the layer is rendered behind or above all slides.
                visible: app.slides.selectedSlideIdx === -1 && !model.isReference
                anchors.top: parent.top
                anchors.right: parent.right
                anchors.topMargin: 2
                anchors.rightMargin: 16
                font.pointSize: 7
                color: model.hierarchy === 1 ? Kirigami.Theme.textColor : Kirigami.Theme.disabledTextColor
                opacity: hierarchyMarkMA.containsMouse ? 1.0 : 0.7
                text: model.hierarchy === 1 ? qsTr("Front") : qsTr("Back")

                MouseArea {
                    id: hierarchyMarkMA
                    anchors.fill: parent
                    anchors.margins: -2
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor

                    onClicked: {
                        if (app.slides.selected.layersEnabled) {
                            app.slides.selected.setLayerHierarchy(index, model.hierarchy === 1 ? 0 : 1);
                        }
                    }
                }

                ToolTip.visible: hierarchyMarkMA.containsMouse
                ToolTip.text: model.hierarchy === 1
                              ? qsTr("Front: rendered above the layers of all slides (below the foreground image). Click to make it a back layer.")
                              : qsTr("Back: rendered behind the main video and the layers of all slides. Click to make it a front layer.")
            }
            Rectangle {
                anchors.top: parent.top
                anchors.right: parent.right
                anchors.topMargin: 5
                width: 10
                height: 10
                radius: 5
                visible: model.type !== "Control"
                color: (model.status === 2 ? "lime" : model.status === 1 ? "orange" : model.status === 0 ? "crimson" : "black")

                MouseArea {
                    id: layerStatusMA
                    anchors.fill: parent
                    hoverEnabled: true
                }

                ToolTip.visible: layerStatusMA.containsMouse
                ToolTip.text: statusToolTipText(model.status)
            }
            Kirigami.Icon {
                anchors.top: parent.top
                anchors.right: parent.right
                anchors.topMargin: 2
                width: 14
                height: 14
                source: "media-playback-start"
                visible: model.type === "Control"
                color: Kirigami.Theme.textColor
            }
            VisibilityToggle {
                id: layerVisibilityToggle

                anchors.bottom: parent.bottom
                anchors.right: its.right
                value: visibilitySlider.visible ? visibilitySlider.value : model.visibility
                canFadeIn: value < model.visibilityMaximum
                // Duplicates are faded one by one with the controls below the row instead.
                visible: model.type !== "Control" && model.type !== "REST" && model.type !== "TCP"
                         && root.duplicateVisibilities.length === 0

                onFadeInRequested: root.fadeLayer(true)
                onFadeOutRequested: root.fadeLayer(false)
                onToggleRequested: root.fadeLayer(model.visibility < model.visibilityMaximum)
            }
            // Animation target driving the layer fades of the selected layer.
            Item {
                id: visibilitySlider

                property real value: 0
                // Model refreshes must not write back while the selected layer changes.
                property bool syncingValue: false
                // Follows changes made elsewhere, e.g. fades driven by the media visibility.
                property int modelVisibility: model.visibility
                onModelVisibilityChanged: {
                    if (visible && Math.round(value) !== modelVisibility)
                        syncValue(modelVisibility);
                }
                function syncValue(newValue) {
                    syncingValue = true;
                    value = newValue;
                    syncingValue = false;
                }

                visible: layersView.currentIndex === index && model.type !== "Control" && model.type !== "REST" && model.type !== "TCP"

                onVisibleChanged: {
                    if (visible) {
                        visibilitySlider.syncValue(app.slides.selected.layerVisibility(index));
                    }
                }
                onValueChanged: {
                    if (!syncingValue && layerView.layerItem.layerIdx === index && !layersView.enabled) {
                        if (visibilitySlider.visible && (value.toFixed(0) !== layerView.layerItem.layerVisibility)) {
                            // A layer with entrance/exit effects scrubs through them instead of fading.
                            if (layerView.layerItem.layerVisibilityOfSubLayer
                                    || !app.slides.selected.scrubLayerAnimation(index, Math.round(value)))
                                layerView.layerItem.layerVisibility = value.toFixed(0);
                            app.slides.needsSync = true;
                        }
                    }
                }
                Component.onCompleted: {
                    visibilitySlider.syncValue(app.slides.selected.layerVisibility(index));
                }
            }
        }

        // Volume of the selected layer, so it can be set without opening the layer view.
        RowLayout {
            id: volumeControl

            readonly property bool active: layersView.currentIndex === index
                                           && layerView.layerItem.layerIdx === index
                                           && layerView.layerItem.layerHasAudio
                                           && !root.dragging

            function syncValue() {
                if (active && !compactVolumeSlider.pressed)
                    compactVolumeSlider.value = layerView.layerItem.layerVolume;
            }

            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: layerIC_MA.bottom
            anchors.leftMargin: 14
            anchors.rightMargin: 6
            height: 20
            spacing: 4
            visible: active

            onActiveChanged: syncValue()

            Kirigami.Icon {
                implicitWidth: 14
                implicitHeight: 14
                source: compactVolumeSlider.value > 0 ? "audio-volume-high" : "audio-volume-muted"
                color: its.color
            }
            Slider {
                id: compactVolumeSlider

                // Reads the visibility slider too, which also follows fades.
                readonly property int currentVolume: {
                    visibilitySlider.value;
                    return layerView.layerItem.layerCurrentVolume;
                }

                Layout.fillWidth: true
                implicitHeight: 18
                focusPolicy: Qt.NoFocus
                from: 0
                leftPadding: 0
                rightPadding: 0
                to: 100
                wheelEnabled: false
                ToolTip.text: qsTr("The layer's maximum volume. Fading the layer in stops at this level, and lower visibility lowers the volume in proportion.")
                ToolTip.visible: hovered

                onMoved: {
                    if (Math.round(value) !== layerView.layerItem.layerVolume)
                        layerView.layerItem.layerVolume = Math.round(value);
                }

                background: Rectangle {
                    color: Kirigami.Theme.alternateBackgroundColor

                    Rectangle {
                        color: Qt.alpha("#2563a8", 0.35)
                        height: parent.height
                        width: compactVolumeSlider.visualPosition * parent.width
                    }
                    Rectangle {
                        color: "#2563a8"
                        height: parent.height
                        width: compactVolumeSlider.currentVolume * 0.01 * parent.width
                    }
                }
                handle: Item {
                    visible: false
                }

                Label {
                    anchors.centerIn: parent
                    color: enabled ? "white" : "grey"
                    font.pointSize: 8
                    layer.enabled: true
                    text: compactVolumeSlider.currentVolume < Math.round(compactVolumeSlider.value)
                          ? qsTr("Max volume: %1\% (now %2\%)").arg(Math.round(compactVolumeSlider.value)).arg(compactVolumeSlider.currentVolume)
                          : qsTr("Max volume: %1\%").arg(Math.round(compactVolumeSlider.value))

                    layer.effect: DropShadow {
                        color: "#111"
                        radius: 5
                        samples: 17
                        spread: 0.3
                        verticalOffset: 1
                    }
                }
            }
        }

        // Duplicates of a layer in duplicate mode, each with its own fade control, which replace
        // the layer's (only the duplicates render). Their buttons pick which duplicate the layer
        // view and the 3D view edit.
        Flow {
            id: duplicateSelector

            readonly property bool active: root.duplicateVisibilities.length > 0 && !root.dragging
            readonly property bool rowSelected: layersView.currentIndex === index
                                                && layerView.layerItem.layerIdx === index

            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: volumeControl.visible ? volumeControl.bottom : layerIC_MA.bottom
            anchors.topMargin: volumeControl.visible ? 4 : 0
            anchors.leftMargin: 14
            anchors.rightMargin: 6
            spacing: 4
            visible: active

            Repeater {
                // A count, so the entries stay while the visibilities change during fades.
                model: duplicateSelector.active ? root.duplicateVisibilities.length : 0

                delegate: Row {
                    id: duplicateEntry

                    required property int index
                    // The layer's visibility times the duplicate's own.
                    readonly property int visibility: index < root.duplicateVisibilities.length
                                                      ? root.duplicateVisibilities[index] : 0
                    readonly property int sub: index + 1
                    readonly property string name: index < root.duplicateNames.length
                                                   ? root.duplicateNames[index] : sub

                    function fade(show) {
                        if (app.slides.selected.fadeDuplicate(root.layerRow, sub, show))
                            app.slides.needsSync = true;
                    }
                    function select() {
                        if (!duplicateSelector.rowSelected) {
                            layersView.currentIndex = root.layerRow;
                            layerView.layerItem.layerIdx = root.layerRow;
                        }
                        layerView.layerItem.layerSelectedSubLayer = sub;
                    }

                    spacing: 2

                    Button {
                        highlighted: duplicateSelector.rowSelected
                                     && layerView.layerItem.layerSelectedSubLayer === duplicateEntry.sub
                        focusPolicy: Qt.NoFocus
                        font.pointSize: 8
                        implicitHeight: 20
                        leftPadding: 6
                        rightPadding: 6
                        topPadding: 0
                        bottomPadding: 0
                        text: duplicateEntry.name
                        ToolTip.text: qsTr("Select duplicate %1 to move it in the 3D view or edit its grid parameters. It shows the Original's texture.").arg(duplicateEntry.name)
                        ToolTip.visible: hovered
                        ToolTip.delay: 500

                        onClicked: duplicateEntry.select()
                        onDoubleClicked: duplicateEntry.fade(duplicateEntry.visibility <= 0)
                    }
                    VisibilityToggle {
                        implicitHeight: 20
                        implicitWidth: 64
                        value: duplicateEntry.visibility

                        onFadeInRequested: duplicateEntry.fade(true)
                        onFadeOutRequested: duplicateEntry.fade(false)
                        onToggleRequested: duplicateEntry.fade(duplicateEntry.visibility <= 0)
                    }
                }
            }
        }

        // Drag handle area: small left-side handle to avoid blocking interactive controls.
        Rectangle {
            id: dragHandleRect
            anchors.left: parent.left
            anchors.top: parent.top
            height: 50
            width: 12
            color: "transparent"

            Row {
                anchors.left: parent.left
                anchors.bottom: parent.bottom

                Kirigami.Icon {
                    source: "drag-surface"
                    width: 12
                    height: 12
                    opacity: 0.6
                    visible: !root.dragging
                }

                // Reference indicator: the layer is owned by an earlier slide
                Kirigami.Icon {
                    source: "link"
                    width: 12
                    height: 12
                    color: Kirigami.Theme.linkColor
                    visible: model.isReference

                    MouseArea {
                        id: referenceIndicatorMA
                        anchors.fill: parent
                        hoverEnabled: true
                    }

                    ToolTip.visible: referenceIndicatorMA.containsMouse
                    ToolTip.text: qsTr("Reference to a layer of %1, kept visible in this slide by its slide visibility. Edits change the original layer; the position in this list and the animations are set per slide.").arg(model.referenceSource)
                }

                // Effects indicator: yellow entrance/exit, blue post process, purple both
                Kirigami.Icon {
                    id: effectsIndicatorIcon

                    // Bumped when the slide's effects change, so the bindings below re-evaluate.
                    property int revision: 0
                    readonly property bool hasEntranceExit: {
                        var _r = revision;
                        return app.slides.selected.layerHasEffects(index);
                    }
                    readonly property bool hasPostEffects: {
                        var _r = revision;
                        return app.slides.selected.layerHasPostEffects(index);
                    }

                    source: "rating"
                    width: 12
                    height: 12
                    color: hasEntranceExit && hasPostEffects ? "mediumpurple"
                         : hasEntranceExit ? "yellow" : "dodgerblue"
                    visible: hasEntranceExit || hasPostEffects

                    Connections {
                        target: app.slides.selected
                        function onTimelineChanged() { effectsIndicatorIcon.revision++; }
                        function onLayersModelChanged() { effectsIndicatorIcon.revision++; }
                        function onPostEffectsChanged() { effectsIndicatorIcon.revision++; }
                    }

                    MouseArea {
                        id: effectsIndicatorMA
                        anchors.fill: parent
                        hoverEnabled: true
                    }

                    ToolTip.visible: effectsIndicatorMA.containsMouse
                    ToolTip.text: hasEntranceExit && hasPostEffects
                        ? qsTr("The layer has entrance/exit effects and post process effects.")
                        : hasEntranceExit
                          ? qsTr("The layer has entrance/exit effects.")
                          : qsTr("The layer has post process effects.")
                }

                // NDI output indicator, shown when not in default state (NDI enabled)
                Kirigami.Icon {
                    id: ndiIndicatorIcon
                    source: "cloud-upload"
                    width: 12
                    height: 12
                    color: "lime"
                    visible: model.ndiOutput

                    MouseArea {
                        id: ndiIndicatorMA
                        anchors.fill: parent
                        hoverEnabled: true
                    }

                    ToolTip.visible: ndiIndicatorMA.containsMouse
                    ToolTip.text: model.ndiOutput && model.nodeStreamOutput
                        ? qsTr("The layer is streamed to the nodes as an NDI source on the master.")
                        : qsTr("NDI output is enabled for this layer on the master.")
                }

                // Node stream indicator, shown when the layer texture is streamed to the nodes
                Kirigami.Icon {
                    source: "network-wired"
                    width: 12
                    height: 12
                    color: "lime"
                    visible: model.nodeStreamOutput

                    MouseArea {
                        id: nodeStreamIndicatorMA
                        anchors.fill: parent
                        hoverEnabled: true
                    }

                    ToolTip.visible: nodeStreamIndicatorMA.containsMouse
                    ToolTip.text: qsTr("The layer texture is streamed from the master to the nodes.")
                }

                // Sync indicator, shown when not in default state (not synced to the nodes)
                Kirigami.Icon {
                    id: syncIndicatorIcon
                    source: model.existOnMasterOnly ? "network-disconnect" : "network-connect"
                    width: 12
                    height: 12
                    color: "orange"
                    visible: model.existOnMasterOnly

                    MouseArea {
                        id: syncIndicatorMA
                        anchors.fill: parent
                        hoverEnabled: true
                    }

                    ToolTip.visible: syncIndicatorMA.containsMouse
                    ToolTip.text: qsTr("Layer exists on the master only, it is not synced to the nodes.")
                }
            }

            // Template for transient insertion indicator (created at drag start)
            Component {
                id: insertionLineComp
                Rectangle {
                    color: Kirigami.Theme.highlightColor
                    height: 4
                    width: parent ? parent.width : layersView.width
                    radius: 2
                    opacity: 0.95
                    z: 10000
                }
            }

            MouseArea {
                id: dragHandleMA
                anchors.fill: parent
                hoverEnabled: true
                acceptedButtons: Qt.LeftButton
                drag.target: root
                drag.axis: Drag.YAxis
                cursorShape: !root.overSlides ? Qt.DragCopyCursor
                           : slides.layerDropTarget >= 0 ? Qt.DragMoveCursor : Qt.ForbiddenCursor

                // Keep the item inside the view content while dragging
                onPressed: {
                    root.dragging = true;
                    root.originalY = root.y;
                    root.z = 9999; // bring to front while dragging
                    root.opacity = 0.85;
                    // ensure current index follows selection while dragging
                    layersView.currentIndex = index;

                    // Constrain the drag to the visible content area
                    drag.minimumY = 0;
                    drag.maximumY = Math.max(0, layersView.contentHeight);

                    // create insertion indicator (shared transient visual between rows)
                    if (layersView && layersView.contentItem && !root.insertionIndicator) {
                        // create indicator initially at current center position
                        root.insertionIndicator = insertionLineComp.createObject(layersView.contentItem, { x: 0, y: root.y + root.height/2 - 2, width: layersView.width });
                    }
                }
                onPositionChanged: (mouse) => {
                    // Over the slides list: the slide under the pointer gets the layer on release.
                    const slideRow = root.dragging ? root.slideRowUnderPointer(dragHandleMA, mouse.x, mouse.y) : -1;
                    if (slideRow !== -1) {
                        root.overSlides = true;
                        slides.layerDropTarget = slideRow >= 0 ? slideRow : -1;
                        if (root.insertionIndicator)
                            root.insertionIndicator.visible = false;
                        return;
                    }
                    if (root.overSlides)
                        root.endSlideDrop();
                    if (root.insertionIndicator)
                        root.insertionIndicator.visible = true;

                    // Optional: auto-scroll the list when dragging near edges
                    var edgeThreshold = 20;
                    var localY = root.y;
                    if (localY < layersView.contentY + edgeThreshold && layersView.contentY > 0) {
                        layersView.contentY = Math.max(0, layersView.contentY - 8);
                    }
                    var bottomEdge = layersView.contentHeight - edgeThreshold - root.height;
                    if (localY > bottomEdge && (layersView.contentY < layersView.contentHeight - layersView.height)) {
                        layersView.contentY = Math.min(layersView.contentHeight - layersView.height, layersView.contentY + 8);
                    }

                    // update insertion indicator position to show where the item will land
                    if (root.insertionIndicator) {
                        // compute index based on delegate center
                        var centerY = root.y + root.height / 2;
                        var destIndex = Math.floor(centerY / root.height);
                        if (destIndex < 0) destIndex = 0;
                        if (destIndex > layersView.count - 1) destIndex = layersView.count - 1;

                        var halfIndicator = root.insertionIndicator.height / 2;
                        var indicatorY;

                        // When dragging down, show the indicator at the BOTTOM of the target item
                        // (i.e. after that item). When dragging up, show it at the TOP of the target item.
                        if (root.y > root.originalY) {
                            // place after destIndex
                            indicatorY = (destIndex + 1) * root.height - halfIndicator;
                        } else {
                            // place before destIndex
                            indicatorY = destIndex * root.height - halfIndicator;
                        }

                        // clamp indicator to content area
                        if (indicatorY < 0) indicatorY = 0;
                        var maxIndicatorY = layersView.contentHeight - root.insertionIndicator.height;
                        if (indicatorY > maxIndicatorY) indicatorY = maxIndicatorY;

                        root.insertionIndicator.y = indicatorY;
                        // ensure width follows view width (in case of resize while dragging)
                        root.insertionIndicator.width = layersView.width;
                    }
                }
                onCanceled: {
                    // cleanup transient indicator
                    if (root.insertionIndicator) {
                        root.insertionIndicator.destroy();
                        root.insertionIndicator = null;
                    }
                    root.dragging = false;
                    root.endSlideDrop();
                    root.z = 0;
                    root.opacity = 1.0;
                    // restore original position
                    root.y = root.originalY;
                }
                onReleased: {
                    root.dragging = false;
                    root.z = 0;
                    root.opacity = 1.0;

                    // Dropped on a slide in the slides list: the layer, or every marked layer
                    // when this one is marked, goes to that slide instead of moving in this list.
                    if (root.overSlides) {
                        const targetSlide = slides.layerDropTarget;
                        root.endSlideDrop();
                        if (root.insertionIndicator) {
                            root.insertionIndicator.destroy();
                            root.insertionIndicator = null;
                        }
                        root.y = root.originalY;
                        if (targetSlide >= 0) {
                            const rows = layersRoot.isMarked(index) ? layersRoot.markedIndices.slice() : [index];
                            layersRoot.moveLayersToSlide(rows, targetSlide);
                        }
                        return;
                    }

                    // Compute destination index based on the delegate center and drag direction.
                    var centerY = root.y + root.height / 2;
                    var destIndex = Math.floor(centerY / root.height);
                    if (destIndex < 0) destIndex = 0;
                    if (destIndex > layersView.count - 1) destIndex = layersView.count - 1;

                    // If dragged down, insert AFTER destIndex; if up, insert BEFORE destIndex.
                    var finalDest = (root.y > root.originalY) ? (destIndex) : destIndex;

                    // clamp finalDest to valid range (last valid index is count-1)
                    if (finalDest < 0) finalDest = 0;
                    if (finalDest > layersView.count - 1) finalDest = layersView.count - 1;

                    if(app.slides.selected.layersEnabled){
                        app.slides.selected.moveLayer(index, finalDest);
                        layersView.currentIndex = finalDest;
                    }

                    // remove transient indicator after move
                    if (root.insertionIndicator) {
                        root.insertionIndicator.destroy();
                        root.insertionIndicator = null;
                    }
                }
            }
        }
    }

    onHighlightedChanged: {
        if (highlighted) {
            visibilitySlider.syncValue(model.visibility);
        }
    }

    onClicked: {
        window.removeShortcutTarget = "layer";
        if (layersRoot.handleMarkClick(index))
            return;
        layersView.currentIndex = index;
        slideTitleField.text = model.title;
        layerView.layerItem.layerIdx = index;
        if(app.slides.selected.layersEnabled){
            app.slides.selected.layerToCopy = index;
        }
    }
    onDoubleClicked: {
        layerView.layerItem.layerIdx = index;
        if (model.type === "Control" || model.type === "REST" || model.type === "TCP")
            layerView.layerItem.start();
        else if (root.duplicateVisibilities.length === 0)
            fadeLayer(layerView.layerItem.layerVisibility < layerView.layerItem.layerVisibilityMaximum);
    }

    function fadeLayer(show) {
        if (layersView.currentIndex !== index) {
            layersView.currentIndex = index;
            slideTitleField.text = model.title;
        }
        layerView.layerItem.layerIdx = index;
        if (!show && layerView.layerItem.layerVisibility > 0 && !visibility_fade_out_animation.running) {
            // The layer's exit effects replace the plain fade when it has any.
            if (!playLayerAnimation(false))
                visibility_fade_out_animation.start();
        } else if (show && layerView.layerItem.layerVisibility < layerView.layerItem.layerVisibilityMaximum && !visibility_fade_in_animation.running) {
            if (!playLayerAnimation(true))
                visibility_fade_in_animation.start();
        }
    }

    // Plays the layer's entrance (show) or exit effects instead of fading it, when it has them.
    function playLayerAnimation(show) {
        if (layerView.layerItem.layerVisibilityOfSubLayer)
            return false;
        if (!app.slides.selected.playLayerAnimation(index, show))
            return false;
        app.slides.needsSync = true;
        return true;
    }

    PropertyAnimation {
        id: visibility_fade_out_animation

        duration: PlaybackSettings.fadeDuration
        property: "value"
        target: visibilitySlider
        to: 0

        onFinished: {
            layersView.enabled = true;
        }
        onStarted: {
            layersView.enabled = false;
        }
    }
    PropertyAnimation {
        id: visibility_fade_in_animation

        duration: PlaybackSettings.fadeDuration * ((layerView.layerItem.layerVisibilityMaximum - visibilitySlider.value) / 100)
        property: "value"
        target: visibilitySlider
        to: layerView.layerItem.layerVisibilityMaximum

        onFinished: {
            layersView.enabled = true;
        }
        onStarted: {
            layersView.enabled = false;
        }
    }
    Connections {
        function onLayerChanged() {
            if (visibilitySlider.value !== app.slides.selected.layerVisibility(index))
                visibilitySlider.syncValue(app.slides.selected.layerVisibility(index));
            volumeControl.syncValue();
        }
        function onLayerValueChanged() {
            if (visibilitySlider.value !== app.slides.selected.layerVisibility(index))
                visibilitySlider.syncValue(app.slides.selected.layerVisibility(index));
            volumeControl.syncValue();
        }

        target: layerView.layerItem
    }
    Connections {
        function onLayerAnimationFinished(layerIdx) {
            if (layerIdx === index)
                visibilitySlider.syncValue(app.slides.selected.layerVisibility(index));
        }
        // While the layer animates, the slider follows the animation instead of the opacity.
        function onLayerAnimationProgressChanged(layerIdx, progress) {
            if (layerIdx === index)
                visibilitySlider.syncValue(progress);
        }

        target: app.slides.selected
    }
}
