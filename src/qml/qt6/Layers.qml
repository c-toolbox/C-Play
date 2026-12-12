/*
 * SPDX-FileCopyrightText:
 * 2021-2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

import org.kde.kirigami as Kirigami
import org.ctoolbox.cplay

import "Components/PopupHelpers.js" as PopupHelpers
import "Components/WindowHelpers.js" as WindowHelpers

Rectangle {
    id: layersRoot

    property int bigFont: PlaylistSettings.bigFontFullscreen
    property alias layersScrollView: layersScrollView
    property alias layersView: layersView
    property string position: PlaylistSettings.position
    property int rowHeight: PlaylistSettings.rowHeight
    property alias scrollPositionTimer: scrollPositionTimer
    property var markedIndices: []
    // Row a Shift + click range starts from: the last row clicked without Shift.
    property int markAnchor: -1
    // Set while the move buttons reorder marked rows, so the marks follow the rows.
    property bool movingMarked: false
    // Rows captured when the remove is requested, removed once the remove timer fires.
    property var layersToRemove: []
    property bool busyIndicator: false
    property bool shouldBeVisible: true

    // Tips shown at the bottom of the layers list. The rotation order is shuffled once on
    // startup (this component is created once per app start); the user advances to the next
    // tip with a button or hides the tips for this session, and no more tips are shown after
    // all of them have been displayed until next launch.
    // Display names for the modifier+drag layer operations (values 0-7), matching the options in
    // the Presentation settings page and presentationsettings.kcfg.
    readonly property var dragLayerActionNames: [
        qsTr("Elevation & Azimuth"),
        qsTr("Elevation"),
        qsTr("Azimuth"),
        qsTr("Horizontal & Vertical Move"),
        qsTr("Horizontal Move"),
        qsTr("Vertical Move"),
        qsTr("Resize plane size"),
        qsTr("Move plane distance")
    ]

    function dragLayerActionName(action) {
        return (action >= 0 && action < dragLayerActionNames.length) ? dragLayerActionNames[action] : "";
    }

    // The first tip reflects the operations currently configured for Ctrl/Alt/Shift+left-drag in
    // the Presentation settings, so it always tells the user what each modifier key does. The
    // binding re-evaluates whenever any of those settings changes.
    readonly property var allTips: [
        qsTr("In the 3D view, hold a modifier key and left-drag to manipulate the selected layer (Ctrl = %1, Alt = %2, Shift = %3).")
            .arg(dragLayerActionName(PresentationSettings.ctrlDragLayerAction))
            .arg(dragLayerActionName(PresentationSettings.altDragLayerAction))
            .arg(dragLayerActionName(PresentationSettings.shiftDragLayerAction)),
        qsTr("Right-click or use Ctrl+C to copy a layer, and Ctrl+V to paste a copy."),
        qsTr("You can drag-and-drop files directly from the file explorer.")
    ]
    property var tipOrder: []
    property int tipIndex: 0
    // Set when all tips have been shown or the user hides the tips - no more tips until next launch.
    property bool tipsFinished: false
    // Whether the tips row is currently displayed. It stays hidden while the layers panel is
    // opened and only becomes true after a short delay, so the tips pop up instead of being
    // visible right away.
    property bool tipsVisible: false
    // True while any loading is in progress (either for the slides or this layers panel).
    property bool isBusy: slides.busyIndicator || busyIndicator

    // (Re)start the countdown that reveals the tips. Hides any currently shown tips and waits a
    // fresh 5 seconds before showing them again, so that loading always delays the tips by a full
    // interval from when it finishes.
    function armTipTimer() {
        if (tipsFinished || !PresentationSettings.showTipsAtStartup)
            return;
        tipShowTimer.stop();
        tipsVisible = false;
        tipShowTimer.start();
    }

    // Start the countdown when the layers panel is opened (only if not already loading - in that
    // case the onIsBusyChanged handler below arms it once the loading has finished).
    onShouldBeVisibleChanged: {
        if (shouldBeVisible && !isBusy)
            armTipTimer();
    }

    // Whenever loading starts, halt the showing of the tips and restart the trigger; whenever it
    // ends, start a fresh countdown so that the tips appear 5 seconds after things settle down.
    onIsBusyChanged: {
        if (isBusy) {
            tipShowTimer.stop();
            tipsVisible = false;
        } else if (shouldBeVisible && !tipsFinished && PresentationSettings.showTipsAtStartup) {
            armTipTimer();
        }
    }

    function showNextTip() {
        if (tipIndex + 1 >= allTips.length)
            tipsFinished = true;   // last tip has been shown - no more tips until next launch
        else
            tipIndex += 1;
    }

    function shuffleTips() {
        if(PresentationSettings.showTipsAtStartup === false)
            return;
        var order = [];
        for (var i = 0; i < allTips.length; ++i)
            order.push(i);
        // Fisher-Yates shuffle - new random rotation order on every startup
        for (var j = order.length - 1; j > 0; --j) {
            var k = Math.floor(Math.random() * (j + 1));
            var tmp = order[j];
            order[j] = order[k];
            order[k] = tmp;
        }
        tipOrder = order;
    }

    Component.onCompleted: shuffleTips()

    visible: shouldBeVisible && !window.hideUI
    color: Kirigami.Theme.backgroundColor
    height: mpv.height
    state: "hidden"
    width: {
        const w = Kirigami.Units.gridUnit * 13.25;
        return w;
    }
    x: position !== "left" ? parent.width : -width
    y: 0
    z: position === "left" ? 41 : 40

    states: [
        State {
            name: "hidden"

            PropertyChanges {
                target: layersRoot
                x: position === "left" ? parent.width : -width
            }
            PropertyChanges {
                target: layersRoot
                shouldBeVisible: false
            }
        },
        State {
            name: "visible-without-partner"

            PropertyChanges {
                target: layersRoot
                x: position === "left" ? parent.width - layersRoot.width : 0
            }
            PropertyChanges {
                target: layersRoot
                shouldBeVisible: true
            }
        },
        State {
            name: "visible-with-partner"

            PropertyChanges {
                target: layersRoot
                x: position === "left" ? parent.width - layersRoot.width : layersRoot.width
            }
            PropertyChanges {
                target: layersRoot
                shouldBeVisible: true
            }
        }
    ]
    transitions: [
        Transition {
            from: "visible-without-partner"
            to: "hidden"

            SequentialAnimation {
                NumberAnimation {
                    duration: 120
                    easing.type: Easing.InQuad
                    property: "x"
                    target: layersRoot
                }
                PropertyAction {
                    property: "shouldBeVisible"
                    target: layersRoot
                    value: false
                }
            }
        },
        Transition {
            from: "hidden"
            to: "visible-without-partner"

            SequentialAnimation {
                PropertyAction {
                    property: "shouldBeVisible"
                    target: layersRoot
                    value: true
                }
                NumberAnimation {
                    duration: 120
                    easing.type: Easing.OutQuad
                    property: "x"
                    target: layersRoot
                }
            }
        },
        Transition {
            from: "visible-with-partner"
            to: "hidden"

            SequentialAnimation {
                NumberAnimation {
                    duration: 120
                    easing.type: Easing.InQuad
                    property: "x"
                    target: layersRoot
                }
                PropertyAction {
                    property: "shouldBeVisible"
                    target: layersRoot
                    value: false
                }
            }
        },
        Transition {
            from: "hidden"
            to: "visible-with-partner"

            SequentialAnimation {
                PropertyAction {
                    property: "shouldBeVisible"
                    target: layersRoot
                    value: true
                }
                NumberAnimation {
                    duration: 120
                    easing.type: Easing.OutQuad
                    property: "x"
                    target: layersRoot
                }
            }
        },
        Transition {
            from: "visible-without-partner"
            to: "visible-with-partner"

            SequentialAnimation {
                NumberAnimation {
                    duration: 120
                    easing.type: Easing.OutQuad
                    property: "x"
                    target: layersRoot
                }
            }
        },
        Transition {
            from: "visible-with-partner"
            to: "visible-without-partner"

            SequentialAnimation {
                NumberAnimation {
                    duration: 120
                    easing.type: Easing.OutQuad
                    property: "x"
                    target: layersRoot
                }
            }
        }
    ]

    function clearAllLayers() {
        clearAllLayersTimer.start();
    }

    function removeLayer() {
        removeLayerTimer.start();
    }

    // Keyboard shortcut path (removeSelected action): removes the marked layer under the same
    // conditions as the remove button, and only while the layers panel is shown.
    // Returns false when nothing could be removed.
    function removeSelectedLayer() {
        if (!shouldBeVisible || isBusy || !layerDeleteButton.enabled)
            return false;
        if (window.rowsToRemove(markedIndices, layersView.currentIndex, layersView.count).length === 0)
            return false;
        layerDeleteButton.clicked();
        return true;
    }

    // Rows marked with Ctrl + left click (one row) or Shift + left click (a range); remove acts on
    // these when any are marked. Returns true when the click marked rows instead of selecting one.
    function handleMarkClick(idx) {
        const type = window.markClickType();
        if (type === "toggle") {
            markedIndices = window.toggleMarkedIndex(markedIndices, idx, layersView.currentIndex);
            markAnchor = idx;
            return true;
        }
        if (type === "range") {
            markedIndices = window.markedRange(markAnchor >= 0 ? markAnchor : layersView.currentIndex, idx);
            return true;
        }
        clearMarked();
        markAnchor = idx;
        return false;
    }
    function clearMarked() {
        markAnchor = -1;
        if (markedIndices.length > 0)
            markedIndices = [];
    }
    function isMarked(idx) {
        return markedIndices.indexOf(idx) >= 0;
    }

    // Gives the layers in rows of the selected slide to slide toSlide (dropped on it in the
    // slides list), each visible for as many slides as before. Layers shown from an earlier
    // slide stay with that slide. Each move is undone by the undoRemove shortcut.
    function moveLayersToSlide(rows, toSlide) {
        const from = app.slides.selectedSlideIdx;
        const tl = app.slides.timelineModel;
        if (!tl || from < 0 || toSlide < 0 || toSlide === from || !app.slides.selected.layersEnabled)
            return 0;
        const title = rows.length === 1 ? app.slides.selected.layerTitle(rows[0]) : "";
        // Bottom row first: the rows left still name the same layers, and the layers keep
        // their order in the other slide.
        const sorted = rows.slice().sort((a, b) => b - a);
        let moved = 0;
        for (let i = 0; i < sorted.length; ++i) {
            if (tl.moveToSlide(from, sorted[i], toSlide, true)) {
                window.recordRemoval("timeline");
                ++moved;
            }
        }
        if (moved > 0) {
            clearMarked();
            layersView.currentIndex = -1;
            if (tl.active)
                tl.rebuild();
        }
        if (moved === 0)
            osd.message(qsTr("Layers shown from an earlier slide stay with that slide"));
        else if (moved < rows.length)
            osd.message(qsTr("Moved %1 of %2 layers to slide %3 (layers shown from an earlier slide stay)").arg(moved).arg(rows.length).arg(toSlide + 1));
        else if (title !== "")
            osd.message(qsTr("Moved %1 to slide %2").arg(title).arg(toSlide + 1));
        else
            osd.message(qsTr("Moved %1 layers to slide %2").arg(moved).arg(toSlide + 1));
        return moved;
    }

    // Bumped when layer rows change, so the fade and hierarchy button states re-evaluate.
    property int rowsRevision: 0
    readonly property var targetRows: markedIndices.length > 0 ? markedIndices
                                    : layersView.currentIndex >= 0 ? [layersView.currentIndex] : []
    function canFadeRows(show) {
        const _r = rowsRevision;
        return targetRows.length > 0 && app.slides.selected.canFadeLayers(targetRows, show);
    }
    function fadeRowsTo(show) {
        if (markedIndices.length === 0 && layersView.currentItem) {
            layersView.currentItem.fadeLayer(show);
        } else if (app.slides.selected.fadeLayers(markedIndices, show)) {
            app.slides.needsSync = true;
        }
    }
    function hierarchyEditableRows() {
        const _r = rowsRevision;
        const model = app.slides.selected;
        return targetRows.filter(r => model.layerHierarchy(r) >= 0 && !model.isReference(r));
    }
    // The hierarchy shared by all target rows, -1 when they differ.
    function targetHierarchy() {
        const _r = rowsRevision;
        let shared = -1;
        for (const r of targetRows) {
            const h = app.slides.selected.layerHierarchy(r);
            if (h < 0)
                continue;
            if (shared >= 0 && h !== shared)
                return -1;
            shared = h;
        }
        return shared;
    }
    // Adds a layer for a web URL (a link or page dragged from a browser) at row insertAt, or
    // where new layers go when insertAt is -1. Returns the new row, or -1 when the layer comes
    // after a background check (onUrlLayerAdded) or not at all; the OSD says which.
    function addWebUrlLayer(url, insertAt) {
        var idx = app.slides.selected.addLayerForUrl(url, insertAt);
        if (idx === -2)
            osd.message(qsTr("Checking %1").arg(url));
        else if (idx < 0)
            osd.message(qsTr("No layer type for %1").arg(url));
        return idx;
    }
    function selectAddedUrlLayer(layerIdx) {
        clearMarked();
        layersView.currentIndex = layerIdx;
        layerView.layerItem.layerIdx = layerIdx;
        layersView.positionViewAtIndex(layerIdx, ListView.Contain);
        app.slides.updateSelectedSlide();
        osd.message(qsTr("Added layer %1").arg(app.slides.selected.layerTitle(layerIdx)));
    }
    // Web URLs dropped on the main video: layers on the selected slide, placed like layers
    // added from the Add layer dialog (on top when Presentation settings say so).
    function addDroppedWebUrls(urls) {
        if (!app.slides.selected.layersEnabled) {
            osd.message(qsTr("No layers can be added to this slide"));
            return;
        }
        var insertAt = PresentationSettings.addNewLayersToTop ? 0 : -1;
        var lastAdded = -1;
        var layerComing = false;
        for (var i in urls) {
            if (!app.slides.selected.isWebUrl(urls[i]))
                continue;
            var idx = addWebUrlLayer(urls[i], insertAt);
            if (idx >= 0) {
                lastAdded = idx;
                if (insertAt >= 0)
                    insertAt = idx + 1;
            }
            layerComing = layerComing || idx >= 0 || idx === -2;
        }
        // Show the list the new layer lands in (also while a page is still being checked).
        if (layerComing && layersRoot.state === "hidden")
            actions.toggleLayersAction.trigger();
        if (lastAdded >= 0)
            selectAddedUrlLayer(lastAdded);
    }

    // Layers for web URLs that needed a background check first.
    Connections {
        function onUrlLayerAdded(layerIdx) {
            selectAddedUrlLayer(layerIdx);
        }
        function onUrlLayerNotAdded(url, reason) {
            osd.message(qsTr("No layer for %1: %2").arg(url).arg(reason));
        }

        target: app.slides.selected
    }
    Connections {
        function onDataChanged() { layersRoot.rowsRevision++; }
        function onModelReset() { layersRoot.rowsRevision++; }
        function onLayerAnimationProgressChanged() { layersRoot.rowsRevision++; }
        function onLayerAnimationFinished() { layersRoot.rowsRevision++; }

        target: app.slides.selected
    }
    // Moves the marked layers (or else the selected one) one step up (dir -1) or down (dir 1).
    function moveMarked(dir) {
        const from = [];
        const to = [];
        const moved = window.moveMarkedRows(markedIndices, layersView.currentIndex, layersView.count, dir,
                                            r => { from.push(r); to.push(r + dir); });
        movingMarked = true;
        app.slides.selected.moveLayers(from, to);
        movingMarked = false;
        if (markedIndices.length > 0) {
            markedIndices = moved;
            markAnchor = -1;
        }
    }
    // Moves the marked layers to the top or bottom of the list, keeping their order.
    function moveMarkedToEnd(toTop) {
        const count = layersView.count;
        const rows = markedIndices.filter(r => r >= 0 && r < count).sort((a, b) => toTop ? b - a : a - b);
        // Each move shifts the rows still to be moved by one.
        const to = toTop ? 0 : count - 1;
        movingMarked = true;
        rows.forEach((r, i) => {
            app.slides.selected.moveLayer(toTop ? r + i : r - i, to);
            // Several long-distance moves batched into one view update hang the ListView.
            layersView.forceLayout();
        });
        movingMarked = false;
        markedIndices = rows.map((r, i) => toTop ? i : count - 1 - i);
        markAnchor = -1;
    }

    // Marks are plain row indices, so any change to the rows drops them.
    // Added or moved rows are scrolled into view so it is clear where they ended up.
    Connections {
        function onRowsInserted(parent, first, last) {
            clearMarked();
            if (!slides.busyIndicator)
                window.scrollToRowsLater(layersView, first, last);
        }
        function onRowsRemoved() { clearMarked(); }
        function onRowsMoved(parent, start, end, destination, row) {
            if (!movingMarked)
                clearMarked();
            const first = window.movedRowsTarget(start, end, row);
            if (!slides.busyIndicator)
                window.scrollToRowsLater(layersView, first, first + end - start);
        }
        function onModelReset() { clearMarked(); }

        target: layersView.model
    }

    Menu {
        id: pasteLayerMenu

        onOpened: PopupHelpers.handlePopupOpen()
        onClosed: PopupHelpers.handlePopupClose()

        MenuItem { 
            action: actions.layerPasteAction 
            visible: actions.layerPasteAction.enabled
        }
    }

    ColumnLayout {
        id: layersHeader
        enabled: !slides.busyIndicator && !busyIndicator

        spacing: 5

        ColumnLayout {
            id: slidesMenu

            spacing: 1

            RowLayout {
                Layout.preferredWidth: parent.width
                anchors.rightMargin: Kirigami.Units.largeSpacing
                spacing: 1

                Button {
                    icon.name: "document-open"
                    enabled: !layerView.visible

                    onClicked: {
                        slides.openPresentationButton.clicked();
                    }

                    ToolTip {
                        text: qsTr("Open presentation")
                    }
                }
                Button {
                    icon.color: app.slides.slidesNeedsSave ? "orange" : "lime"
                    icon.name: "system-save-session"

                    onClicked: {
                        slides.savePresentationButton.clicked();
                    }

                    ToolTip {
                        text: qsTr("Save presentation")
                    }
                }
                Button {
                    icon.name: "layer-top"
                    enabled: !layerView.visible

                    onClicked: {
                        if(app.slides.selected.layersEnabled){
                            if (markedIndices.length > 0)
                                moveMarkedToEnd(true);
                            else
                                app.slides.selected.moveLayerTop(layersView.currentIndex);
                        }
                    }

                    ToolTip {
                        text: markedIndices.length > 0 ? qsTr("Move the %1 marked layers to top").arg(markedIndices.length) : qsTr("Move selected layer to top")
                    }
                }
                Button {
                    icon.name: "layer-bottom"
                    enabled: !layerView.visible

                    onClicked: {
                        if(app.slides.selected.layersEnabled){
                            if (markedIndices.length > 0) {
                                moveMarkedToEnd(false);
                            } else {
                                app.slides.selected.moveLayerBottom(layersView.currentIndex);
                                layersView.currentIndex = layersView.count - 1;
                            }
                        }
                    }

                    ToolTip {
                        text: markedIndices.length > 0 ? qsTr("Move the %1 marked layers to bottom").arg(markedIndices.length) : qsTr("Move selected layer to bottom")
                    }
                }
                Button {
                    icon.color: "crimson"
                    icon.name: "trash-empty"
                    enabled: !layerView.visible

                    onClicked: {
                        clearLayersDialog.open();
                    }

                    ToolTip {
                        text: qsTr("Clear layers list")
                    }
                    Dialog {
                        id: clearLayersDialog
                        standardButtons: Dialog.Ok | Dialog.Cancel

                        onOpened: PopupHelpers.handlePopupOpen()
                        onClosed: PopupHelpers.handlePopupClose()

                        Label {
                            text: "Confirm clearing of all items in layers list."
                        }

                        onAccepted: {
                            busyIndicator = true;
                            app.slides.pauseLayerUpdate = true;
                            Qt.callLater(clearAllLayers);
                        }
                    }
                }
                Button {
                    id: configureGridParameters

                    checkable: true
                    checked: layerViewGridParams.visible
                    enabled: layerView.layerItem.layerTypeName !== "Audio"
                    focusPolicy: Qt.NoFocus
                    icon.name: "configure"

                    onClicked: {
                        WindowHelpers.toggleWindowFromButton(configureGridParameters, layerViewGridParams);
                    }

                    ToolTip {
                        text: qsTr("Configure Grid Parameters")
                    }
                }
                Button {
                    Layout.preferredWidth: configureGridParameters.implicitWidth * 0.625
                    enabled: layersRoot.canFadeRows(false)
                    icon.name: "go-previous"
                    leftPadding: 0
                    rightPadding: 0

                    onClicked: layersRoot.fadeRowsTo(false)

                    ToolTip {
                        text: markedIndices.length > 0 ? qsTr("Fade out the %1 marked layers").arg(markedIndices.length) : qsTr("Fade out selected layer")
                    }
                }
                Button {
                    Layout.preferredWidth: configureGridParameters.implicitWidth * 0.625
                    enabled: layersRoot.canFadeRows(true)
                    icon.name: "go-next"
                    leftPadding: 0
                    rightPadding: 0

                    onClicked: layersRoot.fadeRowsTo(true)

                    ToolTip {
                        text: markedIndices.length > 0 ? qsTr("Fade in the %1 marked layers").arg(markedIndices.length) : qsTr("Fade in selected layer")
                    }
                }
                Item {
                    // spacer item
                    Layout.fillWidth: true
                }
            }
            RowLayout {
                Layout.preferredWidth: parent.width
                anchors.rightMargin: Kirigami.Units.largeSpacing
                spacing: 1

                Button {
                    id: layerAddButton
                    icon.name: "layer-new"

                    onClicked: {
                        WindowHelpers.showWindow(layersAddNew);
                    }

                    ToolTip {
                        text: qsTr("Add layer below the slide's own layers")
                    }
                }
                Button {
                    id: layerDeleteButton
                    icon.name: "layer-delete"
                    enabled: !layerView.visible && (markedIndices.length > 0 || !app.slides.selected.isLocked(layersView.currentIndex) || !app.slides.selected.layersCanBeLocked)

                    onClicked: {
                        layersToRemove = window.rowsToRemove(markedIndices, layersView.currentIndex, layersView.count);
                        busyIndicator = true;
                        app.slides.pauseLayerUpdate = true;
                        Qt.callLater(removeLayer);
                    }

                    ToolTip {
                        text: markedIndices.length > 0
                              ? qsTr("Remove the %1 marked layers (locked layers are kept)").arg(markedIndices.length)
                              : app.slides.selected.isReference(layersView.currentIndex)
                              ? qsTr("Remove the selected reference: the original layer stops being visible from this slide on")
                              : qsTr("Remove selected layer")
                    }
                }
                Button {
                    id: layerRaiseButton
                    icon.name: "layer-raise"
                    enabled: !layerView.visible

                    onClicked: {
                        if(app.slides.selected.layersEnabled){
                            moveMarked(-1);
                        }
                    }

                    ToolTip {
                        text: markedIndices.length > 0 ? qsTr("Move the %1 marked layers upwards").arg(markedIndices.length) : qsTr("Move selected layer upwards")
                    }
                }
                Button {
                    icon.name: "layer-lower"
                    enabled: !layerView.visible

                    onClicked: {
                        if(app.slides.selected.layersEnabled){
                            moveMarked(1);
                        }
                    }

                    ToolTip {
                        text: markedIndices.length > 0 ? qsTr("Move the %1 marked layers downwards").arg(markedIndices.length) : qsTr("Move selected layer downwards")
                    }
                }
                Button {
                    id: layerEffectsButton

                    // Bumped when the slide's effects change, so the bindings below re-evaluate.
                    property int revision: 0
                    readonly property bool hasEntranceExit: {
                        var _r = revision;
                        return layersView.currentIndex >= 0
                               && app.slides.selected.layerHasEffects(layersView.currentIndex);
                    }
                    readonly property bool hasPostEffects: {
                        var _r = revision;
                        return layersView.currentIndex >= 0
                               && app.slides.selected.layerHasPostEffects(layersView.currentIndex);
                    }

                    enabled: {
                        var _r = revision;
                        return layersView.currentIndex >= 0
                               && app.slides.selected.layerSupportsAnimation(layersView.currentIndex);
                    }
                    // Yellow: entrance/exit, blue: post process, purple: both, crimson: none.
                    icon.color: hasEntranceExit && hasPostEffects ? "mediumpurple"
                              : hasEntranceExit ? "yellow"
                              : hasPostEffects ? "dodgerblue"
                              : "crimson"
                    icon.name: "rating"

                    onClicked: layerView.openEffectsPane()

                    Connections {
                        target: app.slides.selected
                        function onTimelineChanged() { layerEffectsButton.revision++; }
                        function onLayersModelChanged() { layerEffectsButton.revision++; }
                        function onPostEffectsChanged() { layerEffectsButton.revision++; }
                    }

                    ToolTip {
                        text: layerEffectsButton.enabled
                              ? qsTr("Effects of the selected layer (entrance, exit and post process)")
                              : qsTr("Effects are available for layers with an image")
                    }
                }
                Button {
                    id: layerInspectButton

                    // As wide as two and a half icon buttons
                    Layout.preferredWidth: layerAddButton.implicitWidth * 2.3 + parent.spacing * 2
                    checkable: true
                    checked: layerView.visible
                    icon.name: "document-edit-decrypt-verify"
                    leftPadding: 2
                    rightPadding: 2
                    spacing: 2
                    text: qsTr("Inspect")

                    onClicked: {
                        WindowHelpers.toggleWindowFromButton(layerInspectButton, layerView);
                    }

                    ToolTip {
                        text: qsTr("Inspect the selected layer")
                    }
                }
                Item {
                    // spacer item
                    Layout.fillWidth: true
                }
            }
        }
        Item {
            Layout.fillHeight: true
            // spacer item
            Layout.fillWidth: true
        }
        RowLayout {
            Layout.preferredWidth: layersRoot.width

            Rectangle {
                color: Kirigami.Theme.alternateBackgroundColor
                height: 1
                width: Kirigami.Units.gridUnit * 0.5
            }
            Switch {
                id: slideEnabledSwitch

                enabled: app.slides.selected.layersEnabled
                checked: !app.slides.selected.slideSkipped
                padding: 0
                scale: 0.8

                onToggled: {
                    app.slides.selected.slideSkipped = !checked;
                    checked = Qt.binding(() => !app.slides.selected.slideSkipped);
                    if (checked && app.slides.selectedSlideIdx === -1)
                        app.slides.checkMasterLayersRunBasedOnMediaVisibility(mpv.visibility);
                    app.slides.updateSelectedSlide();
                }

                ToolTip {
                    text: app.slides.selectedSlideIdx === -1
                          ? qsTr("Enable/disable the master slide. A disabled master slide is not rendered and all its layers get zero opacity.")
                          : qsTr("Enable/disable the slide. A disabled slide is skipped when going to the next or previous slide.")
                }
            }
            Label {
                id: layersTitle

                font.pointSize: 9
                font.italic: app.slides.selected.slideSkipped
                text: app.slides.selected.getLayersNameShort(25) + qsTr(" Layers")
                wrapMode: Text.Wrap
            }
            Rectangle {
                Layout.fillWidth: true
                color: Kirigami.Theme.alternateBackgroundColor
                height: 1
                width: Kirigami.Units.gridUnit + 10
            }
            ButtonGroup {
                id: masterHierarchyGroup
                exclusive: true
            }
            Repeater {
                // Master slide only: marks the selected layer as rendered behind (BACK)
                // or above (FRONT) the layers of all other slides.
                model: [
                    { label: qsTr("Front"), value: 1, tip: qsTr("Front: the selected master layer is rendered above the layers of all slides (below the foreground image)") },
                    { label: qsTr("Back"), value: 0, tip: qsTr("Back: the selected master layer is rendered behind the main video and the layers of all slides") }
                ]
                delegate: Button {
                    required property var modelData
                    readonly property int selectedHierarchy: layersRoot.targetHierarchy()

                    visible: app.slides.selectedSlideIdx === -1
                    enabled: app.slides.selected.layersEnabled && layersRoot.hierarchyEditableRows().length > 0
                    checkable: true
                    checked: selectedHierarchy === modelData.value
                    ButtonGroup.group: masterHierarchyGroup
                    font.pointSize: 8
                    text: modelData.label
                    leftPadding: 15
                    rightPadding: 15
                    Layout.preferredWidth: leftPadding + rightPadding + 4

                    Layout.preferredHeight: Kirigami.Units.gridUnit * 1.2

                    onClicked: {
                        for (const r of layersRoot.hierarchyEditableRows())
                            app.slides.selected.setLayerHierarchy(r, modelData.value);
                        checked = Qt.binding(() => selectedHierarchy === modelData.value);
                    }

                    ToolTip {
                        text: markedIndices.length > 0
                              ? qsTr("%1 (applies to the %2 marked layers, references are kept)").arg(modelData.tip).arg(markedIndices.length)
                              : modelData.tip
                    }
                }
            }
            Item {
                visible: app.slides.selectedSlideIdx === -1
                Layout.fillHeight: true
                Layout.preferredWidth: 3
            }
        }
        RowLayout {
            Layout.leftMargin: 5
            Layout.preferredWidth: layersRoot.width - 10
            spacing: 2

            ToolButton {
                Layout.preferredHeight: 25
                Layout.preferredWidth: 25
                enabled: app.slides.selected.layersEnabled && app.slides.selected.slideVolume > 0
                focusPolicy: Qt.NoFocus
                icon.name: "audio-volume-low"
                ToolTip.text: qsTr("Fade slide volume down to 0")
                ToolTip.visible: hovered

                onClicked: app.slides.selected.fadeSlideVolume(false)
            }
            VolumeSlider {
                Layout.fillWidth: true
                enabled: app.slides.selected.layersEnabled
                overlayLabel: qsTr("Slide volume")
                value: app.slides.selected.slideVolume
                ToolTip.text: qsTr("Scales the volume of all layers in this slide, together with the master volume when it controls layers.")
                ToolTip.visible: hovered

                onMoved: app.slides.selected.slideVolume = Math.round(value)
            }
            ToolButton {
                Layout.preferredHeight: 25
                Layout.preferredWidth: 25
                enabled: app.slides.selected.layersEnabled && app.slides.selected.slideVolume < 100
                focusPolicy: Qt.NoFocus
                icon.name: "audio-volume-high"
                ToolTip.text: qsTr("Fade slide volume up to previous highest level")
                ToolTip.visible: hovered

                onClicked: app.slides.selected.fadeSlideVolume(true)
            }
        }
    }

    WorkingIndicator {
        id: layerLoadingIndicator
        running: slides.busyIndicator || busyIndicator
        visible: slides.busyIndicator || busyIndicator
        Layout.preferredWidth: parent.width
        Layout.preferredHeight: parent.height
        anchors.fill: parent
        z: 30
    }

    RowLayout {
        id: moveLayerTip

        visible: tipsVisible && !tipsFinished && PresentationSettings.showTipsAtStartup
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.leftMargin: 5
        anchors.rightMargin: 5
        anchors.bottomMargin: 5
        spacing: 5

        Kirigami.Icon {
            id: moveLayerTipIcon

            source: "system-help"   // generic tip icon, since the tips rotate between topics
            color: Kirigami.Theme.disabledTextColor
            Layout.preferredWidth: Kirigami.Units.iconSizes.small
            Layout.preferredHeight: Kirigami.Units.iconSizes.small
            Layout.alignment: Qt.AlignTop

            ToolTip {
                text: qsTr("Tips")
            }
        }
        Label {
            id: moveLayerTipLabel

            color: Kirigami.Theme.disabledTextColor
            font.pointSize: 9
            wrapMode: Text.Wrap
            Layout.fillWidth: true
            text: qsTr("Tip: ") + allTips[tipOrder.length > 0 ? tipOrder[tipIndex] : tipIndex]
        }
        ToolButton {
            id: moveLayerTipNextButton

            focusPolicy: Qt.NoFocus
            icon.name: "arrow-right"
            icon.height: 16
            text: ""
            Layout.alignment: Qt.AlignTop
            ToolTip.text: qsTr("Show next tip")

            onClicked: showNextTip()
        }
        ToolButton {
            id: moveLayerTipHideButton

            focusPolicy: Qt.NoFocus
            icon.name: "window-close"
            icon.height: 16
            text: ""
            Layout.alignment: Qt.AlignTop
            ToolTip.text: qsTr("Hide tips")

            onClicked: tipsFinished = true;   // no more tips until next launch
        }
    }

    ScrollView {
        id: layersScrollView

        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
        anchors.fill: parent
        anchors.topMargin: layersHeader.height + 5
        anchors.bottomMargin: (moveLayerTip.visible ? moveLayerTip.height : 0) + 5
        clip: true
        z: 20

        ListView {
            id: layersView

            delegate: layersItemCompact
            model: app.slides.selected
            spacing: 1
            enabled: !slides.busyIndicator && !busyIndicator

            MouseArea {
                id: layers_MA
                anchors.bottom: layersView.bottom
                implicitHeight: Math.max(0, layersView.height - layersView.contentHeight)
                implicitWidth: parent.width
                propagateComposedEvents: true
                acceptedButtons: Qt.RightButton
                onClicked: (mouse)=> {
                    if(app.slides.copyIsAvailable()){
                        pasteLayerMenu.popup();
                    }
                    else {
                        mouse.accepted = false
                    }
                }
            }

            onCurrentIndexChanged: {
                if (layerView.layerItem.layerIdx !== layersView.currentIndex) {
                    layerView.layerItem.layerIdx = layersView.currentIndex;
                }
            }
            onModelChanged: layersRoot.clearMarked()
        }

        Connections {
            function onLayerChanged() {
                if (layerView.layerItem.layerIdx !== layersView.currentIndex) {
                    layersView.currentIndex = layerView.layerItem.layerIdx;
                }
            }
            function onLayerValueChanged() {
                if(app.slides.selected.layersEnabled){
                    app.slides.selected.updateLayer(layerView.layerItem.layerIdx);
                }
            }
            function onLayerNeedsSave() {
                if(app.slides.selected.layersEnabled){
                    app.slides.selected.setLayersNeedsSave(true);
                }
            }

            target: layerView.layerItem
        }
    }

    // Drop files anywhere on the layer list. The insertion line shows where the new
    // layers will land: between two rows, above the first or below the last.
    DropArea {
        id: dropAreaLayers

        property int insertRow: -1
        property int scrollDirection: 0

        // Row pitch of the list (collapsed delegate height + spacing). The selected row can be
        // taller while it shows its volume control, so its height is not used.
        function rowPitch() {
            return 50 + layersView.spacing;
        }
        function updateInsertRow(dragY) {
            var contentY = dropAreaLayers.mapToItem(layersView.contentItem, 0, dragY).y;
            var row = Math.round(contentY / rowPitch());
            insertRow = Math.max(0, Math.min(layersView.count, row));

            // Auto-scroll when hovering near the top or bottom edge, so a full
            // list can be scrolled to reach any insertion point.
            var edge = 25;
            if (dragY < edge)
                scrollDirection = -1;
            else if (dragY > height - edge)
                scrollDirection = 1;
            else
                scrollDirection = 0;
        }
        function resetDrag() {
            insertRow = -1;
            scrollDirection = 0;
        }

        anchors.fill: layersScrollView
        keys: ["text/uri-list"]
        z: 21

        onEntered: function(drag) {
            if (!app.slides.selected.layersEnabled) {
                drag.accepted = false;
                return;
            }
            updateInsertRow(drag.y);
        }
        onPositionChanged: function(drag) {
            updateInsertRow(drag.y);
        }
        onExited: resetDrag()

        onDropped: function(drop) {
            var insertAt = insertRow >= 0 ? insertRow : layersView.count;
            resetDrag();
            if(app.slides.selected.layersEnabled){
                // Pause the render thread's layer updates while the batch is
                // inserted, exactly like the clear/remove operations do. Without
                // this the render loop starts loading every layer as it appears,
                // competing with the GUI thread for the model and stalling the UI.
                busyIndicator = true;
                app.slides.pauseLayerUpdate = true;

                // Add every file first and only point the layer view at the
                // last one afterwards. Rebinding layerIdx per file made the
                // preview tear down and re-attach its layer (and repaint the
                // window) once per dropped file, which stalled the UI when a
                // handful of images came in at the same time.
                // New layers are appended, then moved to the insertion point
                // so that multiple files keep their dropped order.
                var lastAdded = -1;
                for(var i in drop.urls){
                    // Links and pages dragged from a web browser: the model picks the layer type
                    // and places the layer itself. A page may first be checked in the background
                    // (onUrlLayerAdded / onUrlLayerNotAdded below).
                    if (app.slides.selected.isWebUrl(drop.urls[i])) {
                        var urlIdx = addWebUrlLayer(drop.urls[i], insertAt);
                        if (urlIdx >= 0) {
                            lastAdded = urlIdx;
                            insertAt = urlIdx + 1;
                        }
                        continue;
                    }
                    var idx = app.slides.selected.addLayerBasedOnMime(drop.urls[i]);
                    if(idx >= 0) {
                        if (idx !== insertAt) {
                            app.slides.selected.moveLayer(idx, insertAt);
                            idx = insertAt;
                        }
                        lastAdded = idx;
                        insertAt++;
                    }
                }
                if(lastAdded >= 0) {
                    layerView.layerItem.layerIdx = lastAdded;
                    layersView.positionViewAtIndex(lastAdded, ListView.Contain);
                }

                app.slides.updateSelectedSlide();
                mpv.focus = true;
                addDroppedLayersTimer.start();
            }
        }

        Rectangle {
            id: dropInsertionLine

            visible: dropAreaLayers.containsDrag && dropAreaLayers.insertRow >= 0
            x: 0
            width: parent.width
            height: 4
            radius: 2
            color: Kirigami.Theme.highlightColor
            opacity: 0.95
            y: {
                if (dropAreaLayers.insertRow < 0)
                    return 0;
                // Keep a dependency on contentY so the line follows auto-scroll.
                var contentY = layersView.contentY;
                var lineY = dropAreaLayers.insertRow * dropAreaLayers.rowPitch() - layersView.spacing / 2;
                var localY = layersView.contentItem.mapToItem(dropAreaLayers, 0, lineY).y - height / 2;
                return Math.max(0, Math.min(dropAreaLayers.height - height, localY));
            }
        }

        Timer {
            interval: 30
            repeat: true
            running: dropAreaLayers.containsDrag && dropAreaLayers.scrollDirection !== 0

            onTriggered: {
                var maxY = Math.max(layersView.originY, layersView.originY + layersView.contentHeight - layersView.height);
                layersView.contentY = Math.max(layersView.originY, Math.min(maxY, layersView.contentY + dropAreaLayers.scrollDirection * 10));
                dropAreaLayers.updateInsertRow(dropAreaLayers.drag.y);
            }
        }
    }

    Component {
        id: layersItemCompact

        LayersItemCompact {
            highlighted: layersRoot.markedIndices.length > 0 ? layersRoot.isMarked(index) : layersView.currentIndex === index
        }
    }
    Timer {
        id: scrollPositionTimer

        interval: 50
        repeat: true
        running: true

        onTriggered: {
            scrollPositionTimer.stop();
        }
    }

    Timer {
        id: clearAllLayersTimer

        interval: 500
        repeat: false

        onTriggered: {
            if(app.slides.selected.layersEnabled){
                app.slides.selected.clearLayers();
            }
            app.slides.updateSelectedSlide();
            app.slides.pauseLayerUpdate = false;
            busyIndicator = false;
        }
    }
    Timer {
        id: addDroppedLayersTimer

        interval: 500
        repeat: false

        onTriggered: {
            app.slides.updateSelectedSlide();
            app.slides.pauseLayerUpdate = false;
            busyIndicator = false;
        }
    }
    Timer {
        id: removeLayerTimer

        interval: 500
        repeat: false

        onTriggered: {
            if(app.slides.selected.layersEnabled){
                if (app.slides.removeLayers(app.slides.selected, layersToRemove))
                    window.recordRemoval("slides");
            }
            layersToRemove = [];
            clearMarked();
            app.slides.updateSelectedSlide();
            app.slides.pauseLayerUpdate = false;
            busyIndicator = false;
        }
    }
    Timer {
        id: tipShowTimer

        interval: 5000
        repeat: false

        onTriggered: {
            if (isBusy) {
                // Still loading - keep waiting and restart the countdown from scratch.
                tipShowTimer.start();
            } else {
                tipsVisible = true;
            }
        }
    }
}
