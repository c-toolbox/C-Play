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

import "Components/PopupHelpers.js" as PopupHelpers
import "Components/WindowHelpers.js" as WindowHelpers

ItemDelegate {
    id: root

    property string iconName: "edit-select-all-layers"
    property int iconWidth: 0
    property string rowNumber: (index + 1).toString()

    // Drag state for visual feedback
    property bool dragging: false
    property real originalY: 0

    // transient insertion indicator instance (created on drag start)
    property var insertionIndicator: null

    function pad(number, length) {
        while (number.length < length)
            number = "0" + number;
        return number;
    }
    function slideNumText() {
        const rowNumber = pad(root.rowNumber, slidesView.count.toString().length) + ". ";
        return rowNumber;
    }
    function subText() {
        const text = model.layers + (model.layers === 1 ? " layer" : " layers");
        const withRefs = model.refs > 0 ? text + " + " + model.refs + (model.refs === 1 ? " ref" : " refs") : text;
        const withSkipped = model.skipped ? qsTr("Skipped") + " - " + withRefs : withRefs;
        const clicks = remainingClicks();
        return clicks > 0 ? withSkipped + " - " + clicksLeftText(clicks) : withSkipped;
    }
    // Clicks "next" spends on this slide's animation steps before it changes slide.
    function remainingClicks() {
        return app.slides.triggeredSlideIdx === index ? app.slides.remainingAnimationSteps : 0;
    }
    function clicksLeftText(clicks) {
        return clicks === 1 ? qsTr("1 step left") : qsTr("%1 steps left").arg(clicks);
    }
    function statusToolTipText(status) {
        if (status === 2)
            return qsTr("Layer status: Loaded and visible.");
        if (status === 1)
            return qsTr("Layer status: Loaded but not visible.");
        if (status === 0)
            return qsTr("Layer status: Not Loaded.");
        return qsTr("Layer status: Not available.");
    }
    function slideStatusToolTipText() {
        if (model.layerminstatus < 0 || model.layermaxstatus < 0)
            return qsTr("Slide layer status: Not available.");
        if (model.layerminstatus === model.layermaxstatus)
            return qsTr("Slide layer status: all layers are %1").arg(statusToolTipText(model.layerminstatus).replace(qsTr("Layer status: "), "").replace(".", ""));
        return qsTr("Slide layer status: mixed, from %1 to %2").arg(statusToolTipText(model.layerminstatus).replace(qsTr("Layer status: "), "").replace(".", "")).arg(statusToolTipText(model.layermaxstatus).replace(qsTr("Layer status: "), "").replace(".", ""));
    }

    down: app.slides.triggeredSlideIdx === index
    font.pointSize: 9
    highlighted: slidesView.currentIndex === index
    implicitWidth: ListView.view.width
    padding: 0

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
            if (model.skipped) {
                return Qt.tint(Kirigami.Theme.backgroundColor, Qt.rgba(0.55, 0.0, 0.0, 0.25));
            }
            return Kirigami.Theme.backgroundColor;
        }

        // A layer dragged from the layers list goes to this slide on release.
        Rectangle {
            anchors.fill: parent
            visible: slidesRoot.layerDropTarget === index
            color: Qt.alpha(Kirigami.Theme.highlightColor, 0.25)
            border.color: Kirigami.Theme.highlightColor
            border.width: 2
        }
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
    
    contentItem: Rectangle {
        color: "transparent"
        implicitHeight: 50
        implicitWidth: root.width

        MouseArea {
            id: slideIC_MA
            implicitHeight: parent.height
            implicitWidth: parent.width
            acceptedButtons: Qt.RightButton
            onClicked: {
                if(app.slides.copyIsAvailable()){
                    pasteLayerMenu.popup();
                    app.slides.slideToPaste = index;
                }
            }

            Kirigami.IconTitleSubtitle {
                id: its

                anchors.bottomMargin: 15
                anchors.fill: parent
                color: root.hovered || root.highlighted ? Kirigami.Theme.highlightedTextColor : Kirigami.Theme.textColor
                font.italic: model.skipped
                icon.color: color
                icon.name: iconName
                icon.width: iconWidth
                implicitHeight: 50
                selected: root.down
                subtitle: subText()
                title: (slidesView.currentIndex === index ? slideNumText() : slideNumText() + model.name)
            }
            TextInput {
                id: slideNameField
                anchors.left: parent.left
                anchors.leftMargin: slidesView.count  > 9 ? 19 : 12
                anchors.top: parent.top
                anchors.topMargin: 3
                color: Kirigami.Theme.textColor
                font.pointSize: 9
                font.italic: model.skipped
                maximumLength: 24
                text: model.name
                visible: slidesView.currentIndex === index

                onEditingFinished: {
                    if(app.slides.selected.layersEnabled){
                        app.slides.selected.layersName = slideNameField.text;
                    }
                    app.slides.updateSelectedSlide();
                }
            }
            Label {
                id: slideLockCountLabel

                anchors.right: slideLockButton.left
                anchors.verticalCenter: slideLockButton.verticalCenter
                font.pointSize: 9
                visible: model.locked && PresentationSettings.customSlidesCanHaveLockableLayers
                text: model.countlocked
                color: "gray"
            }
            Button  {
                id: slideLockButton

                flat: true
                hoverEnabled: true
                visible: PresentationSettings.customSlidesCanHaveLockableLayers
                anchors.right: visibilityToggle.left
                anchors.rightMargin: 4
                anchors.verticalCenter: visibilityToggle.verticalCenter
                padding: 0
                implicitWidth: 18
                implicitHeight: 18
                icon.name: model.locked ? "object-locked" : "object-unlocked"
                icon.color: model.locked ? "darkred" : "gray"
                icon.width: 14
                icon.height: 14

                onClicked: {
                    app.slides.slide(index).layersCanBeLocked = !app.slides.slide(index).layersCanBeLocked;
                    app.slides.updateSlide(index);
                }

                ToolTip {
                    text: model.locked ? qsTr("This slide has locked layers. Click to disable layer locking for this slide.") : qsTr("Layer locking is disabled for this slide. Click to allow layers on this slide to be locked.")
                }
            }
            Rectangle {
                id: layerMinStatus
                anchors.top: parent.top
                anchors.right: layerMaxStatus.left
                anchors.topMargin: 5
                width: 10
                height: 10
                radius: 5
                visible: model.layerminstatus >= 0 && model.layermaxstatus >= 0 && model.layerminstatus !== model.layermaxstatus
                color: (model.layerminstatus === 1 ? "orange" : "crimson")          

                MouseArea {
                    id: layerMinStatusMA
                    anchors.fill: parent
                    hoverEnabled: true
                }

                ToolTip.visible: layerMinStatusMA.containsMouse
                ToolTip.text: qsTr("Lowest slide layer status: %1").arg(statusToolTipText(model.layerminstatus).replace(qsTr("Layer status: "), ""))
            }
            Rectangle {
                id: layerMaxStatus
                anchors.top: parent.top
                anchors.right: parent.right
                anchors.topMargin: 5
                width: 10
                height: 10
                radius: 5
                visible: model.layerminstatus >= 0 && model.layermaxstatus >= 0 && model.layerminstatus !== model.layermaxstatus
                color: (model.layermaxstatus === 2 ? "lime" : "orange")       

                MouseArea {
                    id: layerMaxStatusMA
                    anchors.fill: parent
                    hoverEnabled: true
                }

                ToolTip.visible: layerMaxStatusMA.containsMouse
                ToolTip.text: qsTr("Highest slide layer status: %1").arg(statusToolTipText(model.layermaxstatus).replace(qsTr("Layer status: "), ""))
            }
            Rectangle {
                id: layerStatus
                anchors.top: parent.top
                anchors.right: parent.right
                anchors.topMargin: 5
                width: 10
                height: 10
                radius: 5
                visible: model.layerminstatus >= 0 && model.layermaxstatus >= 0 && model.layerminstatus === model.layermaxstatus
                color: (model.layerminstatus === 2 ? "lime" : model.layerminstatus === 1 ? "orange" : model.layerminstatus === 0 ? "crimson" : "black")         

                MouseArea {
                    id: layerStatusMA
                    anchors.fill: parent
                    hoverEnabled: true
                }

                ToolTip.visible: layerStatusMA.containsMouse
                ToolTip.text: slideStatusToolTipText()
            }
            // "Next step" of the shown slide while it has steps left (the "steps left" text above):
            // plays the next step, as the "next" key does, so a presentation can be run with the
            // mouse only. In the row below the text, left of the timeline button, the lock button and
            // the fade control. The timeline button is in root, which has no padding, so its x is
            // also an x in this item.
            ToolButton {
                id: nextStepButton

                x: (timelineButton.visible ? timelineButton.x
                    : slideLockButton.visible ? (slideLockCountLabel.visible ? slideLockCountLabel.x : slideLockButton.x)
                    : visibilityToggle.x) - width - 4
                // At the bottom of the row, clear of the subtitle text above.
                anchors.bottom: visibilityToggle.bottom
                visible: root.remainingClicks() > 0
                enabled: actions.slideNextAction.enabled
                hoverEnabled: true
                padding: 0
                leftPadding: 3
                rightPadding: 6
                topPadding: 0
                bottomPadding: 0
                // Sized by its own content: the style's icon and text layout clipped the text and
                // dropped the icon at this size.
                implicitWidth: leftPadding + nextStepContent.implicitWidth + rightPadding
                implicitHeight: 14
                width: implicitWidth
                height: implicitHeight
                text: qsTr("Next step")

                contentItem: Row {
                    id: nextStepContent

                    spacing: 2

                    Kirigami.Icon {
                        anchors.verticalCenter: parent.verticalCenter
                        width: 12
                        height: 12
                        // The icon of the Next action.
                        source: "go-next"
                        color: nextStepLabel.color
                    }
                    Label {
                        id: nextStepLabel

                        anchors.verticalCenter: parent.verticalCenter
                        font.pointSize: 7
                        text: nextStepButton.text
                        color: nextStepButton.hovered || nextStepButton.down ? Kirigami.Theme.highlightedTextColor
                                                                            : Kirigami.Theme.textColor
                    }
                }

                background: Rectangle {
                    radius: 3
                    color: nextStepButton.down ? Kirigami.Theme.highlightColor
                         : nextStepButton.hovered ? Qt.alpha(Kirigami.Theme.highlightColor, 0.7)
                         : Qt.alpha(Kirigami.Theme.highlightColor, 0.35)
                    border.color: Kirigami.Theme.highlightColor
                    border.width: 1
                }

                onClicked: actions.slideNextAction.trigger()

                ToolTip.visible: hovered
                ToolTip.text: qsTr("Play the next animation step of this slide (same as Next)")
            }
            VisibilityToggle {
                id: visibilityToggle

                anchors.bottom: parent.bottom
                anchors.right: its.right
                // Triggering a visible slide fades it out, so fade in only from fully off.
                canFadeIn: model.visibility <= 0
                value: model.visibility

                onFadeInRequested: root.triggerSlide()
                onFadeOutRequested: root.triggerSlide()
                onToggleRequested: root.triggerSlide()
            }
            // Animation target driving the slide fades.
            Item {
                id: visibilitySlider

                property real value: 0

                visible: false

                onValueChanged: {
                    if (!slidesView.enabled && layerView.layerItem) {
                        var isTriggered = (app.slides.triggeredSlideIdx === index);
                        if (isTriggered) {
                            if (value.toFixed(0) !== app.slides.triggeredSlideVisibility) {
                                app.slides.triggeredSlideVisibility = value.toFixed(0);
                                app.slides.updateSelectedSlide();
                            }
                        }
                        if (value.toFixed(0) !== layerView.layerItem.layerVisibility) {
                            layerView.layerItem.layerVisibility = value.toFixed(0);
                            app.slides.updateSelectedSlide();
                        }
                    }
                }
                Component.onCompleted: {
                    if (layerView.layerItem)
                        visibilitySlider.value = layerView.layerItem.layerVisibility;
                }
            }
        }
    }

    // Drag handle area: small left-side handle to avoid blocking interactive controls.
    Rectangle {
        id: dragHandleRect
        anchors.left: parent.left
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        width: 12
        color: "transparent"

        Kirigami.Icon {
            anchors.bottom: parent.bottom
            source: "drag-surface"
            width: 12
            height: 12
            opacity: 0.6
            visible: !root.dragging
        }

        // Template for transient insertion indicator (created at drag start)
        Component {
            id: insertionLineComp
            Rectangle {
                color: Kirigami.Theme.highlightColor
                height: 4
                width: parent ? parent.width : slidesView.width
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
            cursorShape: Qt.DragCopyCursor

            // Keep the item inside the view content while dragging
            onPressed: {
                root.dragging = true;
                root.originalY = root.y;
                root.z = 9999; // bring to front while dragging
                root.opacity = 0.85;
                // ensure current index follows selection while dragging
                slidesView.currentIndex = index;

                // Constrain the drag to the visible content area
                drag.minimumY = 0;
                drag.maximumY = Math.max(0, slidesView.contentHeight);

                // create insertion indicator (shared transient visual between rows)
                if (slidesView && slidesView.contentItem && !root.insertionIndicator) {
                    // create indicator initially at current center position
                    root.insertionIndicator = insertionLineComp.createObject(slidesView.contentItem, { x: 0, y: root.y + root.height/2 - 2, width: slidesView.width });
                }
            }
            onPositionChanged: {
                // Optional: auto-scroll the list when dragging near edges
                var edgeThreshold = 20;
                var localY = root.y;
                if (localY < slidesView.contentY + edgeThreshold && slidesView.contentY > 0) {
                    slidesView.contentY = Math.max(0, slidesView.contentY - 8);
                }
                var bottomEdge = slidesView.contentHeight - edgeThreshold - root.height;
                if (localY > bottomEdge && (slidesView.contentY < slidesView.contentHeight - slidesView.height)) {
                    slidesView.contentY = Math.min(slidesView.contentHeight - slidesView.height, slidesView.contentY + 8);
                }

                // update insertion indicator position to show where the item will land
                if (root.insertionIndicator) {
                    // compute index based on delegate center
                    var centerY = root.y + root.height / 2;
                    var destIndex = Math.floor(centerY / root.height);
                    if (destIndex < 0) destIndex = 0;
                    if (destIndex > slidesView.count - 1) destIndex = slidesView.count - 1;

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
                    var maxIndicatorY = slidesView.contentHeight - root.insertionIndicator.height;
                    if (indicatorY > maxIndicatorY) indicatorY = maxIndicatorY;

                    root.insertionIndicator.y = indicatorY;
                    // ensure width follows view width (in case of resize while dragging)
                    root.insertionIndicator.width = slidesView.width;
                }
            }
            onCanceled: {
                // cleanup transient indicator
                if (root.insertionIndicator) {
                    root.insertionIndicator.destroy();
                    root.insertionIndicator = null;
                }
                root.dragging = false;
                root.z = 0;
                root.opacity = 1.0;
                // restore original position
                root.y = root.originalY;
            }
            onReleased: {
                root.dragging = false;
                root.z = 0;
                root.opacity = 1.0;

                // Compute destination index based on the delegate center and drag direction.
                var centerY = root.y + root.height / 2;
                var destIndex = Math.floor(centerY / root.height);
                if (destIndex < 0) destIndex = 0;
                if (destIndex > slidesView.count - 1) destIndex = slidesView.count - 1;

                // If dragged down, insert AFTER destIndex; if up, insert BEFORE destIndex.
                var finalDest = (root.y > root.originalY) ? (destIndex) : destIndex;

                // clamp finalDest to valid range (last valid index is count-1)
                if (finalDest < 0) finalDest = 0;
                if (finalDest > slidesView.count - 1) finalDest = slidesView.count - 1;

                app.slides.moveSlide(index, finalDest);

                // remove transient indicator after move
                if (root.insertionIndicator) {
                    root.insertionIndicator.destroy();
                    root.insertionIndicator = null;
                }
            }
        }
    }

    onClicked: {
        window.removeShortcutTarget = "slide";
        if (slidesRoot.handleMarkClick(index))
            return;
        slidesView.currentIndex = index;
        app.slides.slideToPaste = index;
    }
    onDoubleClicked: triggerSlide()

    function triggerSlide() {
        slidesView.currentIndex = index;
        app.slides.slideFadeTime = PresentationSettings.fadeDurationToNextSlide;
        app.slides.triggeredSlideIdx = index;
    }

    // Per-slide timeline window (created lazily)
    SlideTimeline {
        id: slideTimelineWindow
        slideIndex: index
        animationPaneLoader: animationPaneLoader
    }

    // Per-slide animation pane, created on first use
    Loader {
        id: animationPaneLoader
        active: false
        sourceComponent: LayerEffectsPane {
            slideIndex: index
            slideTimeline: slideTimelineWindow
        }
        function open() {
            active = true;
            WindowHelpers.showWindow(item);
        }
    }

    // Timeline toggle button — shown bottom-left when slide is selected
    Button {
        id: timelineButton

        flat: true
        hoverEnabled: false
        visible: (app.slides.slide(index).hasTimeline || slidesView.currentIndex === index) && app.slides.slide(index) !== null
                 && app.slides.slide(index).hasTimeline !== undefined
        anchors.rightMargin: visibilityToggle.width
                             + (slideLockButton.visible ? slideLockButton.width + slideLockButton.anchors.rightMargin : 0)
                             + (slideLockCountLabel.visible ? slideLockCountLabel.width : 0)
        anchors.bottomMargin: -3
        anchors.bottom: parent.bottom
        anchors.right: parent.right
        icon.name: "chronometer"
        icon.color: (app.slides.slide(index) && app.slides.slide(index).hasTimeline) ? "lime" : "gray"
        icon.width: 20
        icon.height: 20

        onClicked: {
            WindowHelpers.showWindow(slideTimelineWindow);
        }

        ToolTip {
            text: qsTr("Open slide timeline")
        }
    }

    PropertyAnimation {
        id: visibility_fade_out_animation

        duration: PlaybackSettings.fadeDuration
        property: "value"
        target: visibilitySlider
        to: 0

        onFinished: {
            visibilitySlider.value = 0;
            if (app.slides.triggeredSlideIdx === index) {
                app.slides.triggeredSlideVisibility = 0;
            }
            slides.restoreSlideNavigation();
            app.slides.pauseLayerUpdate = false;
        }
        onStarted: {
            slidesView.enabled = false;
            app.slides.pauseLayerUpdate = true;
            app.action("slidePrevious").enabled = false;
            app.action("slideNext").enabled = false;
        }
    }
    PropertyAnimation {
        id: visibility_fade_in_animation

        duration: PlaybackSettings.fadeDuration
        property: "value"
        target: visibilitySlider
        to: 100

        onFinished: {
            visibilitySlider.value = 100;
            if (app.slides.triggeredSlideIdx === index) {
                app.slides.triggeredSlideVisibility = 100;
            }
            slides.restoreSlideNavigation();
            app.slides.pauseLayerUpdate = false;
        }
        onStarted: {
            slidesView.enabled = false;
            app.slides.pauseLayerUpdate = true;
            app.action("slidePrevious").enabled = false;
            app.action("slideNext").enabled = false;
        }
    }
    Connections {
        function onSelectedSlideChanged() {
            if(app.slides.selected.layersEnabled) {
                visibilitySlider.value = app.slides.selected.layersVisibility;
            }
        }

        function onTriggeredSlideChanged() {
            if (!app.slides.selected.layersEnabled)
                return;

            var triggeredIdx = app.slides.triggeredSlideIdx;
            var prevIdx      = app.slides.previousTriggeredIdx();

            // ---- Incoming slide (fade-in equivalent) ----
            if (triggeredIdx === index) {
                // Same slide triggered again while already visible or mid-timeline:
                // treat it as a fade-out request.
                if (model.visibility > 0) {
                    app.slides.stopAllTimelines();
                    // A timeline without an outro has no exit to play: it fades out as a regular slide.
                    if (app.slides.slideHasTimelineKeyframes(index) && app.slides.slide(index).hasOutro()) {
                        app.slides.startTimelineOutro(index);
                        return;
                    }
                    if (!visibility_fade_out_animation.running) {
                        // A timeline slide never ran the fade in, so the fade starts from where it is.
                        visibilitySlider.value = model.visibility;
                        visibility_fade_out_animation.duration = app.slides.slideFadeTime;
                        visibility_fade_out_animation.start();
                    }
                    return;
                }
                if (app.slides.slideHasTimelineKeyframes(index)) {
                    // Exit effects may still run after the slide fade itself has ended.
                    app.slides.stopOutro(index);
                    app.slides.startTimeline(index);
                    return;
                }
                if (!visibility_fade_in_animation.running) {
                    visibility_fade_in_animation.duration = app.slides.slideFadeTime;
                    visibility_fade_in_animation.start();
                }
                return;
            }

            // ---- Outgoing slide (fade-out equivalent) ----
            if (prevIdx === index) {
                if (model.visibility > 0) {
                    if (app.slides.slideHasTimelineKeyframes(index)) {
                        // Going back resets a timeline slide; a regular slide with effects plays its exit.
                        if(app.slides.slideFadeTime == PresentationSettings.fadeDurationToPreviousSlide
                           && app.slides.slide(index).hasTimeline) {
                            app.slides.jumpToIntroStart(index);
                            return;
                        }
                        app.slides.startTimelineOutro(index);
                        return;
                    }
                    if(!visibility_fade_out_animation.running) {
                        visibility_fade_out_animation.duration = app.slides.slideFadeTime;
                        visibility_fade_out_animation.start();
                    }
                }
                return;
            }

            // ---- Any other slide: ensure it is at 0% ----
            if (model.visibility > 0) {
                if (visibility_fade_in_animation.running)
                    visibility_fade_in_animation.stop();
                if (visibility_fade_out_animation.running)
                    visibility_fade_out_animation.stop();
                if (app.slides.slideHasTimelineKeyframes(index)) {
                    app.slides.jumpToIntroStart(index);
                } else {
                    app.slides.slide(index).layersVisibility = 0;
                    app.slides.updateSlide(index);
                }
            }
        }

        target: app.slides
    }
}
