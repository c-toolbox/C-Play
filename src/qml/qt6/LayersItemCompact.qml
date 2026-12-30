/*
 * SPDX-FileCopyrightText:
 * 2021-2026 Erik Sunden <eriksunden85@gmail.com>
 * 2020 George Florea Bănuș <georgefb899@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Qt5Compat.GraphicalEffects

import org.kde.kirigami as Kirigami
import org.ctoolbox.cplay

ItemDelegate {
    id: root

    required property Layers panel
    required property int index
    required property var model

    readonly property LayerQtItem layerItem: panel.hostWindow.layerEditor.layerItem

    property string iconName: "edit-select-all-layers"
    property int iconWidth: 0
    property string rowNumber: String(root.index + 1)

    // Read by the master Front/Back buttons in Layers.qml through layersView.currentItem.
    readonly property int layerHierarchy: root.model.hierarchy
    readonly property bool layerIsReference: root.model.isReference
    // For nested delegates, whose index is their own.
    readonly property int layerRow: root.index
    readonly property var duplicateVisibilities: root.model.duplicateVisibilities
    readonly property var duplicateNames: root.model.duplicateNames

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
        if (!root.panel.hostWindow.slidesPanel.visible || root.panel.hostWindow.slidesPanel.state === "hidden")
            return -1;
        const view = root.panel.hostWindow.slidesPanel.slidesView;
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
        if (row < 0 || row === CPlay.slides.selectedSlideIdx || CPlay.slides.selectedSlideIdx < 0
                || !CPlay.slides.selected.layersEnabled)
            return -2;
        return row;
    }
    function endSlideDrop() {
        overSlides = false;
        root.panel.hostWindow.slidesPanel.layerDropTarget = -1;
    }

    function layersNumText() {
        const rowNumber = pad(root.rowNumber, root.panel.layersView.count.toString().length) + ". ";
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
        if(root.model.type === "Audio")
            return root.model.type;
        else if(root.model.type === "Control")
            return root.model.type + " - " + root.model.filepath;
        else if(root.model.type === "TCP") {
            let commands = CPlay.tcpControlManager.commands;
            let servers = CPlay.tcpControlManager.servers;
            return root.model.type + " - " + CPlay.tcpControlManager.commandDescription(root.model.filepath);
        }
        else if(root.model.type === "REST")
            return root.model.type + " - " + root.model.filepath;
        else if(root.model.type === "MultiVideo")
            return root.model.type + " - " + root.model.filepath.split(/[\\/]/).pop();
        else
            return root.model.type + root.model.page + " - " + root.model.stereoVideo + " " + root.model.gridToMapOn;
    }
    function statusToolTipText(status) {
        if (root.model.type === "TCP") {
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
    highlighted: root.panel.layersView.currentIndex === root.index
    implicitWidth: ListView.view.width
    padding: 0

    Menu {
        id: copyLayerMenu
        property var effectTargets: []
        onAboutToShow: {
            const rows = root.panel.isMarked(root.index) ? root.panel.markedIndices : [root.index];
            effectTargets = CPlay.slides.copiedEffects.title !== undefined
                ? CPlay.slides.effectPasteTargets(rows) : [];
        }
        MenuItem {
            text: qsTr("Replace Media Source…")
            visible: root.model.hasFileSource
            enabled: CPlay.slides.selected.layersEnabled
            onTriggered: root.panel.replaceMediaSource(root.index, root.panel.hostWindow)
        }
        MenuItem {
            text: qsTr("Arrange Layers…")
            enabled: CPlay.slides.selected.layersEnabled
            onTriggered: root.panel.arrangeRows(root.panel.isMarked(root.index) ? root.panel.markedIndices : [root.index])
        }
        MenuItem {
            text: qsTr("Copy Effects")
            enabled: CPlay.slides.selected.layersEnabled
                     && (effectsIndicatorIcon.hasEntranceExit || effectsIndicatorIcon.hasPostEffects)
                     && CPlay.slides.selected.layerSupportsAnimation(root.index)
            onTriggered: root.panel.copyEffects(root.index)
        }
        MenuItem {
            text: qsTr("Paste Effects…")
            enabled: CPlay.slides.selected.layersEnabled && copyLayerMenu.effectTargets.length > 0
            onTriggered: root.panel.pasteEffects(copyLayerMenu.effectTargets)
        }
        MenuItem { 
            action: root.panel.hostWindow.playerActions.layerCopyAction
            visible: root.panel.hostWindow.playerActions.layerCopyAction.enabled
        }
        MenuItem { 
            action: root.panel.hostWindow.playerActions.layerPastePropertiesAction
            visible: root.panel.hostWindow.playerActions.layerPastePropertiesAction.enabled
        }
    }

    background: Rectangle {
        anchors.fill: parent
        color: {
            if (root.highlighted) {
                return Qt.alpha(Kirigami.Theme.highlightColor, 0.6);
            }
            if (root.hovered) {
                return Qt.alpha(Kirigami.Theme.hoverColor, 0.4);
            }
            if (root.down) {
                return Qt.alpha(Kirigami.Theme.positiveBackgroundColor, 0.8);
            }
            if (root.model.isReference) {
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
            visible: root.model.isReference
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
                if(CPlay.slides.selected.layersEnabled){
                    CPlay.slides.selected.layerToCopy = root.index;
                }
            }

            Kirigami.IconTitleSubtitle {
                id: its

                anchors.bottomMargin: 15
                anchors.fill: parent
                color: root.hovered || root.highlighted ? Kirigami.Theme.highlightedTextColor : Kirigami.Theme.textColor
                icon.color: color
                icon.name: root.iconName
                icon.width: root.iconWidth
                implicitHeight: 50
                selected: root.down
                subtitle: root.subText()
                opacity: root.model.isReference ? 0.85 : 1.0
                title: (root.panel.layersView.currentIndex === root.index ? root.layersNumText() : root.layersNumText() + root.model.title)
            }
            TextInput {
                id: slideTitleField

                anchors.left: parent.left
                anchors.leftMargin: root.panel.layersView.count  > 9 ? 19 : 12
                anchors.top: parent.top
                anchors.topMargin: 3
                color: Kirigami.Theme.textColor
                font.pointSize: 9
                maximumLength: 30
                text: root.model.title
                visible: root.panel.layersView.currentIndex === root.index

                onAccepted: {
                    root.layerItem.layerTitle = slideTitleField.text;
                }
            }
            Button  {
                flat: true
                visible: CPlay.slides.selected.layersCanBeLocked && !root.model.isReference
                hoverEnabled: true
                anchors.right: layerVisibilityToggle.left
                anchors.rightMargin: 4
                anchors.verticalCenter: layerVisibilityToggle.verticalCenter
                padding: 0
                implicitWidth: 18
                implicitHeight: 18
                icon.name: root.model.locked ? "object-locked" : "object-unlocked"
                icon.color: root.model.locked ? "darkred" : "gray"
                icon.width: 14
                icon.height: 14

                onClicked: {
                    if(CPlay.slides.selected.layersEnabled){
                        if(root.model.locked) {
                            CPlay.slides.selected.unlockLayer(root.index);
                        }
                        else {
                            CPlay.slides.selected.lockLayer(root.index)
                        }
                    }
                    if(root.panel.layersView.currentIndex === root.index) {
                        root.panel.layersView.currentIndex = -1;
                    }
                    root.panel.layersView.currentIndex = root.index;
                    CPlay.slides.updateSelectedSlide();
                }

                ToolTip {
                    text: root.model.locked ? qsTr("Layer is protected from deletion. Click to allow deletion.") : qsTr("Layer can be deleted. Click to protect it from deletion.")
                }
            }
            Label {
                // Master slide only: toggles whether the layer is rendered behind or above all slides.
                visible: CPlay.slides.selectedSlideIdx === -1 && !root.model.isReference
                anchors.top: parent.top
                anchors.right: parent.right
                anchors.topMargin: 2
                anchors.rightMargin: 16
                font.pointSize: 7
                color: root.model.hierarchy === 1 ? Kirigami.Theme.textColor : Kirigami.Theme.disabledTextColor
                opacity: hierarchyMarkMA.containsMouse ? 1.0 : 0.7
                text: root.model.hierarchy === 1 ? qsTr("Front") : qsTr("Back")

                MouseArea {
                    id: hierarchyMarkMA
                    anchors.fill: parent
                    anchors.margins: -2
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor

                    onClicked: {
                        if (CPlay.slides.selected.layersEnabled) {
                            CPlay.slides.selected.setLayerHierarchy(root.index, root.model.hierarchy === 1 ? 0 : 1);
                        }
                    }
                }

                ToolTip.visible: hierarchyMarkMA.containsMouse
                ToolTip.text: root.model.hierarchy === 1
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
                visible: root.model.type !== "Control"
                color: (root.model.status === 2 ? "lime" : root.model.status === 1 ? "orange" : root.model.status === 0 ? "crimson" : "black")

                MouseArea {
                    id: layerStatusMA
                    anchors.fill: parent
                    hoverEnabled: true
                }

                ToolTip.visible: layerStatusMA.containsMouse
                ToolTip.text: root.statusToolTipText(root.model.status)
            }
            Kirigami.Icon {
                anchors.top: parent.top
                anchors.right: parent.right
                anchors.topMargin: 2
                width: 14
                height: 14
                source: "media-playback-start"
                visible: root.model.type === "Control"
                color: Kirigami.Theme.textColor
            }
            VisibilityToggle {
                id: layerVisibilityToggle

                anchors.bottom: parent.bottom
                anchors.right: its.right
                value: visibilitySlider.visible ? visibilitySlider.value : visibilitySlider.modelVisibility
                canFadeIn: value < root.model.visibilityMaximum
                // Duplicates are faded one by one with the controls below the row instead.
                visible: root.model.type !== "Control" && root.model.type !== "REST" && root.model.type !== "TCP"
                         && root.duplicateVisibilities.length === 0

                onFadeInRequested: root.fadeLayer(true)
                onFadeOutRequested: root.fadeLayer(false)
                onToggleRequested: root.fadeLayer(root.model.visibility < root.model.visibilityMaximum)
            }
            // Animation target driving the layer fades of the selected layer.
            Item {
                id: visibilitySlider

                property real value: 0
                // Model refreshes must not write back while the selected layer changes.
                property bool syncingValue: false
                // Follows changes made elsewhere, e.g. fades driven by the media visibility.
                // The row can lose its roles while a slide is being removed.
                readonly property int modelVisibility: root.model.visibility ?? 0
                onModelVisibilityChanged: {
                    if (visible && Math.round(value) !== modelVisibility)
                        syncValue(modelVisibility);
                }
                function syncValue(newValue) {
                    syncingValue = true;
                    value = newValue;
                    syncingValue = false;
                }

                visible: root.panel.layersView.currentIndex === root.index && root.model.type !== "Control" && root.model.type !== "REST" && root.model.type !== "TCP"

                onVisibleChanged: {
                    if (visible) {
                        visibilitySlider.syncValue(CPlay.slides.selected.layerVisibility(root.index));
                    }
                }
                onValueChanged: {
                    if (!syncingValue && root.layerItem.layerIdx === root.index && !root.panel.layersView.enabled) {
                        if (visibilitySlider.visible && (value.toFixed(0) !== root.layerItem.layerVisibility)) {
                            // A layer with entrance/exit effects scrubs through them instead of fading.
                            if (root.layerItem.layerVisibilityOfSubLayer
                                    || !CPlay.slides.selected.scrubLayerAnimation(root.index, Math.round(value)))
                                root.layerItem.layerVisibility = value.toFixed(0);
                            CPlay.slides.needsSync = true;
                        }
                    }
                }
                Component.onCompleted: {
                    visibilitySlider.syncValue(CPlay.slides.selected.layerVisibility(root.index));
                }
            }
        }

        // Volume of the selected layer, so it can be set without opening the layer view.
        RowLayout {
            id: volumeControl

            readonly property bool active: root.panel.layersView.currentIndex === root.index
                                           && root.layerItem.layerIdx === root.index
                                           && root.layerItem.layerHasAudio
                                           && !root.dragging

            function syncValue() {
                if (active && !compactVolumeSlider.pressed)
                    compactVolumeSlider.value = root.layerItem.layerVolume;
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
                    void visibilitySlider.value;
                    return root.layerItem.layerCurrentVolume;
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
                    if (Math.round(value) !== root.layerItem.layerVolume)
                        root.layerItem.layerVolume = Math.round(value);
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
            readonly property bool rowSelected: root.panel.layersView.currentIndex === root.index
                                                && root.layerItem.layerIdx === root.index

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
                        if (CPlay.slides.selected.fadeDuplicate(root.layerRow, sub, show))
                            CPlay.slides.needsSync = true;
                    }
                    function select() {
                        if (!duplicateSelector.rowSelected) {
                            root.panel.layersView.currentIndex = root.layerRow;
                            root.layerItem.layerIdx = root.layerRow;
                        }
                        root.layerItem.layerSelectedSubLayer = sub;
                    }

                    spacing: 2

                    Button {
                        highlighted: duplicateSelector.rowSelected
                                     && root.layerItem.layerSelectedSubLayer === duplicateEntry.sub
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
                    visible: root.model.isReference

                    MouseArea {
                        id: referenceIndicatorMA
                        anchors.fill: parent
                        hoverEnabled: true
                    }

                    ToolTip.visible: referenceIndicatorMA.containsMouse
                    ToolTip.text: qsTr("Reference to a layer of %1, kept visible in this slide by its slide visibility. Edits change the original layer; the position in this list and the animations are set per slide.").arg(root.model.referenceSource)
                }

                // Effects indicator: yellow entrance/exit, blue post process, purple both
                Kirigami.Icon {
                    id: effectsIndicatorIcon

                    // Bumped when the slide's effects change, so the bindings below re-evaluate.
                    property int revision: 0
                    readonly property bool hasEntranceExit: {
                        var _r = revision;
                        return CPlay.slides.selected.layerHasEffects(root.index);
                    }
                    readonly property bool hasPostEffects: {
                        var _r = revision;
                        return CPlay.slides.selected.layerHasPostEffects(root.index);
                    }

                    source: "rating"
                    width: 12
                    height: 12
                    color: hasEntranceExit && hasPostEffects ? "mediumpurple"
                         : hasEntranceExit ? "yellow" : "dodgerblue"
                    visible: hasEntranceExit || hasPostEffects

                    Connections {
                        target: CPlay.slides.selected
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
                    visible: root.model.ndiOutput

                    MouseArea {
                        id: ndiIndicatorMA
                        anchors.fill: parent
                        hoverEnabled: true
                    }

                    ToolTip.visible: ndiIndicatorMA.containsMouse
                    ToolTip.text: root.model.ndiOutput && root.model.nodeStreamOutput
                        ? qsTr("The layer is streamed to the nodes as an NDI source on the master.")
                        : qsTr("NDI output is enabled for this layer on the master.")
                }

                // Node stream indicator, shown when the layer texture is streamed to the nodes
                Kirigami.Icon {
                    source: "network-wired"
                    width: 12
                    height: 12
                    color: "lime"
                    visible: root.model.nodeStreamOutput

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
                    source: root.model.existOnMasterOnly ? "network-disconnect" : "network-connect"
                    width: 12
                    height: 12
                    color: "orange"
                    visible: root.model.existOnMasterOnly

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
                    width: parent ? parent.width : root.panel.layersView.width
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
                           : root.panel.hostWindow.slidesPanel.layerDropTarget >= 0 ? Qt.DragMoveCursor : Qt.ForbiddenCursor

                // Keep the item inside the view content while dragging
                onPressed: {
                    root.dragging = true;
                    root.originalY = root.y;
                    root.z = 9999; // bring to front while dragging
                    root.opacity = 0.85;
                    // ensure current index follows selection while dragging
                    root.panel.layersView.currentIndex = root.index;

                    // Constrain the drag to the visible content area
                    drag.minimumY = 0;
                    drag.maximumY = Math.max(0, root.panel.layersView.contentHeight);

                    // create insertion indicator (shared transient visual between rows)
                    if (root.panel.layersView && root.panel.layersView.contentItem && !root.insertionIndicator) {
                        // create indicator initially at current center position
                        root.insertionIndicator = insertionLineComp.createObject(root.panel.layersView.contentItem, { x: 0, y: root.y + root.height/2 - 2, width: root.panel.layersView.width });
                    }
                }
                onPositionChanged: (mouse) => {
                    // Over the slides list: the slide under the pointer gets the layer on release.
                    const slideRow = root.dragging ? root.slideRowUnderPointer(dragHandleMA, mouse.x, mouse.y) : -1;
                    if (slideRow !== -1) {
                        root.overSlides = true;
                        root.panel.hostWindow.slidesPanel.layerDropTarget = slideRow >= 0 ? slideRow : -1;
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
                    if (localY < root.panel.layersView.contentY + edgeThreshold && root.panel.layersView.contentY > 0) {
                        root.panel.layersView.contentY = Math.max(0, root.panel.layersView.contentY - 8);
                    }
                    var bottomEdge = root.panel.layersView.contentHeight - edgeThreshold - root.height;
                    if (localY > bottomEdge && (root.panel.layersView.contentY < root.panel.layersView.contentHeight - root.panel.layersView.height)) {
                        root.panel.layersView.contentY = Math.min(root.panel.layersView.contentHeight - root.panel.layersView.height, root.panel.layersView.contentY + 8);
                    }

                    // update insertion indicator position to show where the item will land
                    if (root.insertionIndicator) {
                        // compute index based on delegate center
                        let centerY = root.y + root.height / 2;
                        let destIndex = Math.floor(centerY / root.height);
                        if (destIndex < 0) destIndex = 0;
                        if (destIndex > root.panel.layersView.count - 1) destIndex = root.panel.layersView.count - 1;

                        let halfIndicator = root.insertionIndicator.height / 2;
                        let indicatorY;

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
                        let maxIndicatorY = root.panel.layersView.contentHeight - root.insertionIndicator.height;
                        if (indicatorY > maxIndicatorY) indicatorY = maxIndicatorY;

                        root.insertionIndicator.y = indicatorY;
                        // ensure width follows view width (in case of resize while dragging)
                        root.insertionIndicator.width = root.panel.layersView.width;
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
                        const targetSlide = root.panel.hostWindow.slidesPanel.layerDropTarget;
                        root.endSlideDrop();
                        if (root.insertionIndicator) {
                            root.insertionIndicator.destroy();
                            root.insertionIndicator = null;
                        }
                        root.y = root.originalY;
                        if (targetSlide >= 0) {
                            const rows = root.panel.isMarked(root.index) ? root.panel.markedIndices.slice() : [root.index];
                            root.panel.moveLayersToSlide(rows, targetSlide);
                        }
                        return;
                    }

                    // Compute destination index based on the delegate center and drag direction.
                    var centerY = root.y + root.height / 2;
                    var destIndex = Math.floor(centerY / root.height);
                    if (destIndex < 0) destIndex = 0;
                    if (destIndex > root.panel.layersView.count - 1) destIndex = root.panel.layersView.count - 1;

                    // If dragged down, insert AFTER destIndex; if up, insert BEFORE destIndex.
                    var finalDest = (root.y > root.originalY) ? (destIndex) : destIndex;

                    // clamp finalDest to valid range (last valid index is count-1)
                    if (finalDest < 0) finalDest = 0;
                    if (finalDest > root.panel.layersView.count - 1) finalDest = root.panel.layersView.count - 1;

                    if(CPlay.slides.selected.layersEnabled){
                        if (finalDest !== root.index)
                            CPlay.slides.recordLayerOrder();
                        CPlay.slides.selected.moveLayer(root.index, finalDest);
                        root.panel.layersView.currentIndex = finalDest;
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
            visibilitySlider.syncValue(visibilitySlider.modelVisibility);
        }
    }

    onClicked: {
        root.panel.hostWindow.removeShortcutTarget = "layer";
        if (root.panel.handleMarkClick(root.index))
            return;
        root.panel.layersView.currentIndex = root.index;
        slideTitleField.text = root.model.title;
        root.layerItem.layerIdx = root.index;
        if(CPlay.slides.selected.layersEnabled){
            CPlay.slides.selected.layerToCopy = root.index;
        }
    }
    onDoubleClicked: {
        root.layerItem.layerIdx = root.index;
        if (root.model.type === "Control" || root.model.type === "REST" || root.model.type === "TCP")
            root.layerItem.start();
        else if (root.duplicateVisibilities.length === 0)
            fadeLayer(root.layerItem.layerVisibility < root.layerItem.layerVisibilityMaximum);
    }

    function fadeLayer(show) {
        if (root.panel.layersView.currentIndex !== root.index) {
            root.panel.layersView.currentIndex = root.index;
            slideTitleField.text = root.model.title;
        }
        root.layerItem.layerIdx = root.index;
        if (!show && root.layerItem.layerVisibility > 0 && !visibility_fade_out_animation.running) {
            // The layer's exit effects replace the plain fade when it has any.
            if (!playLayerAnimation(false))
                visibility_fade_out_animation.start();
        } else if (show && root.layerItem.layerVisibility < root.layerItem.layerVisibilityMaximum && !visibility_fade_in_animation.running) {
            if (!playLayerAnimation(true))
                visibility_fade_in_animation.start();
        }
    }

    // Plays the layer's entrance (show) or exit effects instead of fading it, when it has them.
    function playLayerAnimation(show) {
        if (root.layerItem.layerVisibilityOfSubLayer)
            return false;
        if (!CPlay.slides.selected.playLayerAnimation(root.index, show))
            return false;
        CPlay.slides.needsSync = true;
        return true;
    }

    PropertyAnimation {
        id: visibility_fade_out_animation

        duration: PlaybackSettings.fadeDuration
        property: "value"
        target: visibilitySlider
        to: 0

        onFinished: {
            root.panel.layersView.enabled = true;
        }
        onStarted: {
            root.panel.layersView.enabled = false;
        }
    }
    PropertyAnimation {
        id: visibility_fade_in_animation

        duration: PlaybackSettings.fadeDuration * ((root.layerItem.layerVisibilityMaximum - visibilitySlider.value) / 100)
        property: "value"
        target: visibilitySlider
        to: root.layerItem.layerVisibilityMaximum

        onFinished: {
            root.panel.layersView.enabled = true;
        }
        onStarted: {
            root.panel.layersView.enabled = false;
        }
    }
    Connections {
        function onLayerChanged() {
            if (visibilitySlider.value !== CPlay.slides.selected.layerVisibility(root.index))
                visibilitySlider.syncValue(CPlay.slides.selected.layerVisibility(root.index));
            volumeControl.syncValue();
        }
        function onLayerValueChanged() {
            if (visibilitySlider.value !== CPlay.slides.selected.layerVisibility(root.index))
                visibilitySlider.syncValue(CPlay.slides.selected.layerVisibility(root.index));
            volumeControl.syncValue();
        }

        target: root.layerItem
    }
    Connections {
        function onLayerAnimationFinished(layerIdx) {
            if (layerIdx === root.index)
                visibilitySlider.syncValue(CPlay.slides.selected.layerVisibility(root.index));
        }
        // While the layer animates, the slider follows the animation instead of the opacity.
        function onLayerAnimationProgressChanged(layerIdx, progress) {
            if (layerIdx === root.index)
                visibilitySlider.syncValue(progress);
        }

        target: CPlay.slides.selected
    }
}
