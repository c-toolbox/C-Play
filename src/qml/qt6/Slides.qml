/*
 * SPDX-FileCopyrightText:
 * 2021-2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs

import org.kde.kirigami as Kirigami
import org.ctoolbox.cplay

import "Components/WindowHelpers.js" as WindowHelpers

Rectangle {
    id: slidesRoot

    property int bigFont: PlaylistSettings.bigFontFullscreen
    property string position: PlaylistSettings.position
    property int rowHeight: PlaylistSettings.rowHeight
    property alias scrollPositionTimer: scrollPositionTimer
    property alias slidesScrollView: slidesScrollView
    property alias slidesView: slidesView
    property bool busyIndicator: false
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
    property Button openPresentationButton: openPresentationButton
    property Button savePresentationButton: savePresentationButton

    visible: shouldBeVisible && !window.hideUI
    color: Kirigami.Theme.backgroundColor
    height: mpv.height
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
                target: slidesRoot
                x: position === "left" ? parent.width : -width
            }
            PropertyChanges {
                target: slidesRoot
                shouldBeVisible: false
            }
        },
        State {
            name: "visible-without-partner"

            PropertyChanges {
                target: slidesRoot
                x: position === "left" ? parent.width - slidesRoot.width : 0
            }
            PropertyChanges {
                target: slidesRoot
                shouldBeVisible: true
            }
        },
        State {
            name: "visible-with-partner"

            PropertyChanges {
                target: slidesRoot
                x: position === "left" ? parent.width - (slidesRoot.width * 2) : 0
            }
            PropertyChanges {
                target: slidesRoot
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
        const type = window.markClickType();
        if (type === "toggle") {
            markedIndices = window.toggleMarkedIndex(markedIndices, idx, slidesView.currentIndex);
            markAnchor = idx;
            return true;
        }
        if (type === "range") {
            markedIndices = window.markedRange(markAnchor >= 0 ? markAnchor : slidesView.currentIndex, idx);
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
        const moved = window.moveMarkedRows(markedIndices, slidesView.currentIndex, slidesView.count, dir,
                                            r => dir < 0 ? app.slides.moveSlideUp(r) : app.slides.moveSlideDown(r));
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
        if (window.rowsToRemove(markedIndices, slidesView.currentIndex, slidesView.count).length === 0)
            return false;
        removeSlideButton.clicked();
        return true;
    }

    // Marks are plain row indices, so any change to the rows drops them.
    // Added or moved rows are scrolled into view so it is clear where they ended up.
    Connections {
        function onRowsInserted(parent, first, last) {
            clearMarked();
            if (!busyIndicator)
                window.scrollToRowsLater(slidesView, first, last);
        }
        function onRowsRemoved() { clearMarked(); }
        function onRowsMoved(parent, start, end, destination, row) {
            if (!movingMarked)
                clearMarked();
            const first = window.movedRowsTarget(start, end, row);
            if (!busyIndicator)
                window.scrollToRowsLater(slidesView, first, first + end - start);
        }
        function onModelReset() { clearMarked(); }

        target: slidesView.model
    }

    function restoreSlideNavigation() {
        app.action("slidePrevious").enabled = true;
        app.action("slideNext").enabled = true;
    }

    // The list can discard both the live row and the next row while the presenter
    // edits another slide. Playback must outlive those delegates.
    NumberAnimation {
        id: slideFade
        target: app.slides
        property: "triggeredSlideVisibility"

        onRunningChanged: {
            if (running) {
                app.slides.pauseLayerUpdate = true;
                app.action("slidePrevious").enabled = false;
                app.action("slideNext").enabled = false;
            } else {
                slidesRoot.restoreSlideNavigation();
                if (!slidesRoot.busyIndicator)
                    app.slides.pauseLayerUpdate = false;
            }
        }
    }

    Connections {
        target: app.slides

        function onTriggeredSlideChanged() {
            slideFade.stop();
            const deck = app.slides;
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
            // Trigger a visible slide again to fade it out.
            if (visibility > 0) {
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
            slideFade.to = visibility > 0 ? 0 : 100;
            slideFade.duration = deck.slideFadeTime;
            slideFade.start();
        }
    }

    function openFileDialog(dialog) {
        Qt.callLater(function() {
            dialog.open();
        });
    }

    function openCPlayPresentation() {
        // Once the deck has been cleared, finish applying the staged presentation.
        if (loadPresentation.running) {
            osd.message(qsTr("A presentation is already loading"));
            return;
        }
        busyIndicator = true;
        app.slides.pauseLayerUpdate = true;
        mpv.focus = true
        Qt.callLater(clearAndLoadPresentation);
    }

    CPlayFileDialog {
        id: openCPlayPresentationDialog

        parentWindow: slidesRoot.Window.window
        fileMode: CPlayFileDialog.OpenFile
        currentFolder: LocationSettings.cPlayFileLocation !== "" ? app.pathToUrl(LocationSettings.cPlayFileLocation) : app.pathToUrl(LocationSettings.fileDialogLastLocation)
        nameFilters: ["C-Play Presentation (*.cplaypres)"]
        title: "Open C-Play Presentation"

        onAccepted: {
            presentationToLoad = openCPlayPresentationDialog.selectedFile.toString();
            openCPlayPresentation();
        }
        onRejected: mpv.focus = true
    }
    CPlayFileDialog {
        id: saveCPlayPresentationDialog

        parentWindow: slidesRoot.Window.window
        fileMode: CPlayFileDialog.SaveFile
        currentFolder: LocationSettings.cPlayFileLocation !== "" ? app.pathToUrl(LocationSettings.cPlayFileLocation) : app.pathToUrl(LocationSettings.fileDialogLastLocation)
        nameFilters: ["C-Play Presentation (*.cplaypres)"]
        title: "Save C-Play Presentation"

        onAccepted: {
            const path = saveCPlayPresentationDialog.selectedFile.toString();
            if (!app.slides.saveAsJSONFile(path))
                osd.message(qsTr("Could not save presentation %1").arg(path));
            mpv.focus = true;
        }
        onRejected: mpv.focus = true
    }
    ColumnLayout {
        id: slidesHeader
        enabled: !busyIndicator

        spacing: 5

        ColumnLayout {
            id: slidesMenu

            spacing: 1

            RowLayout {
                Layout.preferredWidth: parent.width
                anchors.rightMargin: Kirigami.Units.largeSpacing
                spacing: 1

                Button {
                    id: openPresentationButton
                    icon.name: "document-open"
                    enabled: !layerView.visible

                    onClicked: {
                        openFileDialog(openCPlayPresentationDialog);
                    }

                    ToolTip {
                        text: qsTr("Open presentation")
                    }
                }
                Button {
                    icon.name: "document-replace"
                    enabled: !layerView.visible

                    onClicked: {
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

                        onAccepted: {
                            app.slides.pauseLayerUpdate = true;
                            busyIndicator = true;
                            Qt.callLater(clearSlides);
                        }
                    }
                }
                Button {
                    id: savePresentationButton
                    icon.color: app.slides.slidesNeedsSave ? "orange" : "lime"
                    icon.name: "system-save-session"

                    onClicked: {
                        saveCPlayPresentationDialog.currentFile = app.slides.getSlidesPathAsURL();
                        openFileDialog(saveCPlayPresentationDialog);
                    }

                    ToolTip {
                        text: qsTr("Save presentation")
                    }
                }
                Button {
                    id: preLoadLayersButton

                    checkable: true
                    checked: app.slides.preLoadLayers
                    icon.color: app.slides.preLoadLayers ? "lime" : "crimson"
                    icon.name: app.slides.preLoadLayers ? "task-complete" : "address-book-new"

                    onClicked: {
                        app.slides.preLoadLayers = preLoadLayersButton.checked;
                    }

                    ToolTip {
                        id: preLoadLayersTooltip

                        text: {
                            app.slides.preLoadLayers ? qsTr("Preload Layers is ON") : qsTr("Preload Layers is OFF");
                        }
                    }
                }
                Button {
                    id: visibilityViewButton

                    checkable: true
                    checked: slidesVisView.visible
                    icon.name: "table"

                    onClicked: {
                        WindowHelpers.toggleWindowFromButton(visibilityViewButton, slidesVisView);
                    }

                    ToolTip {
                        text: qsTr("Slide Visibility Table View")
                    }
                }
                Button {
                    id: presentationTimelineButton

                    checkable: true
                    checked: presentationTimelineView.visible
                    icon.name: "chronometer"

                    onClicked: {
                        WindowHelpers.toggleWindowFromButton(presentationTimelineButton, presentationTimelineView);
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
                Layout.preferredWidth: parent.width
                anchors.rightMargin: Kirigami.Units.largeSpacing
                spacing: 1

                Button {
                    icon.name: "list-add"

                    onClicked: {
                        app.slides.addSlide();
                    }

                    ToolTip {
                        text: qsTr("Add slide to bottom of list")
                    }
                }
                Button {
                    id: removeSlideButton
                    icon.name: "list-remove"
                    enabled: !layerView.visible && (markedIndices.length > 0 || !app.slides.selected.layersCanBeLocked)

                    onClicked: {
                        removeSlideDialog.open();
                    }

                    ToolTip {
                        text: markedIndices.length > 0 ? qsTr("Remove the %1 marked slides").arg(markedIndices.length) : qsTr("Remove selected slide")
                    }

                    Dialog {
                        id: removeSlideDialog
                        standardButtons: Dialog.Ok | Dialog.Cancel

                        Label {
                            readonly property string undoHint: actions.undoRemoveAction.shortcut
                                                               ? " Undo with " + actions.undoRemoveAction.shortcut + "."
                                                               : ""
                            text: markedIndices.length > 0
                                  ? "Confirm removing of <b><font color='red'>" + markedIndices.length + "</font></b> marked slides. Slides with locked layers are kept." + undoHint
                                  : "Confirm removing of slide named <b><font color='red'>" + app.slides.selected.layersName + "</font></b>." + undoHint
                            textFormat: Text.RichText
                        }

                        onAccepted: {
                            slidesToRemove = window.rowsToRemove(markedIndices, slidesView.currentIndex, slidesView.count);
                            busyIndicator = true;
                            app.slides.pauseLayerUpdate = true;
                            Qt.callLater(removeSlide);
                        }
                    }
                }
                Button {
                    icon.name: "pan-up-symbolic"
                    enabled: !layerView.visible

                    onClicked: {
                        moveMarked(-1);
                    }

                    ToolTip {
                        text: markedIndices.length > 0 ? qsTr("Move the %1 marked slides upwards").arg(markedIndices.length) : qsTr("Move selected slide upwards")
                    }
                }
                Button {
                    icon.name: "pan-down-symbolic"
                    enabled: !layerView.visible

                    onClicked: {
                        moveMarked(1);
                    }

                    ToolTip {
                        text: markedIndices.length > 0 ? qsTr("Move the %1 marked slides downwards").arg(markedIndices.length) : qsTr("Move selected slide downwards")
                    }
                }
                Button {
                    id: masterSlideButton

                    checkable: true
                    checked: slidesView.currentIndex === -1
                    icon.name: "backgroundtool"
                    text: qsTr("Master")

                    onClicked: {
                        slidesView.currentIndex = -1;
                        app.slides.slideToPaste = -1;
                        app.slides.selectedSlideIdx = -1;
                        if (layers.state === "hidden") {
                            actions.toggleLayersAction.trigger();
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
                height: 1
                width: Kirigami.Units.gridUnit * 0.5
            }
            Label {
                font.pointSize: 9
                text: qsTr("Presentation: ") + app.slides.slidesName
            }
            Rectangle {
                Layout.fillWidth: true
                color: Kirigami.Theme.alternateBackgroundColor
                height: 1
                width: Kirigami.Units.gridUnit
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
                height: 1
                width: Kirigami.Units.gridUnit
            }
        }
    }

    WorkingIndicator {
        id: layerLoadingIndicator
        running: slides.busyIndicator
        visible: slides.busyIndicator
        Layout.preferredWidth: parent.width
        Layout.preferredHeight: parent.height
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
            id: slidesView

            delegate: slidesItemCompact
            model: app.slides
            spacing: 1
            enabled: !busyIndicator && !slideFade.running

            Component.onCompleted: {
                if (PresentationSettings.presentationToLoadOnStartup !== "") {
                    presentationToLoad = PresentationSettings.presentationToLoadOnStartup;
                    loadingStartupPresentation = true;
                    openCPlayPresentation();
                }
                // "Show always at startup" - show the views right away, regardless of whether a
                // presentation is loaded (or will be loaded) at startup.
                if (PresentationSettings.slidesViewVisibilityAtStartup === 1 && slides.state === "hidden") {
                    actions.toggleSlidesAction.trigger();
                }
                if (PresentationSettings.layersViewVisibilityAtStartup === 1 && layers.state === "hidden") {
                    actions.toggleLayersAction.trigger();
                }
                layers.layersView.currentIndex = -1;
                slidesView.currentIndex = app.slides.selectedSlideIdx;
            }
            onCurrentIndexChanged: {
                layers.layersView.currentIndex = -1;
                layers.clearMarked();
                if(app.slides.selectedSlideIdx !== slidesView.currentIndex)
                    app.slides.selectedSlideIdx = slidesView.currentIndex;
                layers.busyIndicator = false;
            }

            Connections {
                function onVisibilityChanged() {
                    app.slides.checkMasterLayersRunBasedOnMediaVisibility(mpv.visibility);
                }

                function onVolumeChanged() {
                    if(PresentationSettings.masterVolumeControlLayersVolume)
                        app.slides.runUpdateVolumeOnLayers(mpv.volume);
                } 

                function onAudioOutputChanged() {
                    app.slides.runUpdateAudioOutputOnLayers();
                }

                target: mpv
            }

            Connections {
                function onResetSlidesToStart() {
                    resetPresentationTimer.start();
                }

                target: playerController
            }

            Connections {
                function onPresentationHasLoaded() {
                    app.slides.selectedSlideIdx = app.slides.selectedSlideIdx;

                    // The views are shown automatically when a presentation has loaded, unless this is the
                    // initial startup load and the corresponding "show at startup" setting says to keep it hidden.
                    const showSlidesViewOnLoad = !loadingStartupPresentation || PresentationSettings.slidesViewVisibilityAtStartup === 0;
                    const showLayersViewOnLoad = !loadingStartupPresentation || PresentationSettings.layersViewVisibilityAtStartup === 0;

                    if (slidesView.count > 0 && slides.state === "hidden" && showSlidesViewOnLoad) {
                        actions.toggleSlidesAction.trigger();
                    }
                    if (layers.layersView.count > 0 && layers.state === "hidden" && showLayersViewOnLoad) {
                        actions.toggleLayersAction.trigger();
                    }
                    app.slides.pauseLayerUpdate = false;
                    syncAfterLoad.start();
                    startAfterLoad.start();
                }

                function onSelectedSlideChanged() {
                    layers.layersView.currentIndex = -1;
                    if(slidesView.currentIndex != app.slides.selectedSlideIdx)
                        slidesView.currentIndex = app.slides.selectedSlideIdx;
                }

                function onCopyCleared() {
                    app.action("layerPaste").enabled = false;
                    app.action("layerPasteProperties").enabled = false;
                }

                function onPreviousSlide() {
                    actions.slidePreviousAction.trigger();
                }

                function onNextSlide() {
                    actions.slideNextAction.trigger();
                }

                function onOpenPresentationRequested(path) {
                    presentationToLoad = path;
                    openCPlayPresentation();
                }

                target: app.slides
            }
        }
    }
    Component {
        id: slidesItemCompact

        SlidesItemCompact {
            highlighted: slidesRoot.markedIndices.length > 0 ? slidesRoot.isMarked(index) : slidesView.currentIndex === index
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
            app.slides.finishPresentationLoad();
            loadingStartupPresentation = false;
            slidesView.currentIndex = app.slides.selectedSlideIdx;
            layers.layersView.currentIndex = -1;
        }
    }
    Timer {
        id: syncAfterLoad

        interval: PresentationSettings.syncAfterLoadDelay
        repeat: false

        onTriggered: {
            app.slides.needsSync = true;
        }
    }
    Timer {
        id: startAfterLoad

        interval: PresentationSettings.startAfterLoadDelay
        repeat: false

        onTriggered: {
            busyIndicator = false;
            app.slides.runUpdateAudioOutputOnLayers();
            app.slides.runStartAfterPresentationLoad();
            if(PresentationSettings.masterVolumeControlLayersVolume){
                app.slides.runUpdateVolumeOnLayers(mpv.volume);
            }
        }
    }

    Timer {
        id: clearAndLoadPresentationTimer

        interval: 500
        repeat: false

        onTriggered: {
            if (!app.slides.beginPresentationLoad(presentationToLoad)) {
                loadingStartupPresentation = false;
                busyIndicator = false;
                app.slides.pauseLayerUpdate = slideFade.running;
                osd.message(qsTr("Could not open presentation %1").arg(presentationToLoad));
                return;
            }
            syncAfterLoad.stop();
            startAfterLoad.stop();
            restoreSlideNavigation();
            loadPresentation.start();
        }
    }
    Timer {
        id: clearSlidesTimer

        interval: 500
        repeat: false

        onTriggered: {
            app.slides.clearSlides();
            restoreSlideNavigation();
            restoreUpdateAfterRemove.start();
        }
    }
    Timer {
        id: removeSlideTimer

        interval: 500
        repeat: false

        onTriggered: {
            if (app.slides.removeSlides(slidesToRemove))
                window.recordRemoval("slides");
            slidesToRemove = [];
            clearMarked();
            restoreSlideNavigation();
            restoreUpdateAfterRemove.start();
        }
    }
    Timer {
        id: restoreUpdateAfterRemove

        interval: 500
        repeat: false

        onTriggered: {
            if(slidesView.count === 0) {
                masterSlideButton.clicked();
            }
            else {
                app.slides.selectedSlideIdx = slidesView.currentIndex;
            }
            app.slides.pauseLayerUpdate = false;
            busyIndicator = false;
        }
    }
    Timer {
        id: resetPresentationTimer

        property int resetCount: 0
        interval: 50
        repeat: false

        onTriggered: {
            layers.layersView.currentIndex = -1;
            slidesView.currentIndex = -1;
            app.slides.slideFadeTime = PresentationSettings.fadeDurationToPreviousSlide;
            app.slides.selectedSlideIdx = -1;
            app.slides.triggeredSlideIdx = -1;

            resetCount++;
            if (resetCount < 2) {
                resetPresentationTimer.start();
            } else {
                resetCount = 0;
            }
        }
    }
}
