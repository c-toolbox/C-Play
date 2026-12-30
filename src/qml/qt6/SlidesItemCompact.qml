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

import org.kde.kirigami as Kirigami
import org.ctoolbox.cplay

import "Components/WindowHelpers.js" as WindowHelpers

ItemDelegate {
    id: root

    required property Slides panel
    required property int index
    required property var model

    property string iconName: "edit-select-all-layers"
    property int iconWidth: 0
    property string rowNumber: String(root.index + 1)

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
        const rowNumber = pad(root.rowNumber, root.panel.slidesView.count.toString().length) + ". ";
        return rowNumber;
    }
    function subText() {
        const text = root.model.layers + (root.model.layers === 1 ? " layer" : " layers");
        const withRefs = root.model.refs > 0 ? text + " + " + root.model.refs + (root.model.refs === 1 ? " ref" : " refs") : text;
        const withSkipped = root.model.skipped ? qsTr("Skipped") + " - " + withRefs : withRefs;
        const clicks = remainingClicks();
        return clicks > 0 ? withSkipped + " - " + clicksLeftText(clicks) : withSkipped;
    }
    // Clicks "next" spends on this slide's animation steps before it changes slide.
    function remainingClicks() {
        return CPlay.slides.triggeredSlideIdx === root.index ? CPlay.slides.remainingAnimationSteps : 0;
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
        if (root.model.layerminstatus < 0 || root.model.layermaxstatus < 0)
            return qsTr("Slide layer status: Not available.");
        if (root.model.layerminstatus === root.model.layermaxstatus)
            return qsTr("Slide layer status: all layers are %1").arg(statusToolTipText(root.model.layerminstatus).replace(qsTr("Layer status: "), "").replace(".", ""));
        return qsTr("Slide layer status: mixed, from %1 to %2").arg(statusToolTipText(root.model.layerminstatus).replace(qsTr("Layer status: "), "").replace(".", "")).arg(statusToolTipText(root.model.layermaxstatus).replace(qsTr("Layer status: "), "").replace(".", ""));
    }

    down: CPlay.slides.triggeredSlideIdx === root.index
    font.pointSize: 9
    highlighted: root.panel.slidesView.currentIndex === root.index
    implicitWidth: ListView.view.width
    padding: 0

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
            if (root.model.skipped) {
                return Qt.tint(Kirigami.Theme.backgroundColor, Qt.rgba(0.55, 0.0, 0.0, 0.25));
            }
            return Kirigami.Theme.backgroundColor;
        }

        // A layer dragged from the layers list goes to this slide on release.
        Rectangle {
            anchors.fill: parent
            visible: root.panel.layerDropTarget === root.index
            color: Qt.alpha(Kirigami.Theme.highlightColor, 0.25)
            border.color: Kirigami.Theme.highlightColor
            border.width: 2
        }
    }
    
    Menu {
        id: slideMenu

        MenuItem {
            text: qsTr("Start presentation from here…")
            icon.name: "media-playback-start"
            enabled: root.index >= 0 && !root.panel.busyIndicator
            onTriggered: root.panel.offerStartFromSlide(root.index)
        }
        MenuItem {
            text: qsTr("Default slide transition…")
            enabled: root.index >= 0 && !root.panel.busyIndicator
            onTriggered: root.panel.editSlideTransition(root.index)
        }
        MenuSeparator {}
        MenuItem {
            text: qsTr("Duplicate slide")
            icon.name: "edit-duplicate"
            onTriggered: root.panel.duplicateSlide(root.index)
        }
        MenuItem {
            action: root.panel.hostWindow.playerActions.layerPasteAction
            visible: root.panel.hostWindow.playerActions.layerPasteAction.enabled
            height: visible ? implicitHeight : 0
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
                slideMenu.popup();
                if(CPlay.slides.copyIsAvailable())
                    CPlay.slides.slideToPaste = root.index;
            }

            Kirigami.IconTitleSubtitle {
                id: its

                anchors.bottomMargin: 15
                anchors.fill: parent
                color: root.hovered || root.highlighted ? Kirigami.Theme.highlightedTextColor : Kirigami.Theme.textColor
                font.italic: root.model.skipped
                icon.color: color
                icon.name: root.iconName
                icon.width: root.iconWidth
                implicitHeight: 50
                selected: root.down
                subtitle: root.subText()
                title: (root.panel.slidesView.currentIndex === root.index ? root.slideNumText() : root.slideNumText() + root.model.name)
            }
            TextInput {
                id: slideNameField
                anchors.left: parent.left
                anchors.leftMargin: root.panel.slidesView.count  > 9 ? 19 : 12
                anchors.top: parent.top
                anchors.topMargin: 3
                color: Kirigami.Theme.textColor
                font.pointSize: 9
                font.italic: root.model.skipped
                maximumLength: 24
                text: root.model.name
                visible: root.panel.slidesView.currentIndex === root.index

                onEditingFinished: {
                    if(CPlay.slides.selected.layersEnabled){
                        CPlay.slides.selected.layersName = slideNameField.text;
                    }
                    CPlay.slides.updateSelectedSlide();
                }
            }
            Label {
                id: slideLockCountLabel

                anchors.right: slideLockButton.left
                anchors.verticalCenter: slideLockButton.verticalCenter
                font.pointSize: 9
                visible: root.model.locked && PresentationSettings.customSlidesCanHaveLockableLayers
                text: root.model.countlocked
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
                icon.name: root.model.locked ? "object-locked" : "object-unlocked"
                icon.color: root.model.locked ? "darkred" : "gray"
                icon.width: 14
                icon.height: 14

                onClicked: {
                    CPlay.slides.slide(root.index).layersCanBeLocked = !CPlay.slides.slide(root.index).layersCanBeLocked;
                    CPlay.slides.updateSlide(root.index);
                }

                ToolTip {
                    text: root.model.locked ? qsTr("This slide has locked layers. Click to disable layer locking for this slide.") : qsTr("Layer locking is disabled for this slide. Click to allow layers on this slide to be locked.")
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
                visible: root.model.layerminstatus >= 0 && root.model.layermaxstatus >= 0 && root.model.layerminstatus !== root.model.layermaxstatus
                color: (root.model.layerminstatus === 1 ? "orange" : "crimson")

                MouseArea {
                    id: layerMinStatusMA
                    anchors.fill: parent
                    hoverEnabled: true
                }

                ToolTip.visible: layerMinStatusMA.containsMouse
                ToolTip.text: qsTr("Lowest slide layer status: %1").arg(root.statusToolTipText(root.model.layerminstatus).replace(qsTr("Layer status: "), ""))
            }
            Rectangle {
                id: layerMaxStatus
                anchors.top: parent.top
                anchors.right: parent.right
                anchors.topMargin: 5
                width: 10
                height: 10
                radius: 5
                visible: root.model.layerminstatus >= 0 && root.model.layermaxstatus >= 0 && root.model.layerminstatus !== root.model.layermaxstatus
                color: (root.model.layermaxstatus === 2 ? "lime" : "orange")

                MouseArea {
                    id: layerMaxStatusMA
                    anchors.fill: parent
                    hoverEnabled: true
                }

                ToolTip.visible: layerMaxStatusMA.containsMouse
                ToolTip.text: qsTr("Highest slide layer status: %1").arg(root.statusToolTipText(root.model.layermaxstatus).replace(qsTr("Layer status: "), ""))
            }
            Rectangle {
                id: layerStatus
                anchors.top: parent.top
                anchors.right: parent.right
                anchors.topMargin: 5
                width: 10
                height: 10
                radius: 5
                visible: root.model.layerminstatus >= 0 && root.model.layermaxstatus >= 0 && root.model.layerminstatus === root.model.layermaxstatus
                color: (root.model.layerminstatus === 2 ? "lime" : root.model.layerminstatus === 1 ? "orange" : root.model.layerminstatus === 0 ? "crimson" : "black")

                MouseArea {
                    id: layerStatusMA
                    anchors.fill: parent
                    hoverEnabled: true
                }

                ToolTip.visible: layerStatusMA.containsMouse
                ToolTip.text: root.slideStatusToolTipText()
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
                enabled: root.panel.hostWindow.playerActions.slideNextAction.enabled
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

                onClicked: root.panel.hostWindow.playerActions.slideNextAction.trigger()

                ToolTip.visible: hovered
                ToolTip.text: qsTr("Play the next animation step of this slide (same as Next)")
            }
            VisibilityToggle {
                id: visibilityToggle

                anchors.bottom: parent.bottom
                anchors.right: its.right
                // Triggering a visible slide fades it out, so fade in only from fully off.
                canFadeIn: root.model.visibility <= 0
                value: root.model.visibility

                onFadeInRequested: root.triggerSlide()
                onFadeOutRequested: root.triggerSlide()
                onToggleRequested: root.triggerSlide()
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
                width: parent ? parent.width : root.panel.slidesView.width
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
                root.panel.slidesView.currentIndex = root.index;

                // Constrain the drag to the visible content area
                drag.minimumY = 0;
                drag.maximumY = Math.max(0, root.panel.slidesView.contentHeight);

                // create insertion indicator (shared transient visual between rows)
                if (root.panel.slidesView && root.panel.slidesView.contentItem && !root.insertionIndicator) {
                    // create indicator initially at current center position
                    root.insertionIndicator = insertionLineComp.createObject(root.panel.slidesView.contentItem, { x: 0, y: root.y + root.height/2 - 2, width: root.panel.slidesView.width });
                }
            }
            onPositionChanged: {
                // Optional: auto-scroll the list when dragging near edges
                var edgeThreshold = 20;
                var localY = root.y;
                if (localY < root.panel.slidesView.contentY + edgeThreshold && root.panel.slidesView.contentY > 0) {
                    root.panel.slidesView.contentY = Math.max(0, root.panel.slidesView.contentY - 8);
                }
                var bottomEdge = root.panel.slidesView.contentHeight - edgeThreshold - root.height;
                if (localY > bottomEdge && (root.panel.slidesView.contentY < root.panel.slidesView.contentHeight - root.panel.slidesView.height)) {
                    root.panel.slidesView.contentY = Math.min(root.panel.slidesView.contentHeight - root.panel.slidesView.height, root.panel.slidesView.contentY + 8);
                }

                // update insertion indicator position to show where the item will land
                if (root.insertionIndicator) {
                    // compute index based on delegate center
                    let centerY = root.y + root.height / 2;
                    let destIndex = Math.floor(centerY / root.height);
                    if (destIndex < 0) destIndex = 0;
                    if (destIndex > root.panel.slidesView.count - 1) destIndex = root.panel.slidesView.count - 1;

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
                    let maxIndicatorY = root.panel.slidesView.contentHeight - root.insertionIndicator.height;
                    if (indicatorY > maxIndicatorY) indicatorY = maxIndicatorY;

                    root.insertionIndicator.y = indicatorY;
                    // ensure width follows view width (in case of resize while dragging)
                    root.insertionIndicator.width = root.panel.slidesView.width;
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
                if (destIndex > root.panel.slidesView.count - 1) destIndex = root.panel.slidesView.count - 1;

                // If dragged down, insert AFTER destIndex; if up, insert BEFORE destIndex.
                var finalDest = (root.y > root.originalY) ? (destIndex) : destIndex;

                // clamp finalDest to valid range (last valid index is count-1)
                if (finalDest < 0) finalDest = 0;
                if (finalDest > root.panel.slidesView.count - 1) finalDest = root.panel.slidesView.count - 1;

                CPlay.slides.moveSlide(root.index, finalDest);

                // remove transient indicator after move
                if (root.insertionIndicator) {
                    root.insertionIndicator.destroy();
                    root.insertionIndicator = null;
                }
            }
        }
    }

    onClicked: {
        root.panel.hostWindow.removeShortcutTarget = "slide";
        if (root.panel.handleMarkClick(root.index))
            return;
        root.panel.slidesView.currentIndex = root.index;
        CPlay.slides.slideToPaste = root.index;
    }
    onDoubleClicked: triggerSlide()

    function triggerSlide() {
        root.panel.slidesView.currentIndex = root.index;
        CPlay.slides.slideFadeTime = PresentationSettings.fadeDurationToNextSlide;
        CPlay.slides.triggeredSlideIdx = root.index;
    }

    // Per-slide timeline window (created lazily)
    SlideTimeline {
        id: slideTimelineWindow
        slideIndex: root.index
        animationPaneLoader: animationPaneLoaderItem
    }

    // Per-slide animation pane, created on first use
    Loader {
        id: animationPaneLoaderItem
        active: false
        sourceComponent: LayerEffectsPane {
            slideIndex: root.index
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
        visible: (CPlay.slides.slide(root.index).hasTimeline || root.panel.slidesView.currentIndex === root.index) && CPlay.slides.slide(root.index) !== null
                 && CPlay.slides.slide(root.index).hasTimeline !== undefined
        anchors.rightMargin: visibilityToggle.width
                             + (slideLockButton.visible ? slideLockButton.width + slideLockButton.anchors.rightMargin : 0)
                             + (slideLockCountLabel.visible ? slideLockCountLabel.width : 0)
        anchors.bottomMargin: -3
        anchors.bottom: parent.bottom
        anchors.right: parent.right
        icon.name: "chronometer"
        icon.color: (CPlay.slides.slide(root.index) && CPlay.slides.slide(root.index).hasTimeline) ? "lime" : "gray"
        icon.width: 20
        icon.height: 20

        onClicked: {
            WindowHelpers.showWindow(slideTimelineWindow);
        }

        ToolTip {
            text: qsTr("Open slide timeline")
        }
    }
}
