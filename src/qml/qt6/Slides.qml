/*
 * SPDX-FileCopyrightText:
 * 2021-2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

import org.kde.kirigami as Kirigami
import org.ctoolbox.cplay

import "Components/WindowHelpers.js" as WindowHelpers

Rectangle {
    id: slidesRoot

    required property Main hostWindow

    property int bigFont: PlaylistSettings.bigFontFullscreen
    property string position: PlaylistSettings.position
    property int rowHeight: PlaylistSettings.rowHeight
    property alias scrollPositionTimer: scrollPositionTimer
    property alias slidesScrollView: slidesScrollView
    property alias slidesView: slidesViewItem
    property bool busyIndicator: false
    // Shared with Show rehearsal. These estimates never change the saved show.
    property int manualHoldSeconds: 5
    property int clickWaitSeconds: 0
    property bool shouldBeVisible: true
    // True while the initial startup presentation (if one is configured in the settings) is being
    // loaded, so onPresentationHasLoaded() can apply the "show at startup" visibility settings.
    property bool loadingStartupPresentation: false
    property string presentationToLoad: ""
    property var markedIndices: []
    // Slide row a layer dragged from the layers list would be given to on release, -1: none.
    property int layerDropTarget: -1
    // Row a Shift + click range starts from: the last row clicked without Shift.
    property int markAnchor: -1
    // Set while the move buttons reorder marked rows, so the marks follow the rows.
    property bool movingMarked: false
    // Rows captured when the removal is confirmed, removed once the remove timer fires.
    property var slidesToRemove: []
    property Button openPresentationButton: openPresentationButtonItem
    property Button savePresentationButton: savePresentationButtonItem

    visible: shouldBeVisible && !slidesRoot.hostWindow.hideUI
    color: Kirigami.Theme.backgroundColor
    height: slidesRoot.hostWindow.video.height
    state: "hidden"
    width: {
        const w = Kirigami.Units.gridUnit * 13.25;
        return w;
    }
    x: position === "left" ? parent.width : -width
    y: 0
    z: position === "left" ? 40 : 41

    states: [
        State {
            name: "hidden"

            PropertyChanges {
                slidesRoot.x: slidesRoot.position === "left" ? slidesRoot.parent.width : -slidesRoot.width
            }
            PropertyChanges {
                slidesRoot.shouldBeVisible: false
            }
        },
        State {
            name: "visible-without-partner"

            PropertyChanges {
                slidesRoot.x: slidesRoot.position === "left" ? slidesRoot.parent.width - slidesRoot.width : 0
            }
            PropertyChanges {
                slidesRoot.shouldBeVisible: true
            }
        },
        State {
            name: "visible-with-partner"

            PropertyChanges {
                slidesRoot.x: slidesRoot.position === "left" ? slidesRoot.parent.width - (slidesRoot.width * 2) : 0
            }
            PropertyChanges {
                slidesRoot.shouldBeVisible: true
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
                    target: slidesRoot
                }
                PropertyAction {
                    property: "shouldBeVisible"
                    target: slidesRoot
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
                    target: slidesRoot
                    value: true
                }
                NumberAnimation {
                    duration: 120
                    easing.type: Easing.OutQuad
                    property: "x"
                    target: slidesRoot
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
                    target: slidesRoot
                }
                PropertyAction {
                    property: "shouldBeVisible"
                    target: slidesRoot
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
                    target: slidesRoot
                    value: true
                }
                NumberAnimation {
                    duration: 120
                    easing.type: Easing.OutQuad
                    property: "x"
                    target: slidesRoot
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
                    target: slidesRoot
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
                    target: slidesRoot
                }
            }
        }
    ]
    
    function clearAndLoadPresentation() {
        clearAndLoadPresentationTimer.start();
    }

    function clearSlides() {
        clearSlidesTimer.start();
    }

    function removeSlide() {
        removeSlideTimer.start();
    }

    // Rows marked with Ctrl + left click (one row) or Shift + left click (a range); remove acts on
    // these when any are marked. Returns true when the click marked rows instead of selecting one.
    function handleMarkClick(idx) {
        const type = slidesRoot.hostWindow.markClickType();
        if (type === "toggle") {
            markedIndices = slidesRoot.hostWindow.toggleMarkedIndex(markedIndices, idx, slidesViewItem.currentIndex);
            markAnchor = idx;
            return true;
        }
        if (type === "range") {
            markedIndices = slidesRoot.hostWindow.markedRange(markAnchor >= 0 ? markAnchor : slidesViewItem.currentIndex, idx);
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
    // Moves the marked slides (or else the selected one) one step up (dir -1) or down (dir 1).
    function moveMarked(dir) {
        movingMarked = true;
        const moved = slidesRoot.hostWindow.moveMarkedRows(markedIndices, slidesViewItem.currentIndex, slidesViewItem.count, dir,
                                            r => dir < 0 ? CPlay.slides.moveSlideUp(r) : CPlay.slides.moveSlideDown(r));
        movingMarked = false;
        if (markedIndices.length > 0) {
            markedIndices = moved;
            markAnchor = -1;
        }
    }

    // Keyboard shortcut path (removeSelected action): opens the same confirmation dialog as
    // the remove button, and only while the slides panel is shown.
    // Returns false when nothing could be removed.
    function removeSelectedSlide() {
        if (!shouldBeVisible || busyIndicator || !removeSlideButton.enabled || removeSlideDialog.visible)
            return false;
        if (slidesRoot.hostWindow.rowsToRemove(markedIndices, slidesViewItem.currentIndex, slidesViewItem.count).length === 0)
            return false;
        removeSlideButton.clicked();
        return true;
    }

    // Marks are plain row indices, so any change to the rows drops them.
    // Added or moved rows are scrolled into view so it is clear where they ended up.
    Connections {
        function onRowsInserted(parent, first, last) {
            slidesRoot.clearMarked();
            if (!slidesRoot.busyIndicator)
                slidesRoot.hostWindow.scrollToRowsLater(slidesViewItem, first, last);
        }
        function onRowsRemoved() { slidesRoot.clearMarked(); }
        function onRowsMoved(parent, start, end, destination, row) {
            if (!slidesRoot.movingMarked)
                slidesRoot.clearMarked();
            const first = slidesRoot.hostWindow.movedRowsTarget(start, end, row);
            if (!slidesRoot.busyIndicator)
                slidesRoot.hostWindow.scrollToRowsLater(slidesViewItem, first, first + end - start);
        }
        function onModelReset() { slidesRoot.clearMarked(); }

        target: slidesViewItem.model
    }

    function offerStartFromSlide(index) {
        if (!busyIndicator && index >= 0)
            startDialog.openFor(index, manualHoldSeconds, clickWaitSeconds);
    }

    function editSlideTransition(index) {
        if (!busyIndicator && index >= 0)
            transitionDialog.openFor(CPlay.slides.slide(index));
    }

    SlideTransitionDialog {
        id: transitionDialog
    }

    StartPresentationDialog {
        id: startDialog
        parent: Overlay.overlay
        anchors.centerIn: parent
        deck: CPlay.slides
        video: slidesRoot.hostWindow.video
        controller: CPlay.player
        lighting: CPlay.hasClux ? CPlay.cluxClient : null
        onStartRequested: (index, hold, wait) => {
            resetPresentationTimer.stop();
            resetPresentationTimer.resetCount = 0;
            startAfterLoad.stop();
            slideFade.stop();
            slidesRoot.clearMarked();
            slidesRoot.manualHoldSeconds = hold;
            slidesRoot.clickWaitSeconds = wait;
            CPlay.slides.startFromSlide(index, hold * 1000, wait * 1000);
        }
    }

    // Ends a running plain slide fade at once, so Next and Previous can step on from it.
    // Returns false for the repeats of a held key: they wait for the fade to end by itself,
    // or holding the key would run through the whole presentation.
    function finishSlideFade() {
        if (!slideFade.running)
            return true;
        if (CPlay.keyIsRepeating())
            return false;
        slideFade.complete();
        return true;
    }

    // The list can discard both the live row and the next row while the presenter
    // edits another slide. Playback must outlive those delegates.
    NumberAnimation {
        id: slideFade
        target: CPlay.slides
        property: "triggeredSlideVisibility"

        onRunningChanged: {
            if (running) {
                CPlay.slides.pauseLayerUpdate = true;
            } else if (!slidesRoot.busyIndicator) {
                CPlay.slides.pauseLayerUpdate = false;
            }
        }
    }

    Connections {
        target: CPlay.slides

        function onTriggeredSlideChanged() {
            slideFade.stop();
            const deck = CPlay.slides;
            const live = deck.triggeredSlideIdx;
            const previous = deck.previousTriggeredIdx();
            const count = deck.numberOfSlides();
            // Start the outgoing animation before the incoming slide takes over.
            // For a plain crossfade the model fades the previous layers as the
            // incoming slide's visibility rises, including layers shared by slides.
            for (let i = 0; i < count; ++i) {
                if (i === live)
                    continue;
                const slide = deck.slide(i);
                if (slide.layersVisibility <= 0)
                    continue;
                if (i === previous && live >= 0) {
                    if (deck.slideHasTimelineKeyframes(i)) {
                        if (live < previous && slide.hasTimeline
                                && deck.slideFadeTime === PresentationSettings.fadeDurationToPreviousSlide)
                            deck.jumpToIntroStart(i);
                        else
                            deck.startTimelineOutro(i);
                    }
                } else if (deck.slideHasTimelineKeyframes(i)) {
                    deck.jumpToIntroStart(i);
                } else {
                    slide.layersVisibility = 0;
                }
            }

            if (live < 0 || live >= count)
                return;
            const incoming = deck.slide(live);
            const animated = deck.slideHasTimelineKeyframes(live);
            const visibility = incoming.layersVisibility;
            // Trigger the live slide again to fade it out. A slide that is gone back to while it
            // still fades out is shown again.
            const fadeOut = live === previous && visibility > 0;
            if (fadeOut) {
                deck.stopAllTimelines();
                if (animated && incoming.hasOutro()) {
                    deck.startTimelineOutro(live);
                    return;
                }
            } else if (animated) {
                deck.stopOutro(live);
                deck.startTimeline(live);
                return;
            }
            slideFade.from = visibility;
            slideFade.to = fadeOut ? 0 : 100;
            const transition = incoming.slideTransition;
            slideFade.duration = !fadeOut && transition.preset !== 1 ? transition.durationMs : deck.slideFadeTime;
            slideFade.start();
        }
    }

    function openFileDialog(dialog) {
        Qt.callLater(function() {
            dialog.open();
        });
    }

    // Opens presentationToLoad, after asking about unsaved changes in the open presentation.
    function openCPlayPresentation() {
        const path = presentationToLoad;
        slidesRoot.hostWindow.confirmUnsavedPresentation(function() {
            slidesRoot.presentationToLoad = path;
            slidesRoot.loadCPlayPresentation();
        });
    }

    function loadCPlayPresentation() {
        // Once the deck has been cleared, finish applying the staged presentation.
        if (loadPresentation.running) {
            slidesRoot.hostWindow.displayOverlay.message(qsTr("A presentation is already loading"));
            return;
        }
        busyIndicator = true;
        CPlay.slides.pauseLayerUpdate = true;
        slidesRoot.hostWindow.video.focus = true
        Qt.callLater(clearAndLoadPresentation);
    }

    function startNewPresentation() {
        CPlay.slides.pauseLayerUpdate = true;
        slidesRoot.busyIndicator = true;
        Qt.callLater(slidesRoot.clearSlides);
    }

    function savePresentationFile(path) {
        if (CPlay.slides.saveAsJSONFile(path)) {
            slidesRoot.hostWindow.displayOverlay.message(qsTr("Saved presentation %1").arg(CPlay.slides.slidesName));
            return true;
        }
        slidesRoot.hostWindow.displayOverlay.message(qsTr("Could not save presentation %1").arg(path));
        return false;
    }

    // Asks where to save. onSaved (or null) is called when the presentation has been saved.
    property var onPresentationSaved: null
    function savePresentationAs(onSaved) {
        onPresentationSaved = onSaved;
        saveCPlayPresentationDialog.currentFile = CPlay.slides.getSlidesPathAsURL();
        openFileDialog(saveCPlayPresentationDialog);
    }

    // Saves to the file of the presentation, or asks where to when it has none.
    // onSaved (or null) is called when the presentation has been saved.
    function savePresentation(onSaved) {
        if (!CPlay.slides.hasPresentationFile())
            savePresentationAs(onSaved);
        else if (savePresentationFile(CPlay.slides.getSlidesPath()) && onSaved)
            onSaved();
    }

    // Selects a slide that was just added, as clicking its row does.
    function selectAddedSlide(idx) {
        if (idx < 0)
            return;
        // The list applies an insert later, and would then move the selection set here.
        slidesViewItem.forceLayout();
        CPlay.slides.selectedSlideIdx = idx;
        CPlay.slides.slideToPaste = idx;
    }

    function duplicateSlide(idx) {
        selectAddedSlide(CPlay.slides.duplicateSlide(idx));
    }

    CPlayFileDialog {
        id: openCPlayPresentationDialog

        parentWindow: slidesRoot.Window.window
        fileMode: CPlayFileDialog.OpenFile
        currentFolder: LocationSettings.cPlayFileLocation !== "" ? CPlay.pathToUrl(LocationSettings.cPlayFileLocation) : CPlay.pathToUrl(LocationSettings.fileDialogLastLocation)
        nameFilters: ["C-Play Presentation (*.cplaypres)"]
        title: "Open C-Play Presentation"

        onAccepted: {
            slidesRoot.presentationToLoad = openCPlayPresentationDialog.selectedFile.toString();
            slidesRoot.openCPlayPresentation();
        }
        onRejected: slidesRoot.hostWindow.video.focus = true
    }
    CPlayFileDialog {
        id: saveCPlayPresentationDialog

        parentWindow: slidesRoot.Window.window
        fileMode: CPlayFileDialog.SaveFile
        currentFolder: LocationSettings.cPlayFileLocation !== "" ? CPlay.pathToUrl(LocationSettings.cPlayFileLocation) : CPlay.pathToUrl(LocationSettings.fileDialogLastLocation)
        nameFilters: ["C-Play Presentation (*.cplaypres)"]
        title: "Save C-Play Presentation"

        onAccepted: {
            const saved = slidesRoot.savePresentationFile(saveCPlayPresentationDialog.selectedFile.toString());
            slidesRoot.hostWindow.video.focus = true;
            if (saved && slidesRoot.onPresentationSaved)
                slidesRoot.onPresentationSaved();
        }
        onRejected: slidesRoot.hostWindow.video.focus = true
    }
    ColumnLayout {
        id: slidesHeader
        enabled: !slidesRoot.busyIndicator

        spacing: 5

        ColumnLayout {
            id: slidesMenu

            spacing: 1

            RowLayout {
                Layout.fillWidth: true
                Layout.rightMargin: Kirigami.Units.largeSpacing
                spacing: 1

                Button {
                    id: openPresentationButtonItem
                    icon.name: "document-open"
                    enabled: !slidesRoot.hostWindow.layerEditor.visible

                    onClicked: {
                        slidesRoot.openFileDialog(openCPlayPresentationDialog);
                    }

                    ToolTip {
                        text: qsTr("Open presentation")
                    }
                }
                Button {
                    icon.name: "document-replace"
                    enabled: !slidesRoot.hostWindow.layerEditor.visible

                    onClicked: {
                        if (CPlay.slides.slidesNeedsSave)
                            slidesRoot.hostWindow.confirmUnsavedPresentation(slidesRoot.startNewPresentation);
                        else
                            clearSlidesDialog.open();
                    }

                    ToolTip {
                        text: qsTr("New presentation")
                    }
                    Dialog {
                        id: clearSlidesDialog
                        standardButtons: Dialog.Ok | Dialog.Cancel

                        Label {
                            text: "Confirm clearing of all slides and start new presentation."
                        }

                        onAccepted: slidesRoot.startNewPresentation()
                    }
                }
                Button {
                    id: savePresentationButtonItem
                    icon.color: CPlay.slides.slidesNeedsSave ? "orange" : "lime"
                    icon.name: "system-save-session"

                    onClicked: slidesRoot.savePresentation(null)

                    TapHandler {
                        acceptedButtons: Qt.RightButton
                        onTapped: slidesRoot.savePresentationAs(null)
                    }
                    ToolTip {
                        text: qsTr("Save presentation (right click: save as a new file)")
                    }
                }
                Button {
                    id: preLoadLayersButton

                    checkable: true
                    checked: CPlay.slides.preLoadLayers
                    icon.color: CPlay.slides.preLoadLayers ? "lime" : "crimson"
                    icon.name: CPlay.slides.preLoadLayers ? "task-complete" : "address-book-new"

                    onClicked: {
                        CPlay.slides.preLoadLayers = preLoadLayersButton.checked;
                    }

                    ToolTip {
                        id: preLoadLayersTooltip

                        text: {
                            CPlay.slides.preLoadLayers ? qsTr("Preload Layers is ON") : qsTr("Preload Layers is OFF");
                        }
                    }
                }
                Button {
                    id: preShowCheckButton

                    checkable: true
                    checked: slidesRoot.hostWindow.preShowCheck.visible
                    icon.name: "checkbox"

                    onClicked: {
                        WindowHelpers.toggleWindowFromButton(preShowCheckButton, slidesRoot.hostWindow.preShowCheck);
                    }

                    ToolTip {
                        text: qsTr("Pre-show check: missing files, layers that are not loaded and node problems")
                    }
                }
                Button {
                    id: visibilityViewButton

                    checkable: true
                    checked: slidesRoot.hostWindow.slideVisibility.visible
                    icon.name: "table"

                    onClicked: {
                        WindowHelpers.toggleWindowFromButton(visibilityViewButton, slidesRoot.hostWindow.slideVisibility);
                    }

                    ToolTip {
                        text: qsTr("Slide Visibility Table View")
                    }
                }
                Button {
                    id: presentationTimelineButton

                    checkable: true
                    checked: slidesRoot.hostWindow.timelineView.visible
                    icon.name: "chronometer"

                    onClicked: {
                        WindowHelpers.toggleWindowFromButton(presentationTimelineButton, slidesRoot.hostWindow.timelineView);
                    }

                    ToolTip {
                        text: qsTr("Presentation timeline: all slides and layers over time")
                    }
                }
                Item {
                    // spacer item
                    Layout.fillWidth: true
                }
            }
            RowLayout {
                Layout.fillWidth: true
                Layout.rightMargin: Kirigami.Units.largeSpacing
                spacing: 1

                Button {
                    id: addSlideButton
                    icon.name: "list-add"

                    onClicked: {
                        slidesRoot.selectAddedSlide(CPlay.slides.addSlideAfter(CPlay.slides.selectedSlideIdx));
                    }

                    ToolTip {
                        text: slidesViewItem.currentIndex >= 0 ? qsTr("Add slide after the selected slide") : qsTr("Add slide to bottom of list")
                    }
                }
                Button {
                    id: removeSlideButton
                    icon.name: "list-remove"
                    enabled: !slidesRoot.hostWindow.layerEditor.visible && (slidesRoot.markedIndices.length > 0 || !CPlay.slides.selected.layersCanBeLocked)

                    onClicked: {
                        removeSlideDialog.open();
                    }

                    ToolTip {
                        text: slidesRoot.markedIndices.length > 0 ? qsTr("Remove the %1 marked slides").arg(slidesRoot.markedIndices.length) : qsTr("Remove selected slide")
                    }

                    Dialog {
                        id: removeSlideDialog
                        standardButtons: Dialog.Ok | Dialog.Cancel

                        Label {
                            readonly property string undoHint: slidesRoot.hostWindow.playerActions.undoRemoveAction.shortcut
                                                               ? " Undo with " + slidesRoot.hostWindow.playerActions.undoRemoveAction.shortcut + "."
                                                               : ""
                            text: slidesRoot.markedIndices.length > 0
                                  ? "Confirm removing of <b><font color='red'>" + slidesRoot.markedIndices.length + "</font></b> marked slides. Slides with locked layers are kept." + undoHint
                                  : "Confirm removing of slide named <b><font color='red'>" + CPlay.slides.selected.layersName + "</font></b>." + undoHint
                            textFormat: Text.RichText
                        }

                        onAccepted: {
                            slidesRoot.slidesToRemove = slidesRoot.hostWindow.rowsToRemove(slidesRoot.markedIndices, slidesViewItem.currentIndex, slidesViewItem.count);
                            slidesRoot.busyIndicator = true;
                            CPlay.slides.pauseLayerUpdate = true;
                            Qt.callLater(slidesRoot.removeSlide);
                        }
                    }
                }
                Button {
                    icon.name: "pan-up-symbolic"
                    enabled: !slidesRoot.hostWindow.layerEditor.visible

                    onClicked: {
                        slidesRoot.moveMarked(-1);
                    }

                    ToolTip {
                        text: slidesRoot.markedIndices.length > 0 ? qsTr("Move the %1 marked slides upwards").arg(slidesRoot.markedIndices.length) : qsTr("Move selected slide upwards")
                    }
                }
                Button {
                    icon.name: "pan-down-symbolic"
                    enabled: !slidesRoot.hostWindow.layerEditor.visible

                    onClicked: {
                        slidesRoot.moveMarked(1);
                    }

                    ToolTip {
                        text: slidesRoot.markedIndices.length > 0 ? qsTr("Move the %1 marked slides downwards").arg(slidesRoot.markedIndices.length) : qsTr("Move selected slide downwards")
                    }
                }
                Button {
                    icon.name: "edit-duplicate"
                    enabled: slidesViewItem.currentIndex >= 0

                    onClicked: {
                        slidesRoot.duplicateSlide(slidesViewItem.currentIndex);
                    }

                    ToolTip {
                        text: qsTr("Duplicate selected slide")
                    }
                }
                Button {
                    id: masterSlideButton

                    // As wide as two icon buttons, so both rows end at the same place. The text does not fit
                    // in that with some GUI styles (narrow icon buttons): those get the width they ask for.
                    readonly property real twoIconButtons: addSlideButton.implicitWidth * 2 + parent.spacing

                    Layout.preferredWidth: implicitWidth - 20 <= twoIconButtons ? twoIconButtons : Math.min(implicitWidth, slidesRoot.width - x)
                    checkable: true
                    checked: slidesViewItem.currentIndex === -1
                    icon.name: "backgroundtool"
                    text: qsTr("Master")

                    onClicked: {
                        slidesViewItem.currentIndex = -1;
                        CPlay.slides.slideToPaste = -1;
                        CPlay.slides.selectedSlideIdx = -1;
                        if (slidesRoot.hostWindow.layersPanel.state === "hidden") {
                            slidesRoot.hostWindow.playerActions.toggleLayersAction.trigger();
                        }
                    }

                    ToolTip {
                        text: qsTr("Master slide with permanent layers, rendered behind (Back) or above (Front) all slides")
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
            Layout.preferredWidth: slidesRoot.width
            spacing: 1

            Rectangle {
                color: Kirigami.Theme.alternateBackgroundColor
                Layout.preferredHeight: 1
                Layout.preferredWidth: Kirigami.Units.gridUnit * 0.5
            }
            Label {
                font.pointSize: 9
                text: qsTr("Presentation: ") + CPlay.slides.slidesName
            }
            Rectangle {
                Layout.fillWidth: true
                color: Kirigami.Theme.alternateBackgroundColor
                Layout.preferredHeight: 1
                Layout.preferredWidth: Kirigami.Units.gridUnit
            }
            Button {
                focusPolicy: Qt.NoFocus
                icon.height: 16
                icon.name: "edit-reset"
                text: ""

                onClicked: {
                    resetPresentationTimer.start();
                }

                ToolTip {
                    text: "Reset start position to beginning of presentation."
                }
            }
            Rectangle {
                color: Kirigami.Theme.alternateBackgroundColor
                Layout.preferredHeight: 1
                Layout.preferredWidth: Kirigami.Units.gridUnit
            }
        }
    }

    WorkingIndicator {
        id: layerLoadingIndicator
        running: slidesRoot.busyIndicator
        visible: slidesRoot.busyIndicator
        anchors.fill: parent
        z: 30
    }

    ScrollView {
        id: slidesScrollView

        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
        anchors.fill: parent
        anchors.topMargin: slidesHeader.height + 5
        clip: true
        z: 20

        ListView {
            id: slidesViewItem

            delegate: slidesItemCompact
            model: CPlay.slides
            spacing: 1
            enabled: !slidesRoot.busyIndicator && !slideFade.running

            Component.onCompleted: {
                if (slidesRoot.hostWindow.startupPresentation !== "") {
                    slidesRoot.presentationToLoad = slidesRoot.hostWindow.startupPresentation;
                    slidesRoot.loadingStartupPresentation = true;
                    slidesRoot.openCPlayPresentation();
                }
                // "Show always at startup" - show the views right away, regardless of whether a
                // presentation is loaded (or will be loaded) at startup.
                if (PresentationSettings.slidesViewVisibilityAtStartup === 1 && slidesRoot.state === "hidden") {
                    slidesRoot.hostWindow.playerActions.toggleSlidesAction.trigger();
                }
                if (PresentationSettings.layersViewVisibilityAtStartup === 1 && slidesRoot.hostWindow.layersPanel.state === "hidden") {
                    slidesRoot.hostWindow.playerActions.toggleLayersAction.trigger();
                }
                slidesRoot.hostWindow.layersPanel.layersView.currentIndex = -1;
                slidesViewItem.currentIndex = CPlay.slides.selectedSlideIdx;
            }
            onCurrentIndexChanged: {
                slidesRoot.hostWindow.layersPanel.layersView.currentIndex = -1;
                slidesRoot.hostWindow.layersPanel.clearMarked();
                if(CPlay.slides.selectedSlideIdx !== slidesViewItem.currentIndex)
                    CPlay.slides.selectedSlideIdx = slidesViewItem.currentIndex;
                slidesRoot.hostWindow.layersPanel.busyIndicator = false;
            }

            Connections {
                function onVisibilityChanged() {
                    CPlay.slides.checkMasterLayersRunBasedOnMediaVisibility(slidesRoot.hostWindow.video.visibility);
                }

                function onVolumeChanged() {
                    if(PresentationSettings.masterVolumeControlLayersVolume)
                        CPlay.slides.runUpdateVolumeOnLayers(slidesRoot.hostWindow.video.volume);
                } 

                function onAudioOutputChanged() {
                    CPlay.slides.runUpdateAudioOutputOnLayers();
                }

                target: slidesRoot.hostWindow.video
            }

            Connections {
                function onResetSlidesToStart() {
                    resetPresentationTimer.start();
                }

                target: CPlay.player
            }

            Connections {
                function onPresentationHasLoaded() {
                    CPlay.slides.selectedSlideIdx = CPlay.slides.selectedSlideIdx;

                    // The views are shown automatically when a presentation has loaded, unless this is the
                    // initial startup load and the corresponding "show at startup" setting says to keep it hidden.
                    const showSlidesViewOnLoad = !slidesRoot.loadingStartupPresentation || PresentationSettings.slidesViewVisibilityAtStartup === 0;
                    const showLayersViewOnLoad = !slidesRoot.loadingStartupPresentation || PresentationSettings.layersViewVisibilityAtStartup === 0;

                    if (slidesViewItem.count > 0 && slidesRoot.state === "hidden" && showSlidesViewOnLoad) {
                        slidesRoot.hostWindow.playerActions.toggleSlidesAction.trigger();
                    }
                    if (slidesRoot.hostWindow.layersPanel.layersView.count > 0 && slidesRoot.hostWindow.layersPanel.state === "hidden" && showLayersViewOnLoad) {
                        slidesRoot.hostWindow.playerActions.toggleLayersAction.trigger();
                    }
                    CPlay.slides.pauseLayerUpdate = false;
                    syncAfterLoad.start();
                    startAfterLoad.start();
                }

                function onSelectedSlideChanged() {
                    slidesRoot.hostWindow.layersPanel.layersView.currentIndex = -1;
                    if(slidesViewItem.currentIndex != CPlay.slides.selectedSlideIdx)
                        slidesViewItem.currentIndex = CPlay.slides.selectedSlideIdx;
                }

                function onCopyCleared() {
                    CPlay.action("layerPaste").enabled = false;
                    CPlay.action("layerPasteProperties").enabled = false;
                }

                function onPreviousSlide() {
                    slidesRoot.hostWindow.playerActions.slidePreviousAction.trigger();
                }

                function onNextSlide() {
                    slidesRoot.hostWindow.playerActions.slideNextAction.trigger();
                }

                // From the presenter view, which has asked about unsaved changes itself.
                function onOpenPresentationRequested(path) {
                    slidesRoot.presentationToLoad = path;
                    slidesRoot.loadCPlayPresentation();
                }

                target: CPlay.slides
            }
        }
    }
    Component {
        id: slidesItemCompact

        SlidesItemCompact {
            id: rowDelegate
            panel: slidesRoot
            highlighted: rowDelegate.index >= 0 && (slidesRoot.markedIndices.length > 0
                         ? slidesRoot.isMarked(rowDelegate.index) : slidesViewItem.currentIndex === rowDelegate.index)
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
        id: loadPresentation

        interval: PresentationSettings.clearAndLoadDelay
        repeat: false

        onTriggered: {
            CPlay.slides.finishPresentationLoad();
            slidesRoot.loadingStartupPresentation = false;
            slidesViewItem.currentIndex = CPlay.slides.selectedSlideIdx;
            slidesRoot.hostWindow.layersPanel.layersView.currentIndex = -1;
        }
    }
    Timer {
        id: syncAfterLoad

        interval: PresentationSettings.syncAfterLoadDelay
        repeat: false

        onTriggered: {
            CPlay.slides.needsSync = true;
        }
    }
    Timer {
        id: startAfterLoad

        interval: PresentationSettings.startAfterLoadDelay
        repeat: false

        onTriggered: {
            slidesRoot.busyIndicator = false;
            CPlay.slides.runUpdateAudioOutputOnLayers();
            CPlay.slides.runStartAfterPresentationLoad();
            if(PresentationSettings.masterVolumeControlLayersVolume){
                CPlay.slides.runUpdateVolumeOnLayers(slidesRoot.hostWindow.video.volume);
            }
        }
    }

    Timer {
        id: clearAndLoadPresentationTimer

        interval: 500
        repeat: false

        onTriggered: {
            if (!CPlay.slides.beginPresentationLoad(slidesRoot.presentationToLoad)) {
                slidesRoot.loadingStartupPresentation = false;
                slidesRoot.busyIndicator = false;
                CPlay.slides.pauseLayerUpdate = slideFade.running;
                slidesRoot.hostWindow.displayOverlay.message(qsTr("Could not open presentation %1").arg(slidesRoot.presentationToLoad));
                return;
            }
            syncAfterLoad.stop();
            startAfterLoad.stop();
            loadPresentation.start();
        }
    }
    Timer {
        id: clearSlidesTimer

        interval: 500
        repeat: false

        onTriggered: {
            CPlay.slides.clearSlides();
            restoreUpdateAfterRemove.start();
        }
    }
    Timer {
        id: removeSlideTimer

        interval: 500
        repeat: false

        onTriggered: {
            if (CPlay.slides.removeSlides(slidesRoot.slidesToRemove))
                slidesRoot.hostWindow.recordRemoval("slides");
            slidesRoot.slidesToRemove = [];
            slidesRoot.clearMarked();
            restoreUpdateAfterRemove.start();
        }
    }
    Timer {
        id: restoreUpdateAfterRemove

        interval: 500
        repeat: false

        onTriggered: {
            if(slidesViewItem.count === 0) {
                masterSlideButton.clicked();
            }
            else {
                CPlay.slides.selectedSlideIdx = slidesViewItem.currentIndex;
            }
            CPlay.slides.pauseLayerUpdate = false;
            slidesRoot.busyIndicator = false;
        }
    }
    Timer {
        id: resetPresentationTimer

        property int resetCount: 0
        interval: 50
        repeat: false

        onTriggered: {
            slidesRoot.hostWindow.layersPanel.layersView.currentIndex = -1;
            slidesViewItem.currentIndex = -1;
            CPlay.slides.slideFadeTime = PresentationSettings.fadeDurationToPreviousSlide;
            CPlay.slides.selectedSlideIdx = -1;
            CPlay.slides.triggeredSlideIdx = -1;

            resetCount++;
            if (resetCount < 2) {
                resetPresentationTimer.start();
            } else {
                resetCount = 0;
            }
        }
    }
}
