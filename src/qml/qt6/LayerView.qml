/*
 * SPDX-FileCopyrightText:
 * 2024-2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Window
import QtQuick.Layouts
import QtQuick.Controls
import Qt5Compat.GraphicalEffects
import Qt.labs.platform as Platform

import org.kde.kirigami as Kirigami
import org.ctoolbox.cplay
import "Components/WindowHelpers.js" as WindowHelpers

Kirigami.ApplicationWindow {
    id: layerWindow

    required property Main hostWindow

    readonly property alias layerItem: layerViewItem
    property var roiEdit: undefined
    property var selection: undefined
    property var pdfPage: undefined
    property var mediaControls: undefined
    property var audioControls: undefined
    property var streamControls: undefined
    property var textControls: undefined
    property var qrCodeControls: undefined
    property var flipYControls: undefined
    property var webrtcControls: undefined
    // Duplicates have their own fade controls in the layer list, which replace the layer's.
    readonly property bool duplicateMode: layerViewItem.layerIdx >= 0 && layerViewItem.layerTextureDivisionMode === 3

    // Opens the Effects pane locked to the layer shown here (also used from the layer list).
    function openEffectsPane() {
        layerAnimationPaneLoader.open();
    }

    // Plays the layer's entrance (show) or exit effects instead of fading it, when it has them.
    // A selected sublayer has no effects of its own and fades as usual.
    function playLayerAnimation(show) {
        if (layerViewItem.layerIdx < 0 || layerViewItem.layerVisibilityOfSubLayer)
            return false;
        if (!CPlay.slides.selected.playLayerAnimation(layerViewItem.layerIdx, show))
            return false;
        CPlay.slides.needsSync = true;
        return true;
    }

    function createRoiComponents() {
        if (!selection) {
            selection = selectionComponent.createObject(layerViewItem, {
                "x": layerViewItem.roiOffset.x,
                "y": layerViewItem.roiOffset.y,
                "width": layerViewItem.roiSize.width,
                "height": layerViewItem.roiSize.height
            });
        }
        if (!roiEdit) {
            roiEdit = roiEditComponent.createObject(layerViewItem);
        }
    }
    function destroyRoiComponents() {
        if (selection) {
            selection.destroy();
            selection = undefined;
        }
        if (roiEdit) {
            roiEdit.destroy();
            roiEdit = undefined;
        }
    }

    // Shows the grid mode and region of interest of the layer in the controls that do not follow
    // them by themselves: when another layer is selected, and after an undo.
    function syncPlacementControls() {
        for (let gm = 0; gm < gridModeForLayerList.count; ++gm) {
            if (gridModeForLayerList.get(gm).value === layerViewItem.layerGridMode) {
                gridModeForLayer.currentIndex = gm;
                break;
            }
        }
        roiButton.checked = layerViewItem.layerRoiEnabled;
        if (layerViewItem.layerRoiEnabled) {
            createRoiComponents();
        } else {
            destroyRoiComponents();
        }
    }

    function createPageComponents() {
        if (!pdfPage) {
            pdfPage = pdfPageComponent.createObject(layerViewItem);
        }
    }
    function destroyPageComponents() {
        if (pdfPage) {
            pdfPage.destroy();
            pdfPage = undefined;
        }
    }

    function createMediaComponents() {
        if (!mediaControls) {
            mediaControls = mediaComponent.createObject(layerViewItem);
        }
    }
    function destroyMediaComponents() {
        if (mediaControls) {
            mediaControls.destroy();
            mediaControls = undefined;
        }
    }

    function createStreamComponents() {
        if (!streamControls) {
            streamControls = streamComponent.createObject(layerViewItem);
        }
    }
    function destroyStreamComponents() {
        if (streamControls) {
            streamControls.destroy();
            streamControls = undefined;
        }
    }

    function createTextComponents() {
        if (!textControls) {
            textControls = textComponent.createObject(layerViewItem);
        }
    }
    function destroyTextComponents() {
        if (textControls) {
            textControls.destroy();
            textControls = undefined;
        }
    }

    function createAudioComponents() {
        if (!audioControls) {
            audioControls = audioComponent.createObject(layerViewItem);
        }
    }
    function destroyAudioComponents() {
        if (audioControls) {
            audioControls.destroy();
            audioControls = undefined;
        }
    }

    function createQRCodeComponents() {
        if (!qrCodeControls) {
            qrCodeControls = qrCodeComponent.createObject(layerViewItem);
        }
    }
    function destroyQRCodeComponents() {
        if (qrCodeControls) {
            qrCodeControls.destroy();
            qrCodeControls = undefined;
        }
    }
    function createFlipYComponents() {
        if (!flipYControls) {
            flipYControls = flipYComponent.createObject(layerViewItem);
        }
    }
    function destroyFlipYComponents() {
        if (flipYControls) {
            flipYControls.destroy();
            flipYControls = undefined;
        }
    }

    function createWebrtcComponents() {
        if (!webrtcControls) {
            webrtcControls = webrtcComponent.createObject(layerViewItem);
        }
    }
    function destroyWebrtcComponents() {
        if (webrtcControls) {
            webrtcControls.destroy();
            webrtcControls = undefined;
        }
    }

    color: Kirigami.Theme.alternateBackgroundColor
    height: 630
    // Never narrower than the toolbar, which is centred and would otherwise clip buttons on
    // both sides (its button set depends on the layer type).
    minimumWidth: Math.max(1280, toolBarLayerView.implicitWidth + 2 * Kirigami.Units.largeSpacing)
    title: qsTr("")
    visible: false
    width: 1440

    Component.onCompleted: {
        if (layerWindow.hostWindow.x > width) {
            x = layerWindow.hostWindow.x - width;
        } else {
            x = Screen.width / 2 - (width / 2);
        }
        y = Screen.height / 2 - (height / 2);
    }
    onClosing: {
        destroyRoiComponents();
        destroyPageComponents();
        destroyAudioComponents();
        destroyMediaComponents();
        destroyStreamComponents();
        destroyQRCodeComponents();
        destroyFlipYComponents();
        destroyWebrtcComponents();
    }
    onVisibilityChanged: {
        if (visible) {
            if(layerViewItem.layerIdx !== -1){
                if (layerViewItem.layerRoiEnabled) {
                    createRoiComponents();
                }
                if (layerViewItem.layerTypeName === "PDF") {
                    createPageComponents();
                }
                else if (layerViewItem.layerTypeName === "Video" 
                        || layerViewItem.layerTypeName === "Audio"
                        || layerViewItem.layerTypeName === "YouTube") {
                    createAudioComponents();
                    createMediaComponents();
                }
                else if (layerViewItem.layerTypeName === "Stream") {
                    createAudioComponents();
                    createStreamComponents();
                    createFlipYComponents();
                }
                else if (layerViewItem.layerTypeName === "NDI") {
                    createAudioComponents();
                    createFlipYComponents();
                }
                else if (layerViewItem.layerTypeName === "OMT") {
                    createAudioComponents();
                    createFlipYComponents();
                }
                else if (layerViewItem.layerTypeName === "Spout") {
                    createFlipYComponents();
                }
                else if (layerViewItem.layerTypeName === "Capture") {
                    if (layerViewItem.layerHasAudio) {
                        createAudioComponents();
                    } else {
                        destroyAudioComponents();
                    }
                }
                else if (layerViewItem.layerTypeName === "WebRTC") {
                    createWebrtcComponents();
                    createFlipYComponents();
                    // The stream's audio is optional: only show the volume controls when
                    // the layer reports audio through BaseLayer::hasAudio().
                    if (layerViewItem.layerHasAudio) {
                        createAudioComponents();
                    } else {
                        destroyAudioComponents();
                    }
                }
                else if (layerViewItem.layerTypeName === "Text") {
                    createTextComponents();
                }
                if (layerViewItem.layerSupportsTextureDivision) {
                    createQRCodeComponents();
                }
                else {
                    destroyQRCodeComponents();
                }
            }
            else {
                destroyRoiComponents();
                destroyPageComponents();
                destroyAudioComponents();
                destroyMediaComponents();
                destroyStreamComponents();
                destroyTextComponents();
                destroyQRCodeComponents();
                destroyFlipYComponents();
                destroyWebrtcComponents();
            }
        }
    }

    Connections {
        function onLayerAnimationFinished(layerIdx) {
            if (layerIdx !== layerViewItem.layerIdx)
                return;
            layerViewItem.refreshValues();
            visibilitySlider.syncValue(layerViewItem.layerVisibility);
        }
        // While the layer animates, the slider follows the animation instead of the opacity.
        function onLayerAnimationProgressChanged(layerIdx, progress) {
            if (layerIdx === layerViewItem.layerIdx && !layerViewItem.layerVisibilityOfSubLayer)
                visibilitySlider.syncValue(progress);
        }

        target: CPlay.slides.selected
    }

    // Effects pane locked to the layer shown here, created on first use
    Loader {
        id: layerAnimationPaneLoader
        active: false
        sourceComponent: LayerEffectsPane {
            slideIndex: CPlay.slides.selectedSlideIdx
            layerFilter: layerViewItem.layerIdx
            layerView: layerViewItem
        }
        function open() {
            active = true;
            WindowHelpers.showWindow(item);
        }
    }

    Platform.ColorDialog {
        id: textColorDialog
        color: layerViewItem.layerTextFontColor
        onAccepted: {
            layerViewItem.layerTextFontColor = color;
        }
    }

    ToolBar {
        id: toolBarEmptyLeft

        anchors.left: parent.left
        anchors.right: toolBarLayerView.left
        visible: layerViewItem.layerIdx !== -1
    }
    ToolBar {
        id: toolBarLayerView

        anchors.horizontalCenter: parent.horizontalCenter
        visible: layerViewItem.layerIdx !== -1

        Row {
            RowLayout {
                id: layerHeaderRow

                Item {
                    Layout.fillHeight: true
                    Layout.fillWidth: true
                }
                Label {
                    Layout.alignment: Qt.AlignRight
                    text: qsTr("Stereo:")
                    enabled: stereoscopicModeForLayer.enabled
                }
                ComboBox {
                    id: stereoscopicModeForLayer

                    focusPolicy: Qt.NoFocus
                    textRole: "mode"
                    // A shader draws one picture, for both eyes.
                    enabled: layerViewItem.layerTypeName !== "Audio" && layerViewItem.layerTypeName !== "Shader"

                    model: ListModel {
                        id: stereoscopicModeForLayerList

                        ListElement {
                            mode: "2D (mono)"
                            value: 0
                        }
                        ListElement {
                            mode: "3D (side-by-side)"
                            value: 1
                        }
                        ListElement {
                            mode: "3D (top-bottom)"
                            value: 2
                        }
                        ListElement {
                            mode: "3D (top-bottom+flip)"
                            value: 3
                        }
                    }

                    Component.onCompleted: {}
                    onActivated: function(index) {
                        layerViewItem.layerStereoMode = model.get(index).value;
                    }
                }
                Label {
                    Layout.alignment: Qt.AlignRight
                    text: qsTr("Eyes:")
                    enabled: layerViewItem.layerTypeName !== "Audio"
                }   
                ComboBox {
                    id: eyeModeForLayer

                    focusPolicy: Qt.NoFocus
                    textRole: "mode"
                    enabled: layerViewItem.layerTypeName !== "Audio"

                    model: ListModel {
                        id: eyeModeForLayerList

                        ListElement {
                            mode: "Both"
                            value: 0
                        }
                        ListElement {
                            mode: "Left Only"
                            value: 1
                        }
                        ListElement {
                            mode: "Right Only"
                            value: 2
                        }
                    }

                    Component.onCompleted: {}
                    onActivated: function(index) {
                        layerViewItem.layerEyeMode = model.get(index).value;
                    }
                }
                Label {
                    Layout.alignment: Qt.AlignRight
                    text: qsTr("Grid:")
                    enabled: layerViewItem.layerTypeName !== "Audio"
                }
                ComboBox {
                    id: gridModeForLayer

                    Layout.fillWidth: true
                    focusPolicy: Qt.NoFocus
                    textRole: "mode"
                    // An effect is drawn on the grid of each of its layers.
                    enabled: layerViewItem.layerTypeName !== "Audio" && !layerViewItem.layerShaderEffect

                    model: ListModel {
                        id: gridModeForLayerList

                        ListElement {
                            mode: "None/Pre-split"
                            value: 0
                        }
                        ListElement {
                            mode: "Plane/Flat"
                            value: 1
                        }
                        ListElement {
                            mode: "Dome"
                            value: 2
                        }
                        ListElement {
                            mode: "Sphere EQR"
                            value: 3
                        }
                        ListElement {
                            mode: "Sphere EAC"
                            value: 4
                        }
                    }

                    Component.onCompleted: {}
                    onActivated: function(index) {
                        layerViewItem.layerGridMode = model.get(index).value;
                    }
                }
                ToolButton {
                    id: configureGridParameters

                    checkable: true
                    checked: layerWindow.hostWindow.layerGrid.visible
                    enabled: layerViewItem.layerTypeName !== "Audio"
                    focusPolicy: Qt.NoFocus
                    icon.name: "configure"

                    onClicked: {
                        WindowHelpers.toggleWindowFromButton(configureGridParameters, layerWindow.hostWindow.layerGrid);
                    }

                    ToolTip {
                        text: qsTr("Configure Grid Parameters")
                    }
                }

                PropertyAnimation {
                    id: visibility_fade_out_animation

                    duration: PlaybackSettings.fadeDuration
                    property: "layerVisibility"
                    target: layerViewItem
                    to: 0
                }
                ToolButton {
                    id: fade_image_out

                    // Duplicates are faded one by one in the layer list instead.
                    visible: !layerWindow.duplicateMode
                    enabled: layerViewItem.layerVisibility !== 0
                    focusPolicy: Qt.NoFocus
                    icon.name: "view-hidden"

                    onClicked: {
                        if (!visibility_fade_out_animation.running && !layerWindow.playLayerAnimation(false)) {
                            visibility_fade_out_animation.start();
                        }
                    }
                }
                VisibilitySlider {
                    id: visibilitySlider

                    // Model refreshes must not write back while the selected layer changes.
                    property bool syncingValue: false
                    function syncValue(newValue) {
                        syncingValue = true;
                        value = newValue;
                        syncingValue = false;
                    }

                    overlayLabel: qsTr("Layer visibility: ")
                    implicitWidth: 180
                    visible: !layerWindow.duplicateMode
                    maximumValue: layerViewItem.layerVisibilityMaximum
                    maximumLocked: layerViewItem.layerVisibilityLocked

                    onMoved: {
                        if (!syncingValue && layerViewItem.layerIdx >= 0) {
                            // A layer with entrance/exit effects scrubs through them instead of fading.
                            if (layerViewItem.layerVisibilityOfSubLayer
                                    || !CPlay.slides.selected.scrubLayerAnimation(layerViewItem.layerIdx, Math.round(value)))
                                layerViewItem.layerVisibility = value.toFixed(0);
                            CPlay.slides.needsSync = true;
                        }
                    }
                    Component.onCompleted: {
                        visibilitySlider.syncValue(layerViewItem.layerVisibility);
                    }
                }
                ToolButton {
                    id: visibilityLockButton

                    visible: !layerWindow.duplicateMode
                    enabled: layerViewItem.layerIdx >= 0
                    checkable: true
                    checked: layerViewItem.layerVisibilityLocked
                    focusPolicy: Qt.NoFocus
                    icon.name: checked ? "lock" : "unlock"
                    Accessible.name: qsTr("Lock maximum layer visibility")
                    ToolTip.text: checked
                                  ? qsTr("Maximum visibility locked at %1%. Click to restore the full range.").arg(layerViewItem.layerVisibilityMaximum)
                                  : qsTr("Use the current visibility as this layer's maximum")
                    ToolTip.visible: hovered

                    onClicked: {
                        const lockMaximum = checked;
                        const maximum = Math.round(visibilitySlider.value);
                        visibility_fade_in_animation.stop();
                        visibility_fade_out_animation.stop();
                        if (!layerViewItem.layerVisibilityLocked) {
                            // The slider may currently represent entrance/exit progress.
                            // Finish that pose, then lock the percentage the user chose.
                            if (!layerViewItem.layerVisibilityOfSubLayer)
                                CPlay.slides.selected.scrubLayerAnimation(layerViewItem.layerIdx, layerViewItem.layerVisibilityMaximum);
                            layerViewItem.layerVisibility = maximum;
                        }
                        layerViewItem.layerVisibilityLocked = lockMaximum;
                        CPlay.slides.needsSync = true;
                    }
                }
                PropertyAnimation {
                    id: visibility_fade_in_animation

                    duration: PlaybackSettings.fadeDuration
                    property: "layerVisibility"
                    target: layerViewItem
                    to: layerViewItem.layerVisibilityMaximum
                }
                ToolButton {
                    id: fade_image_in

                    visible: !layerWindow.duplicateMode
                    enabled: layerViewItem.layerVisibility < layerViewItem.layerVisibilityMaximum
                    focusPolicy: Qt.NoFocus
                    icon.name: "view-visible"

                    onClicked: {
                        if (!visibility_fade_in_animation.running && !layerWindow.playLayerAnimation(true)) {
                            visibility_fade_in_animation.start();
                        }
                    }
                }
                ToolButton {
                    id: animationButton

                    // Bumped when the slide's effects change, so the bindings below re-evaluate.
                    property int revision: 0
                    readonly property bool hasEntranceExit: {
                        var _r = revision;
                        return layerViewItem.layerIdx >= 0
                               && CPlay.slides.selected.layerHasEffects(layerViewItem.layerIdx);
                    }
                    readonly property bool hasPostEffects: {
                        var _r = revision;
                        return layerViewItem.layerIdx >= 0
                               && CPlay.slides.selected.layerHasPostEffects(layerViewItem.layerIdx);
                    }

                    enabled: {
                        var _r = revision;
                        return layerViewItem.layerIdx >= 0
                               && CPlay.slides.selected.layerSupportsAnimation(layerViewItem.layerIdx);
                    }
                    focusPolicy: Qt.NoFocus
                    // Yellow: entrance/exit, blue: post process, purple: both, crimson: none.
                    icon.color: hasEntranceExit && hasPostEffects ? "mediumpurple"
                              : hasEntranceExit ? "yellow"
                              : hasPostEffects ? "dodgerblue"
                              : "crimson"
                    icon.name: "rating"
                    text: qsTr("Effects")

                    onClicked: layerAnimationPaneLoader.open()

                    Connections {
                        target: CPlay.slides.selected
                        function onTimelineChanged() { animationButton.revision++; }
                        function onLayersModelChanged() { animationButton.revision++; }
                        function onPostEffectsChanged() { animationButton.revision++; }
                    }
                    Connections {
                        target: layerViewItem
                        function onLayerChanged() { animationButton.revision++; }
                    }

                    ToolTip {
                        text: animationButton.enabled
                              ? qsTr("Effects of this layer. Entrance and exit effects play when the slide is triggered and left (with or without a slide timeline), and when the layer is shown or hidden on its own. Post process effects (chroma key, color correction, ...) are always applied to its image.")
                              : qsTr("Effects are available for layers with an image")
                    }
                }
                ToolButton {
                    id: roiButton

                    checkable: true
                    checked: layerViewItem.layerRoiEnabled
                    enabled: layerViewItem.layerTypeName !== "Audio"
                    focusPolicy: Qt.NoFocus
                    icon.color: (checked ? "lime" : "crimson")
                    icon.name: "trim-to-selection"
                    text: qsTr("ROI")

                    onClicked: {
                        layerViewItem.layerRoiEnabled = checked;
                        if (checked) {
                            layerWindow.createRoiComponents();
                        } else {
                            layerWindow.destroyRoiComponents();
                        }
                    }

                    ToolTip {
                        text: qsTr("Region of interest")
                    }
                }
                

                ToolButton {
                    id: shaderControlsButton

                    checkable: true
                    checked: true
                    visible: layerViewItem.layerTypeName === "Shader"
                    focusPolicy: Qt.NoFocus
                    icon.name: "settings-configure"
                    text: qsTr("Shader")

                    ToolTip {
                        text: qsTr("Show the parameters of the shader, what it is used for, and how it follows the sound")
                    }
                }

                // Web layers: use the page with mouse and keyboard through this preview.
                ToolButton {
                    id: webInteractButton

                    checkable: true
                    checked: layerViewItem.webInteractActive
                    visible: layerViewItem.layerTypeName === "Web"
                    focusPolicy: Qt.NoFocus
                    icon.name: "input-mouse"
                    icon.color: checked ? "lime" : Kirigami.Theme.textColor
                    text: qsTr("Interact")

                    onClicked: layerViewItem.webInteractActive = checked

                    ToolTip {
                        text: qsTr("Use the web page with the mouse and keyboard in this preview (Esc stops). With Node stream the nodes show the result; nodes that render the page themselves get the same input. Keys the page does not use run C-Play's shortcuts.")
                    }
                }
                ToolButton {
                    visible: layerViewItem.layerTypeName === "Web"
                    focusPolicy: Qt.NoFocus
                    icon.name: "view-refresh"

                    onClicked: layerViewItem.reloadWebPage()

                    ToolTip {
                        text: qsTr("Reload the web page")
                    }
                }
                // Pages with their own steps (e.g. a web presentation) take the slide steps first.
                ComboBox {
                    id: webSlideStepKeysComboBox

                    visible: layerViewItem.layerTypeName === "Web"
                    focusPolicy: Qt.NoFocus
                    model: [qsTr("Slide keys: off"), qsTr("Slide keys: ← →"), qsTr("Slide keys: PgUp PgDn"), qsTr("Slide keys: ↑ ↓")]
                    currentIndex: layerViewItem.layerWebSlideStepKeys

                    onActivated: index => {
                        layerViewItem.layerWebSlideStepKeys = index;
                        currentIndex = Qt.binding(() => layerViewItem.layerWebSlideStepKeys);
                    }

                    ToolTip.visible: hovered
                    ToolTip.text: qsTr("When on, stepping to the next or previous slide (keys, clicker, presenter or remote) first sends this key to the page. The slide only changes when the page does not use the key, so a page with its own steps goes through them first. Alt+Right / Alt+Left step the slide without asking the page. A page can also step the slide itself by calling window.cplay.next() or window.cplay.previous() (while it is shown on the current slide).")
                }

                // Nodes that render the page themselves (Node stream off) keep its timing in step.
                ToolButton {
                    id: webSyncTimingButton

                    visible: layerViewItem.layerTypeName === "Web" && !layerViewItem.layerNodeStreamOutputEnabled
                    checkable: true
                    checked: layerViewItem.layerWebSyncTiming
                    focusPolicy: Qt.NoFocus
                    icon.name: "chronometer"
                    text: qsTr("Sync timing")

                    onToggled: {
                        layerViewItem.layerWebSyncTiming = checked;
                        checked = Qt.binding(() => layerViewItem.layerWebSyncTiming);
                    }

                    ToolTip.visible: hovered
                    ToolTip.text: qsTr("With Node stream off every node renders its own copy of the page. When on, the copies are kept in step even if the page was not written for C-Play: the page's clock (performance.now, requestAnimationFrame, Date.now) runs on C-Play's shared clock and starts on every node at the same moment, a little after the master has loaded the page; random numbers are the same on every node; video, audio, CSS animations and the scroll position follow the master. Close for most animated pages (within about a frame); a node that loads the page later joins it running. Timers, web workers, iframes and data the page fetches itself are not synced. Changing it reloads the page. Pages using window.cplay sync themselves either way.")
                }

                ToolButton {
                    id: nodeStreamButton

                    checkable: true
                    checked: layerViewItem.layerNodeStreamOutputEnabled
                    // With "Nodes only" the master has no source texture to stream.
                    enabled: layerViewItem.layerTypeName !== "Audio"
                        && !(layerViewItem.layerReceiveOnNodesOnly && !layerViewItem.layerExistOnMasterOnly)
                    visible: layerViewItem.layerNodeStreamAvailable
                    focusPolicy: Qt.NoFocus
                    icon.color: (!layerViewItem.layerNodeStreamOutputEnabled ? "crimson" : (layerViewItem.layerNodeStreamSending ? "lime" : "orange"))
                    icon.name: "network-wired"
                    text: qsTr("Nodes")

                    onClicked: {
                        layerViewItem.layerNodeStreamOutputEnabled = checked;
                        CPlay.slides.needsSync = true;
                    }

                    ToolTip {
                        readonly property bool canStreamAudio: layerViewItem.layerTypeName === "Video"
                                                               || layerViewItem.layerTypeName === "YouTube"
                        readonly property string audioHint: !canStreamAudio ? ""
                            : (AudioSettings.enableAudioOnNodes
                               ? qsTr("\nThe master sends the selected audio track to the nodes’ live layer output.")
                               : qsTr("\nFor sound on the nodes, enable Nodes / Clients in Settings → Audio."))
                        text: (layerViewItem.layerNodeStreamOutputEnabled
                            ? (layerViewItem.layerNodeStreamUseNdi
                                ? qsTr("Streaming the layer texture to the nodes as NDI source %1").arg(layerViewItem.layerNodeStreamNdiName)
                                : qsTr("Streaming the layer texture to the nodes on %1").arg(layerViewItem.layerNodeStreamAddress))
                            : qsTr("Stream this layer from the master so only the master opens the source.")) + audioHint
                    }
                }
                ToolButton {
                    id: nodeStreamOptionsButton

                    enabled: nodeStreamButton.enabled
                    visible: layerViewItem.layerNodeStreamAvailable
                    focusPolicy: Qt.NoFocus
                    icon.name: "configure"

                    onClicked: nodeStreamPopup.open()

                    ToolTip {
                        text: qsTr("Options for streaming to the nodes")
                    }

                    Popup {
                        id: nodeStreamPopup

                        // The button sits at the right end of the toolbar, so open to its left.
                        x: nodeStreamOptionsButton.width - width
                        y: nodeStreamOptionsButton.height
                        padding: Kirigami.Units.largeSpacing

                        GridLayout {
                            columns: 2

                            CheckBox {
                                visible: CPlay.hasNdi && CPlay.hasNodeStream
                                Layout.columnSpan: 2
                                checked: layerViewItem.layerNodeStreamUseNdi
                                text: qsTr("Prefer NDI (instead of UDP multicast)")

                                onCheckedChanged: {
                                    if (checked !== layerViewItem.layerNodeStreamUseNdi) {
                                        layerViewItem.layerNodeStreamUseNdi = checked;
                                        CPlay.slides.needsSync = true;
                                    }
                                }

                                ToolTip.visible: hovered
                                ToolTip.text: qsTr("Stream this layer to the nodes as an NDI source, received by an automatically created NDI layer. The UDP-only options below then don't apply. Unchecking this to match the global preference lets the layer follow the global setting again.")
                            }

                            Label {
                                visible: CPlay.hasNdi && CPlay.hasNodeStream && layerViewItem.layerNodeStreamUseNdi
                                Layout.alignment: Qt.AlignRight
                                text: qsTr("NDI source:")
                            }
                            Label {
                                visible: CPlay.hasNdi && CPlay.hasNodeStream && layerViewItem.layerNodeStreamUseNdi
                                text: layerViewItem.layerNodeStreamNdiName
                            }

                            Label {
                                Layout.alignment: Qt.AlignRight
                                enabled: !layerViewItem.layerNodeStreamUseNdi
                                text: qsTr("Compression:")
                            }
                            ComboBox {
                                Layout.fillWidth: true
                                enabled: !layerViewItem.layerNodeStreamUseNdi
                                model: [qsTr("Auto (BC1, or BC3 with alpha)"), qsTr("BC1 (RGB, smallest)"), qsTr("BC3 (RGBA)"), qsTr("BC7 (RGBA, best quality)")]
                                currentIndex: layerViewItem.layerNodeStreamFormat

                                onActivated: index => {
                                    layerViewItem.layerNodeStreamFormat = index;
                                }
                            }

                            Label {
                                Layout.alignment: Qt.AlignRight
                                enabled: !layerViewItem.layerNodeStreamUseNdi
                                text: qsTr("Sync:")
                            }
                            ComboBox {
                                Layout.fillWidth: true
                                enabled: !layerViewItem.layerNodeStreamUseNdi
                                model: [qsTr("Frame-locked to the master"), qsTr("Immediate (lowest latency)")]
                                currentIndex: layerViewItem.layerNodeStreamSyncMode

                                onActivated: index => {
                                    layerViewItem.layerNodeStreamSyncMode = index;
                                    CPlay.slides.needsSync = true;
                                }
                            }

                            Label {
                                Layout.alignment: Qt.AlignRight
                                enabled: !layerViewItem.layerNodeStreamUseNdi
                                text: qsTr("Max frame rate:")
                            }
                            DeferredSpinBox {
                                editable: true
                                enabled: !layerViewItem.layerNodeStreamUseNdi
                                from: 0
                                to: 240
                                value: layerViewItem.layerNodeStreamMaxFps

                                onValueModified: {
                                    layerViewItem.layerNodeStreamMaxFps = value;
                                }

                                ToolTip.visible: hovered
                                ToolTip.text: qsTr("0 sends every rendered frame")
                            }

                            Label {
                                Layout.alignment: Qt.AlignRight
                                enabled: !layerViewItem.layerNodeStreamUseNdi
                                text: qsTr("Multicast group:")
                            }
                            TextField {
                                Layout.fillWidth: true
                                enabled: !layerViewItem.layerNodeStreamUseNdi
                                placeholderText: qsTr("Automatic")
                                text: layerViewItem.layerNodeStreamGroup

                                onEditingFinished: {
                                    layerViewItem.layerNodeStreamGroup = text;
                                    CPlay.slides.needsSync = true;
                                }
                            }

                            Label {
                                Layout.alignment: Qt.AlignRight
                                enabled: !layerViewItem.layerNodeStreamUseNdi
                                text: qsTr("Port:")
                            }
                            DeferredSpinBox {
                                editable: true
                                enabled: !layerViewItem.layerNodeStreamUseNdi
                                from: 0
                                to: 65535
                                value: layerViewItem.layerNodeStreamPort

                                onValueModified: {
                                    layerViewItem.layerNodeStreamPort = value;
                                    CPlay.slides.needsSync = true;
                                }

                                ToolTip.visible: hovered
                                ToolTip.text: qsTr("0 uses the port from the settings")
                            }

                            Label {
                                Layout.alignment: Qt.AlignRight
                                visible: !layerViewItem.layerNodeStreamUseNdi
                                text: qsTr("Address:")
                            }
                            Label {
                                visible: !layerViewItem.layerNodeStreamUseNdi
                                text: layerViewItem.layerNodeStreamAddress
                            }
                        }
                    }
                }
                ToolButton {
                    id: masterOnlyButton

                    checkable: true
                    checked: layerViewItem.layerExistOnMasterOnly
                    // While the layer texture is streamed from the master, the layer always
                    // exists on the nodes as a stream receiver, so this has no effect.
                    enabled: !layerViewItem.layerNodeStreamOutputEnabled
                    focusPolicy: Qt.NoFocus
                    icon.color: layerViewItem.layerExistOnMasterOnly ? "orange" : "lime"
                    icon.name: layerViewItem.layerExistOnMasterOnly ? "network-disconnect" : "network-connect"
                    text: qsTr("Sync")

                    onClicked: {
                        layerViewItem.layerExistOnMasterOnly = checked;
                        CPlay.slides.needsSync = true;
                    }

                    ToolTip {
                        text: !enabled ? qsTr("The layer texture is streamed from the master, so this layer always exists on the nodes") : (layerViewItem.layerExistOnMasterOnly ? qsTr("Layer exists on the master only, it is not synced to the nodes") : qsTr("Layer is synced to the nodes"))
                    }
                }
                ToolButton {
                    id: receiveOnNodesOnlyButton

                    checkable: true
                    checked: layerViewItem.layerReceiveOnNodesOnly
                    // Without the layer on the nodes, nothing would receive the source.
                    enabled: !layerViewItem.layerExistOnMasterOnly
                    visible: layerViewItem.layerSupportsReceiveOnNodesOnly
                    focusPolicy: Qt.NoFocus
                    icon.color: layerViewItem.layerReceiveOnNodesOnly && enabled ? "orange" : "lime"
                    icon.name: "network-workgroup"
                    text: qsTr("Nodes only")

                    onClicked: {
                        layerViewItem.layerReceiveOnNodesOnly = checked;
                        CPlay.slides.needsSync = true;
                    }

                    ToolTip {
                        text: !receiveOnNodesOnlyButton.enabled
                            ? qsTr("The layer exists on the master only, so the master always receives the source")
                            : (layerViewItem.layerReceiveOnNodesOnly
                                ? qsTr("Only the nodes receive and decode the source. The master shows a placeholder and plays no audio for this layer.")
                                : qsTr("The master and the nodes receive and decode the source. Check to let only the nodes receive it, and show a placeholder on the master."))
                    }
                }
                ToolButton {
                    id: audioToMasterButton

                    // Refreshed while hovered: the state changes without a notification.
                    property string statusText: ""

                    checkable: true
                    checked: layerViewItem.layerAudioToMaster
                    // Only for a layer captured on one node; the master needs the layer to play it.
                    enabled: layerViewItem.layerCaptureTargetNode !== "" && !layerViewItem.layerExistOnMasterOnly
                    visible: layerViewItem.layerSupportsAudioToMaster
                    focusPolicy: Qt.NoFocus
                    icon.color: layerViewItem.layerAudioToMaster && enabled ? "lime" : "crimson"
                    icon.name: "audio-volume-high"
                    text: qsTr("Audio to master")

                    onClicked: {
                        layerViewItem.layerAudioToMaster = checked;
                        CPlay.slides.needsSync = true;
                    }

                    Timer {
                        interval: 500
                        repeat: true
                        running: audioToMasterButton.hovered && layerViewItem.layerAudioToMaster
                        triggeredOnStart: true
                        onTriggered: audioToMasterButton.statusText = layerViewItem.layerAudioToMasterStatus()
                    }

                    ToolTip {
                        text: !audioToMasterButton.enabled
                            ? qsTr("Available when the layer is captured on one node (capture node set) and synced to the nodes")
                            : (layerViewItem.layerAudioToMaster
                                ? qsTr("Node %1 sends the audio it captures to the master, which plays it in sync with the video shown on the node.").arg(layerViewItem.layerCaptureTargetNode)
                                  + (audioToMasterButton.statusText !== "" ? "\n" + audioToMasterButton.statusText : "")
                                : qsTr("Check to send the audio captured on node %1 to the master and play it there, in sync with the video on the node.").arg(layerViewItem.layerCaptureTargetNode))
                    }
                }
                ToolButton {
                    id: ndiOutputButton

                    checkable: true
                    checked: layerViewItem.layerNdiOutputEnabled
                    // While the layer is streamed to the nodes over NDI, it is already
                    // published as an NDI source, so the plain output is not available.
                    enabled: layerViewItem.layerNdiAvailable && layerViewItem.layerTypeName !== "Audio"
                        && !(layerViewItem.layerNodeStreamOutputEnabled && layerViewItem.layerNodeStreamUseNdi)
                    focusPolicy: Qt.NoFocus
                    icon.color: (layerViewItem.layerNodeStreamOutputEnabled && layerViewItem.layerNodeStreamUseNdi)
                        ? (layerViewItem.layerNodeStreamSending ? "lime" : "orange")
                        : (!layerViewItem.layerNdiOutputEnabled ? "crimson" : (layerViewItem.layerNdiSending ? "lime" : "orange"))
                    icon.name: "cloud-upload"
                    text: qsTr("NDI")

                    onClicked: {
                        layerViewItem.layerNdiOutputEnabled = checked;
                    }

                    ToolTip {
                        text: (layerViewItem.layerNodeStreamOutputEnabled && layerViewItem.layerNodeStreamUseNdi)
                            ? qsTr("The layer is streamed to the nodes as NDI source %1").arg(layerViewItem.layerNodeStreamNdiName)
                            : (layerViewItem.layerNdiAvailable ? (layerViewItem.layerNdiOutputEnabled ? qsTr("NDI output on master: %1").arg(layerViewItem.layerNdiSenderName) : qsTr("NDI output for this layer on the master")) : qsTr("Application built without NDI support"))
                    }
                }
            }
        }
    }
    ToolBar {
        id: toolBarEmptyRight

        anchors.left: toolBarLayerView.right
        anchors.right: parent.right
        visible: layerViewItem.layerIdx !== -1
    }
    LayerQtItem {
        id: layerViewItem

        // A Web layer's page gets the mouse and keyboard input of this preview.
        property bool webInteractActive: false

        anchors.top: toolBarLayerView.bottom
        height: parent.height - toolBarLayerView.height
        width: parent.width

        onLayerChanged: webInteractActive = false
        onWebInteractActiveChanged: {
            if (webInteractActive)
                webInteractArea.forceActiveFocus();
            else
                webSetInputFocus(false);
        }

        // Forwards mouse, wheel and keys to the Web layer's page while "Interact" is on. Takes
        // all keys, so the application's shortcuts do not fire while typing into the page.
        MouseArea {
            id: webInteractArea

            anchors.fill: parent
            z: 20
            visible: layerViewItem.webInteractActive && layerViewItem.layerTypeName === "Web"
            hoverEnabled: true
            acceptedButtons: Qt.LeftButton | Qt.RightButton | Qt.MiddleButton
            cursorShape: Qt.ArrowCursor

            onPressed: mouse => {
                forceActiveFocus();
                layerViewItem.webMouseEvent(0, mouse.x, mouse.y, mouse.button, mouse.buttons, mouse.modifiers);
            }
            onReleased: mouse => layerViewItem.webMouseEvent(1, mouse.x, mouse.y, mouse.button, mouse.buttons, mouse.modifiers)
            onPositionChanged: mouse => layerViewItem.webMouseEvent(2, mouse.x, mouse.y, Qt.NoButton, mouse.buttons, mouse.modifiers)
            onWheel: wheel => layerViewItem.webWheelEvent(wheel.x, wheel.y, wheel.angleDelta.x, wheel.angleDelta.y,
                                                          wheel.pixelDelta.x, wheel.pixelDelta.y, wheel.buttons, wheel.modifiers)
            onActiveFocusChanged: {
                if (!activeFocus)
                    layerViewItem.webSetInputFocus(false);
            }

            Keys.onShortcutOverride: event => event.accepted = (event.key !== Qt.Key_Escape)
            Keys.onPressed: event => {
                if (event.key === Qt.Key_Escape)
                    layerViewItem.webInteractActive = false;
                else
                    layerViewItem.webKeyEvent(true, event.key, event.modifiers, event.text, event.isAutoRepeat);
                event.accepted = true;
            }
            Keys.onReleased: event => {
                if (event.key !== Qt.Key_Escape)
                    layerViewItem.webKeyEvent(false, event.key, event.modifiers, event.text, event.isAutoRepeat);
                event.accepted = true;
            }
        }
        Rectangle {
            id: webInteractBanner

            // Second line: what the last key did (used by the page, or passed on to C-Play).
            property string keyFeedback: ""

            anchors.horizontalCenter: parent.horizontalCenter
            anchors.top: parent.top
            anchors.topMargin: 12
            width: webInteractLabel.implicitWidth + 24
            height: webInteractLabel.implicitHeight + 16
            radius: 6
            color: Qt.rgba(0.1, 0.1, 0.1, 0.8)
            visible: webInteractArea.visible
            z: 21

            Label {
                id: webInteractLabel
                anchors.centerIn: parent
                horizontalAlignment: Text.AlignHCenter
                color: webInteractArea.activeFocus ? "lime" : "white"
                text: (webInteractArea.activeFocus ? qsTr("Interacting with the page (Esc stops)")
                                                   : qsTr("Click the page to interact (Esc stops)"))
                      + (webInteractBanner.keyFeedback !== "" ? "\n" + webInteractBanner.keyFeedback : "")
            }
            Timer {
                id: webKeyFeedbackTimer
                interval: 3000
                onTriggered: webInteractBanner.keyFeedback = ""
            }
            Connections {
                target: layerViewItem
                function onWebKeyFeedback(text) {
                    webInteractBanner.keyFeedback = text;
                    webKeyFeedbackTimer.restart();
                }
                // The QML Actions (Actions.qml) do the work of C-Play's shortcuts; actions that
                // have none (connected in C++) are triggered directly.
                function onWebKeyShortcut(actionName) {
                    const action = layerWindow.hostWindow.playerActions.list[actionName + "Action"];
                    // The page already did not use the key: a slide step is not offered to it again.
                    if (action && action.skipWebStep !== undefined)
                        action.skipWebStep = true;
                    if (action)
                        action.trigger();
                    else
                        CPlay.action(actionName).trigger();
                }
            }
        }

        ColumnLayout {
            anchors.centerIn: parent
            width: Math.min(parent.width - 40, 600)
            visible: layerViewItem.layerTypeName === "TCP"
            Label { text: qsTr("TCP command:") }
            ComboBox {
                Layout.fillWidth: true
                model: CPlay.tcpControlManager.commands
                textRole: "name"
                valueRole: "id"
                currentIndex: {
                    var commands = CPlay.tcpControlManager.commands;
                    for (let i = 0; i < commands.length; ++i)
                        if (commands[i].id === layerViewItem.layerTcpCommandId) return i;
                    return -1;
                }
                onActivated: layerViewItem.layerTcpCommandId = currentValue
            }
            Label {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: {
                    var commands = CPlay.tcpControlManager.commands;
                    var servers = CPlay.tcpControlManager.servers;
                    return CPlay.tcpControlManager.commandDescription(layerViewItem.layerTcpCommandId);
                }
            }
            Button { text: qsTr("Trigger"); onClicked: layerViewItem.start() }
            Label {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: CPlay.tcpControlManager.lastError
            }
        }

        // Picks a color for the effects pane (chroma key): press or drag to sample, release to finish.
        MouseArea {
            anchors.fill: parent
            z: 20
            visible: layerViewItem.colorPickActive
            cursorShape: Qt.CrossCursor
            onPressed: mouse => layerViewItem.pickColor(mouse.x, mouse.y)
            onPositionChanged: mouse => {
                if (pressed)
                    layerViewItem.pickColor(mouse.x, mouse.y);
            }
            onReleased: layerViewItem.colorPickActive = false
        }
        Rectangle {
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.top: parent.top
            anchors.topMargin: 12
            width: colorPickLabel.implicitWidth + 24
            height: colorPickLabel.implicitHeight + 16
            radius: 6
            color: Qt.rgba(0.1, 0.1, 0.1, 0.8)
            visible: layerViewItem.colorPickActive
            z: 21

            Label {
                id: colorPickLabel
                anchors.centerIn: parent
                color: "white"
                text: qsTr("Click or drag in the image to pick the color (Esc cancels)")
            }
        }
        Shortcut {
            sequence: "Esc"
            enabled: layerViewItem.colorPickActive
            onActivated: layerViewItem.colorPickActive = false
        }

        Label {
            id: noLayerLabel

            anchors.fill: parent
            font.family: "Helvetica"
            font.pointSize: 18
            horizontalAlignment: Text.AlignHCenter
            text: "Select a layer in the list to view it here..."
            verticalAlignment: Text.AlignVCenter
            visible: layerViewItem.layerIdx === -1
            wrapMode: Text.WordWrap
        }
        // Loader failure overlay (e.g. a bad stream URL, or a YouTube URL on a machine
        // without yt-dlp). The text comes from the layer's load-error state, refreshed
        // by the LayerQtItem poll timer (layerErrorChanged). Styled after the main OSD
        // "Could not play" message. z keeps it above the player controls, which are created
        // dynamically on top of this item and anchored to the same bottom edge.
        Rectangle {
            id: layerErrorOverlay

            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 12
            width: Math.min(layerErrorLabel.implicitWidth + 24, parent.width)
            height: layerErrorLabel.implicitHeight + 16
            radius: 6
            color: Qt.rgba(0.1, 0.1, 0.1, 0.8)
            visible: layerViewItem.layerHasError && layerViewItem.layerIdx !== -1
            z: 10

            Label {
                id: layerErrorLabel

                anchors.centerIn: parent
                width: layerErrorOverlay.width - 24
                color: "crimson"
                font.family: "Helvetica"
                font.pointSize: 12
                horizontalAlignment: Text.AlignHCenter
                text: layerViewItem.layerTypeName === "Shader" ? layerViewItem.layerError
                                                               : qsTr("Could not play: %1").arg(layerViewItem.layerError)
                verticalAlignment: Text.AlignVCenter
                wrapMode: Text.WordWrap
            }
        }
        // Source identifiers for predefined JSON entries, plus local or target-node state.
        Rectangle {
            id: captureStatusOverlay

            anchors.left: parent.left
            anchors.top: parent.top
            anchors.margins: 8
            width: Math.min(captureStatusLabel.implicitWidth + 16, parent.width - 16)
            height: captureStatusLabel.height + 8
            radius: 4
            color: Qt.rgba(0.1, 0.1, 0.1, 0.7)
            visible: layerViewItem.layerIdx !== -1 && captureStatusLabel.text !== ""
            z: 10

            Label {
                id: captureStatusLabel

                anchors.centerIn: parent
                width: parent.width - 16
                font.pointSize: 9
                textFormat: Text.PlainText
                wrapMode: Text.WrapAnywhere
                color: text.indexOf("CPU copy") >= 0 ? Kirigami.Theme.neutralTextColor : "white"
                text: layerViewItem.layerSourceDescription
            }

            MouseArea {
                anchors.fill: parent
                acceptedButtons: Qt.RightButton
                onClicked: (mouse) => sourceIdentifierMenu.popup(mouse.x, mouse.y)

                Menu {
                    id: sourceIdentifierMenu
                    objectName: "layerSourceIdentifierMenu"

                    MenuItem {
                        text: layerViewItem.layerTypeName === "DirectShow"
                            ? qsTr("Copy video device identifier") : qsTr("Copy source identifier")
                        enabled: layerViewItem.layerSourceIdentifier !== ""
                        onTriggered: CPlay.copyToClipboard(layerViewItem.layerSourceIdentifier)
                    }
                    MenuItem {
                        text: qsTr("Copy audio device identifier")
                        visible: layerViewItem.layerTypeName === "DirectShow"
                        enabled: layerViewItem.layerSourceAudioIdentifier !== ""
                        onTriggered: CPlay.copyToClipboard(layerViewItem.layerSourceAudioIdentifier)
                    }
                }
            }
        }
        // File of layers loaded from disk, with a warning when it does not exist on this computer
        // and a button that shows it in the file explorer. Right-click copies the path.
        Rectangle {
            id: layerFileOverlay

            anchors.left: parent.left
            anchors.top: parent.top
            anchors.margins: 8
            width: Math.min(layerFileRow.implicitWidth + 12, parent.width - 16)
            height: layerFileRow.implicitHeight + 4
            radius: 4
            color: Qt.rgba(0.1, 0.1, 0.1, 0.7)
            border.width: layerViewItem.layerFileMissing ? 1 : 0
            border.color: Kirigami.Theme.negativeTextColor
            visible: layerViewItem.layerIdx !== -1 && layerViewItem.layerFilePath !== ""
            z: 10

            MouseArea {
                anchors.fill: parent
                acceptedButtons: Qt.RightButton
                onClicked: (mouse) => layerFileMenu.popup(mouse.x, mouse.y)

                Menu {
                    id: layerFileMenu

                    MenuItem {
                        text: qsTr("Replace Media Source…")
                        enabled: CPlay.slides.selected.layersEnabled
                        onTriggered: layerWindow.hostWindow.layersPanel.replaceMediaSource(layerViewItem.layerIdx, layerWindow)
                    }
                    MenuItem {
                        text: qsTr("Copy file path")
                        onTriggered: CPlay.copyToClipboard(layerViewItem.layerFilePath)
                    }
                    MenuItem {
                        text: layerViewItem.layerFileMissing ? qsTr("Open closest existing folder") : qsTr("Show in file explorer")
                        onTriggered: layerViewItem.showLayerFileInExplorer()
                    }
                }
            }

            RowLayout {
                id: layerFileRow

                anchors.fill: parent
                anchors.leftMargin: 6
                anchors.rightMargin: 2
                spacing: 4

                Kirigami.Icon {
                    source: "dialog-warning"
                    color: Kirigami.Theme.negativeTextColor
                    visible: layerViewItem.layerFileMissing
                    Layout.preferredWidth: Kirigami.Units.iconSizes.small
                    Layout.preferredHeight: Kirigami.Units.iconSizes.small
                }
                Label {
                    Layout.fillWidth: true
                    font.pointSize: 9
                    textFormat: Text.PlainText
                    elide: Text.ElideMiddle
                    color: layerViewItem.layerFileMissing ? Kirigami.Theme.negativeTextColor : "white"
                    text: layerViewItem.layerFileMissing
                          ? qsTr("File not found: %1").arg(layerViewItem.layerFilePath)
                          : layerViewItem.layerFilePath

                    HoverHandler { id: layerFileHover }
                    ToolTip.visible: layerFileHover.hovered
                    ToolTip.delay: 500
                    ToolTip.text: layerViewItem.layerFileMissing
                                  ? qsTr("%1\nThe file does not exist on this computer. Check that the drive or network share is available, or that the file has not been moved or renamed.").arg(layerViewItem.layerFilePath)
                                  : layerViewItem.layerFilePath
                }
                ToolButton {
                    icon.name: "folder-open"
                    icon.width: Kirigami.Units.iconSizes.small
                    icon.height: Kirigami.Units.iconSizes.small
                    padding: 2
                    onClicked: layerViewItem.showLayerFileInExplorer()

                    ToolTip.visible: hovered
                    ToolTip.delay: 500
                    ToolTip.text: layerViewItem.layerFileMissing ? qsTr("Open the closest folder that exists") : qsTr("Show in file explorer")
                }
            }
        }
        Rectangle {
            id: noSignalImageOverlay

            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: 8
            implicitWidth: noSignalImageCheckBox.implicitWidth + 16
            implicitHeight: noSignalImageCheckBox.implicitHeight + 4
            width: implicitWidth
            height: implicitHeight
            radius: 4
            color: Qt.rgba(0.1, 0.1, 0.1, 0.7)
            visible: layerViewItem.layerIdx !== -1
                     && (layerViewItem.layerTypeName === "Capture" || layerViewItem.layerTypeName === "DirectShow")
            z: 10

            CheckBox {
                id: noSignalImageCheckBox

                anchors.centerIn: parent
                focusPolicy: Qt.NoFocus
                text: qsTr("Use no-signal image")
                checked: layerViewItem.layerUseNoSignalImage

                onToggled: layerViewItem.layerUseNoSignalImage = checked

                ToolTip.visible: hovered
                ToolTip.text: qsTr("Show the no-signal image (Settings > Image) while the input has no signal. When off, the layer is not rendered without a signal.")
            }
            Connections {
                function onLayerChanged() {
                    noSignalImageCheckBox.checked = layerViewItem.layerUseNoSignalImage;
                }
                function onLayerValueChanged() {
                    noSignalImageCheckBox.checked = layerViewItem.layerUseNoSignalImage;
                }

                target: layerViewItem
            }
        }
        MouseArea {
            anchors.fill: parent
            visible: layerViewItem.layerIdx !== -1

            onClicked: {}
        }
        // Audio controls of the layers playing through PortAudio (NDI, OMT, DirectShow, capture,
        // WebRTC and mpv layers routed via JACK), on top of the rendered image: the layer's audio
        // mapping options above the optional audio level meter (the small button next to the bar toggles it).
        ColumnLayout {
            id: audioLevelMeterGroup

            visible: (layerViewItem.layerHasAudioLevels || layerViewItem.layerJackAudio) && layerViewItem.layerIdx !== -1
            anchors.left: parent.left
            anchors.bottom: parent.bottom
            anchors.margins: 12
            // Sit above the type-specific controls (e.g. WebRTC URL/auth, layer operation),
            // which are centred at the bottom and would otherwise overlap the audio options.
            anchors.bottomMargin: 12 + Math.max(layerWindow.webrtcControls ? layerWindow.webrtcControls.height : 0,
                                                layerWindow.qrCodeControls ? layerWindow.qrCodeControls.height : 0,
                                                layerWindow.flipYControls ? layerWindow.flipYControls.height : 0)

            // Per layer opt-outs of the audio mapping (up/down mix of the audio settings) and of
            // the spatial mapping on top of it; each is only offered while it is on globally.
            Rectangle {
                visible: AudioSettings.portAudioMixInputToOutput
                implicitWidth: audioMappingColumn.implicitWidth + 12
                implicitHeight: audioMappingColumn.implicitHeight + 8
                radius: 4
                color: Qt.rgba(0.1, 0.1, 0.1, 0.7)

                ColumnLayout {
                    id: audioMappingColumn

                    anchors.centerIn: parent
                    spacing: 0

                    CheckBox {
                        id: audioMappingCheckBox

                        focusPolicy: Qt.NoFocus
                        text: qsTr("Map audio to the output layout (up/down mix)")
                        checked: layerViewItem.layerAudioMapping
                        onToggled: layerViewItem.layerAudioMapping = checked

                        ToolTip.visible: hovered
                        ToolTip.text: qsTr("Mix this layer's audio up or down to the output channels of the audio settings, e.g. 2.0 to 5.1. When off, the source channels play unmixed.")
                    }
                    CheckBox {
                        id: spatialAudioCheckBox

                        visible: CPlay.audioMapping.spatialEnabled
                        enabled: audioMappingCheckBox.checked
                        focusPolicy: Qt.NoFocus
                        text: CPlay.audioMapping.mode === 2 ? qsTr("Follow the spatial mapping (speaker array by distance)")
                                                          : qsTr("Follow the spatial mapping (surround panning)")
                        checked: layerViewItem.layerSpatialAudio
                        onToggled: layerViewItem.layerSpatialAudio = checked

                        ToolTip.visible: hovered
                        ToolTip.text: qsTr("Let the sound follow where this layer is shown (Audio settings > Audio mapping). When off, the layer uses the standard up/down mix.")
                    }
                }
                Connections {
                    function onLayerChanged() {
                        audioMappingCheckBox.checked = layerViewItem.layerAudioMapping;
                        spatialAudioCheckBox.checked = layerViewItem.layerSpatialAudio;
                    }
                    function onLayerValueChanged() {
                        audioMappingCheckBox.checked = layerViewItem.layerAudioMapping;
                        spatialAudioCheckBox.checked = layerViewItem.layerSpatialAudio;
                    }

                    target: layerViewItem
                }
            }
            RowLayout {
                ToolButton {
                    id: showAudioLevelMeter

                    checkable: true
                    checked: false
                    focusPolicy: Qt.NoFocus
                    // Only compute levels in the layer's audio path while the meter is enabled.
                    onCheckedChanged: layerViewItem.layerAudioLevelsEnabled = checked
                    icon.color: (checked ? "lime" : "crimson")
                    icon.name: "audio-volume-high"
                    Layout.alignment: Qt.AlignVCenter

                    ToolTip {
                        text: qsTr("Show the audio level meter for this layer")
                    }
                }
                Rectangle {
                    id: audioLevelMeter

                    visible: showAudioLevelMeter.checked
                    Layout.preferredWidth: 200
                    Layout.preferredHeight: 18
                    radius: 9
                    color: "#66000000"
                    border.color: "#55FFFFFF"
                    border.width: 1

                    Rectangle {
                        id: audioLevelMeterFill

                        anchors.left: parent.left
                        anchors.verticalCenter: parent.verticalCenter
                        width: Math.max(0, layerViewItem.layerAudioLevel) * (audioLevelMeter.width - 4)
                        height: audioLevelMeter.height - 4
                        radius: (audioLevelMeter.height - 4) / 2
                        gradient: Gradient {
                            GradientStop { position: 0.0; color: "#2ECC40" }
                            GradientStop { position: 0.7; color: "#F1C40F" }
                            GradientStop { position: 0.9; color: "#FF851B" }
                            GradientStop { position: 1.0; color: "#CC2A36" }
                        }

                        Behavior on width {
                            NumberAnimation { duration: 80; easing.type: Easing.OutCubic }
                        }
                    }
                    Label {
                        anchors.left: parent.left
                        anchors.leftMargin: 10
                        anchors.verticalCenter: parent.verticalCenter
                        text: layerViewItem.layerAudioLevel > 0.0001
                              ? (20 * Math.log(layerViewItem.layerAudioLevel) / Math.LN10).toFixed(1) + " dB"
                              : "-inf dB"
                        color: "white"
                        font.pointSize: 9
                        style: Text.Outline
                        styleColor: "black"
                    }
                }
            }
        }
        // Parameters, time and texture size of a Shader layer
        Loader {
            anchors.bottom: parent.bottom
            anchors.margins: 8
            anchors.right: parent.right
            anchors.top: parent.top
            active: layerViewItem.layerIdx !== -1 && layerViewItem.layerTypeName === "Shader" && shaderControlsButton.checked
            width: Math.min(Kirigami.Units.gridUnit * 20, parent.width / 2)
            z: 15

            sourceComponent: ShaderControls {
                layerView: layerViewItem
            }
        }
        // Sublayer ROI highlight rectangle
        Rectangle {
            id: subLayerRoiHighlight
            visible: layerViewItem.layerSelectedSubLayer > 0
                     && layerViewItem.layerTextureDivisionMode !== 0
                     && layerViewItem.viewSize.width > 0
                     && layerViewItem.viewSize.height > 0

            color: "#30FFD700"
            border.color: "#CCFFD700"
            border.width: 2

            x: layerViewItem.viewOffset.x + layerViewItem.layerSelectedSubLayerRoi.x * layerViewItem.viewSize.width
            y: layerViewItem.viewOffset.y + layerViewItem.layerSelectedSubLayerRoi.y * layerViewItem.viewSize.height
            width: layerViewItem.layerSelectedSubLayerRoi.width * layerViewItem.viewSize.width
            height: layerViewItem.layerSelectedSubLayerRoi.height * layerViewItem.viewSize.height

            Label {
                anchors.centerIn: parent
                text: layerViewItem.layerSubLayerNames.length > layerViewItem.layerSelectedSubLayer
                      ? layerViewItem.layerSubLayerNames[layerViewItem.layerSelectedSubLayer]
                      : ""
                color: "white"
                font.pointSize: 12
                font.bold: true
                style: Text.Outline
                styleColor: "black"
            }
        }
        Component {
            id: roiEditComponent

            Row {
                anchors.horizontalCenter: parent.horizontalCenter
                topPadding: 60
                visible: layerWindow.selection != undefined

                RowLayout {
                    Label {
                        font.pointSize: 10
                        text: "Region of Interest - Pos X:"
                    }
                    DeferredSpinBox {
                        id: spinX

                        to: layerViewItem.textureSize.width
                        value: layerViewItem.roiTexOffset.x

                        onValueModified: {
                            if (value != layerViewItem.roiTexOffset.x)
                                layerViewItem.roiTexOffset = Qt.point(value, layerViewItem.roiTexOffset.y);
                        }
                    }
                    Label {
                        font.pointSize: 10
                        text: "Pos Y:"
                    }
                    DeferredSpinBox {
                        id: spinY

                        to: layerViewItem.textureSize.height
                        value: layerViewItem.roiTexOffset.y

                        onValueModified: {
                            if (value != layerViewItem.roiTexOffset.y)
                                layerViewItem.roiTexOffset = Qt.point(layerViewItem.roiTexOffset.x, value);
                        }
                    }
                    Label {
                        font.pointSize: 10
                        text: "Width:"
                    }
                    DeferredSpinBox {
                        id: spinW

                        to: layerViewItem.textureSize.width
                        value: layerViewItem.roiTexSize.width

                        onValueModified: {
                            if (value != layerViewItem.roiTexSize.width)
                                layerViewItem.roiTexSize = Qt.size(value, layerViewItem.roiTexSize.height);
                        }
                    }
                    Label {
                        font.pointSize: 10
                        text: "Height:"
                    }
                    DeferredSpinBox {
                        id: spinH

                        to: layerViewItem.textureSize.height
                        value: layerViewItem.roiTexSize.height

                        onValueModified: {
                            if (value != layerViewItem.roiTexSize.height)
                                layerViewItem.roiTexSize = Qt.size(layerViewItem.roiTexSize.width, value);
                        }
                    }
                    Button {
                        icon.name: "edit-reset"
                        text: "Reset"

                        onClicked: {
                            layerViewItem.roiTexOffset = Qt.point(0, 0);
                            layerViewItem.roiTexSize = layerViewItem.textureSize;
                        }

                        ToolTip {
                            text: qsTr("Reset ROI values to full image")
                        }
                    }
                }
                Connections {
                    function onRoiChanged() {
                        spinX.value = layerViewItem.roiTexOffset.x;
                        spinY.value = layerViewItem.roiTexOffset.y;
                        spinW.value = layerViewItem.roiTexSize.width;
                        spinH.value = layerViewItem.roiTexSize.height;
                    }

                    target: layerViewItem
                }
            }
        }
        Component {
            id: selectionComponent

            Rectangle {
                id: selComp

                property int rulersSize: 18

                color: "#354682B4"
                height: layerViewItem.roiSize.height
                width: layerViewItem.roiSize.width
                x: layerViewItem.roiOffset.x
                y: layerViewItem.roiOffset.y

                border {
                    color: "steelblue"
                    width: 2
                }
                Connections {
                    function onRoiChanged() {
                        selComp.x = layerViewItem.roiOffset.x;
                        selComp.y = layerViewItem.roiOffset.y;
                        selComp.width = layerViewItem.roiSize.width;
                        selComp.height = layerViewItem.roiSize.height;
                    }

                    target: layerViewItem
                }
                Rectangle { // Move handle: only the centre drags the ROI, so the rest of the
                            // region lets clicks through to the controls beneath it.
                    id: moveHandle

                    anchors.centerIn: parent
                    border.color: "steelblue"
                    border.width: 2
                    color: dragArea.pressed ? "#d04682B4" : (dragArea.containsMouse ? "#b04682B4" : "#804682B4")
                    height: Math.max(selComp.rulersSize, Math.min(40, selComp.height / 3))
                    radius: 6
                    width: Math.max(selComp.rulersSize, Math.min(40, selComp.width / 3))

                    Kirigami.Icon {
                        anchors.centerIn: parent
                        color: "white"
                        height: width
                        isMask: true
                        source: "transform-move"
                        width: Math.min(parent.width, parent.height) - 8
                    }
                    MouseArea {
                        id: dragArea

                        anchors.fill: parent
                        cursorShape: Qt.SizeAllCursor
                        hoverEnabled: true

                        onPositionChanged: {
                            if (drag.active) {
                                layerViewItem.setRoi(Qt.point(selComp.x, selComp.y), Qt.size(selComp.width, selComp.height));
                            }
                        }

                        drag {
                            axis: Drag.XAndYAxis
                            maximumX: layerViewItem.viewOffset.x + layerViewItem.viewSize.width - selComp.width
                            maximumY: layerViewItem.viewOffset.y + layerViewItem.viewSize.height - selComp.height
                            minimumX: layerViewItem.viewOffset.x
                            minimumY: layerViewItem.viewOffset.y
                            smoothed: true
                            target: selComp
                        }
                    }
                    ToolTip.delay: 500
                    ToolTip.text: qsTr("Drag to move the region of interest")
                    ToolTip.visible: dragArea.containsMouse && !dragArea.pressed
                }
                Rectangle { // Left
                    id: rectangleLeft

                    anchors.horizontalCenter: parent.left
                    anchors.verticalCenter: parent.verticalCenter
                    color: "green"
                    height: selComp.rulersSize
                    radius: selComp.rulersSize
                    width: selComp.rulersSize

                    MouseArea {
                        anchors.fill: parent

                        onMouseXChanged: {
                            if (drag.active) {
                                layerViewItem.dragLeft(mouseX);
                            }
                        }

                        drag {
                            axis: Drag.XAxis
                            target: parent
                        }
                    }
                }
                Rectangle { //Right
                    id: rectangleRight

                    anchors.horizontalCenter: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    color: "red"
                    height: selComp.rulersSize
                    radius: selComp.rulersSize
                    width: selComp.rulersSize

                    MouseArea {
                        anchors.fill: parent

                        onMouseXChanged: {
                            if (drag.active) {
                                layerViewItem.dragRight(mouseX);
                            }
                        }

                        drag {
                            axis: Drag.XAxis
                            target: parent
                        }
                    }
                }
                Rectangle { //Top
                    id: rectangleTop

                    anchors.horizontalCenter: parent.horizontalCenter
                    anchors.verticalCenter: parent.top
                    color: "yellow"
                    height: selComp.rulersSize
                    radius: selComp.rulersSize
                    width: selComp.rulersSize
                    x: parent.x / 2
                    y: 0

                    MouseArea {
                        anchors.fill: parent

                        onMouseYChanged: {
                            if (drag.active) {
                                layerViewItem.dragTop(mouseY);
                            }
                        }

                        drag {
                            axis: Drag.YAxis
                            target: parent
                        }
                    }
                }
                Rectangle { //Bottom
                    id: rectangleBottom

                    anchors.horizontalCenter: parent.horizontalCenter
                    anchors.verticalCenter: parent.bottom
                    color: "blue"
                    height: selComp.rulersSize
                    radius: selComp.rulersSize
                    width: selComp.rulersSize
                    x: parent.x / 2
                    y: parent.y

                    MouseArea {
                        anchors.fill: parent

                        onMouseYChanged: {
                            if (drag.active) {
                                layerViewItem.dragBottom(mouseY);
                            }
                        }

                        drag {
                            axis: Drag.YAxis
                            target: parent
                        }
                    }
                }
            }
        }
        Component {
            id: mpvOptionsComponent

            RowLayout {
                id: mpvOptionsRow

                // Nothing to choose from besides "Use global settings", so hide it entirely.
                visible: CPlay.mpvOptionsModel.numberOfOptions > 1

                function optionsLabel() {
                    if (layerViewItem.layerMpvOptionsSuffix === "_audio")
                        return qsTr("Audio Options:");
                    if (layerViewItem.layerMpvOptionsSuffix === "_stream")
                        return qsTr("Stream Options:");
                    if (layerViewItem.layerMpvOptionsSuffix === "_youtube")
                        return qsTr("YouTube Options:");
                    return qsTr("Video Options:");
                }

                function refreshOptions() {
                    CPlay.mpvOptionsModel.updateOptionsList(layerViewItem.layerMpvOptionsSuffix);
                    mpvOptionsLabel.text = optionsLabel();
                    mpvOptionsComboBox.currentIndex = CPlay.mpvOptionsModel.indexOfOption(layerViewItem.layerMpvOptions);
                }

                Component.onCompleted: {
                    refreshOptions();
                }

                Connections {
                    function onLayerValueChanged() {
                        mpvOptionsRow.refreshOptions();
                    }

                    target: layerViewItem
                }

                Rectangle {
                    color: Kirigami.Theme.alternateBackgroundColor
                    implicitHeight: 35
                    implicitWidth: mpvOptionsInnerRow.implicitWidth + 8
                    radius: 5

                    RowLayout {
                        id: mpvOptionsInnerRow

                        anchors.fill: parent
                        anchors.leftMargin: 4

                        Label {
                            id: mpvOptionsLabel

                            font.pointSize: 9
                            text: mpvOptionsRow.optionsLabel()
                        }
                        ComboBox {
                            id: mpvOptionsComboBox

                            Layout.fillWidth: true
                            focusPolicy: Qt.NoFocus
                            implicitContentWidthPolicy: ComboBox.WidestText
                            model: CPlay.mpvOptionsModel
                            textRole: "title"

                            onActivated: function(index) {
                                layerViewItem.layerMpvOptions = CPlay.mpvOptionsModel.optionNameAt(index);
                                CPlay.slides.needsSync = true;
                            }

                            ToolTip {
                                text: qsTr("Per-layer mpv options loaded from data/mpv-conf.")
                            }
                        }
                    }
                }
            }
        }
        Component {
            id: audioComponent
            Row {
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.top: parent.top
                topPadding: 20

                RowLayout {
                    RowLayout {
                        id: audioControls

                        enabled: layerViewItem.layerHasAudio

                        onEnabledChanged: {
                            if (enabled){
                                layerViewItem.loadTracks();
                            }
                        }

                        Rectangle {
                            color: Kirigami.Theme.alternateBackgroundColor
                            implicitHeight: 35
                            implicitWidth: 100
                            radius: 5
                            visible: !layerViewItem.layerHasAudio || layerViewItem.audioTracksModel.countTracks() > 0

                            ToolButton {
                                focusPolicy: Qt.NoFocus
                                icon.color: layerViewItem.layerHasAudio ? "lime" : "crimson"
                                icon.name: "new-audio-alarm"
                                text: qsTr("Audio File")

                                onClicked: {
                                    if(layerViewItem.audioTracksModel.countTracks() > 0) {
                                        if (audioMenuInstantiator.model === 0) {
                                            audioMenuInstantiator.model = layerViewItem.audioTracksModel;
                                            layerViewItem.layerValueChanged();
                                        }
                                        audioMenu.visible = !audioMenu.visible;
                                    }
                                }

                                ToolTip {
                                    text: "Choose the audio track/file that was loaded with the media."
                                }
                                Menu {
                                    id: audioMenu

                                    y: parent.height

                                    Instantiator {
                                        id: audioMenuInstantiator

                                        model: 0

                                        delegate: MenuItem {
                                            id: audioMenuItem
                                            required property var model

                                            checkable: true
                                            checked: audioMenuItem.model.id === layerViewItem.layerAudioId
                                            text: audioMenuItem.model.text

                                            onTriggered: layerViewItem.layerAudioId = audioMenuItem.model.id
                                        }

                                        onObjectAdded: function(index, object) { audioMenu.insertItem(index, object) }
                                        onObjectRemoved: function(index, object) { audioMenu.removeItem(object) }
                                    }
                                }
                            }
                        }
                        Slider {
                            id: volumeSlider

                            // Reads the visibility slider too, which also follows fades.
                            readonly property int currentVolume: {
                                void visibilitySlider.value;
                                return layerViewItem.layerCurrentVolume;
                            }
                            readonly property int slideVolume: {
                                void CPlay.slides.selected.slideVolume;
                                return layerViewItem.layerSlideVolume;
                            }
                            readonly property int masterVolume: CPlay.slides.layersMasterVolume

                            from: 0
                            implicitHeight: 25
                            implicitWidth: 190
                            leftPadding: 0
                            rightPadding: 0
                            to: 100
                            wheelEnabled: false
                            ToolTip.text: qsTr("The layer's maximum volume. Fading the layer in stops at this level, and lower visibility lowers the volume in proportion.")
                            ToolTip.visible: hovered

                            onValueChanged: {
                                if (value.toFixed(0) !== layerViewItem.layerVolume) {
                                    layerViewItem.layerVolume = value.toFixed(0);
                                }
                            }
                            Component.onCompleted: {
                                volumeSlider.value = layerViewItem.layerVolume;
                            }

                            background: Rectangle {
                                color: Kirigami.Theme.alternateBackgroundColor

                                Rectangle {
                                    color: Qt.alpha("#2563a8", 0.35)
                                    height: parent.height
                                    radius: 0
                                    width: volumeSlider.visualPosition * parent.width
                                }
                                Rectangle {
                                    color: "#2563a8"
                                    height: parent.height
                                    radius: 0
                                    width: volumeSlider.currentVolume * 0.01 * parent.width
                                }
                            }
                            handle: Item {
                                visible: false
                            }

                            Label {
                                id: progressBarToolTip

                                anchors.centerIn: volumeSlider
                                color: enabled ? "white" : "grey"
                                font.pointSize: 9
                                layer.enabled: true
                                text: volumeSlider.currentVolume < Math.round(volumeSlider.value)
                                      ? qsTr("Max volume: %1\% (now %2\%)").arg(Math.round(volumeSlider.value)).arg(volumeSlider.currentVolume)
                                      : qsTr("Max volume: %1\%").arg(Math.round(volumeSlider.value))

                                layer.effect: DropShadow {
                                    color: "#111"
                                    radius: 5
                                    samples: 17
                                    spread: 0.3
                                    verticalOffset: 1
                                }
                            }
                            Label {
                                anchors.horizontalCenter: volumeSlider.horizontalCenter
                                anchors.top: volumeSlider.bottom
                                anchors.topMargin: 6
                                color: enabled ? "white" : "grey"
                                font.pointSize: 9
                                layer.enabled: true
                                readonly property int actualVolume: Math.floor(volumeSlider.currentVolume * volumeSlider.slideVolume * volumeSlider.masterVolume / 10000)

                                text: volumeSlider.slideVolume >= 100
                                      ? qsTr("Actual volume is %1\% due to master volume being %2\%").arg(actualVolume).arg(volumeSlider.masterVolume)
                                      : volumeSlider.masterVolume >= 100
                                        ? qsTr("Actual volume is %1\% due to slide volume being %2\%").arg(actualVolume).arg(volumeSlider.slideVolume)
                                        : qsTr("Actual volume is %1\% due to slide volume being %2\% and master volume being %3\%").arg(actualVolume).arg(volumeSlider.slideVolume).arg(volumeSlider.masterVolume)
                                visible: volumeSlider.slideVolume < 100 || volumeSlider.masterVolume < 100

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
                    // mpv layers: route the audio through JACK into the audio mapping of the
                    // live layers (new layers follow Audio settings; needs mpv playing through JACK).
                    Rectangle {
                        // The "jack" driver or a JACK entry in mpv's device list ("jack" or "jack/<port>").
                        readonly property bool jackDriverSelected: AudioSettings.useCustomAudioOutput
                                                                   && ((AudioSettings.useAudioDriver
                                                                        && AudioSettings.preferredAudioOutputDriver === "jack")
                                                                       || (AudioSettings.useAudioDevice
                                                                           && /^jack(\/|$)/.test(AudioSettings.preferredAudioOutputDevice)))

                        visible: layerViewItem.layerSupportsJackAudio
                        color: Kirigami.Theme.alternateBackgroundColor
                        implicitHeight: 35
                        implicitWidth: jackAudioCheckBox.implicitWidth + 10
                        radius: 5

                        CheckBox {
                            id: jackAudioCheckBox

                            anchors.centerIn: parent
                            focusPolicy: Qt.NoFocus
                            text: qsTr("Audio mapping via JACK")
                            checked: layerViewItem.layerJackAudio
                            onToggled: layerViewItem.layerJackAudio = checked

                            ToolTip.visible: hovered
                            ToolTip.text: (parent.jackDriverSelected ? "" : qsTr("Requires mpv to play through JACK (Settings > Audio: the \"jack\" driver or a JACK audio device).\n"))
                                          + qsTr("Connect mpv's JACK output to an input of C-Play instead of the system playback ports, and play it through the audio mapping (up/down mix and spatial mapping) like the live layers.")
                        }
                        Connections {
                            function onLayerChanged() {
                                jackAudioCheckBox.checked = layerViewItem.layerJackAudio;
                            }
                            function onLayerValueChanged() {
                                jackAudioCheckBox.checked = layerViewItem.layerJackAudio;
                            }

                            target: layerViewItem
                        }
                    }
                    Loader {
                        sourceComponent: mpvOptionsComponent
                        visible: CPlay.mpvOptionsModel.numberOfOptions > 1
                    }
                    Connections {
                        function onLayerChanged() {
                            if(layerViewItem.layerIdx !== -1) {
                                if(volumeSlider)
                                    volumeSlider.value = layerViewItem.layerVolume;
                            }
                        }
                        function onLayerValueChanged() {
                            if (volumeSlider){
                                if (volumeSlider.value !== layerViewItem.layerVolume) {
                                    volumeSlider.value = layerViewItem.layerVolume;
                                }
                            }
                        }

                        target: layerViewItem
                    }
                }
            }
        }
        Component {
            id: mediaComponent

            Row {
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.bottom: parent.bottom
                bottomPadding: 20

                ColumnLayout {
                    RowLayout {
                        Rectangle {
                            color: Kirigami.Theme.alternateBackgroundColor
                            implicitHeight: 35
                            implicitWidth: 150
                            radius: 5

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 4

                                Label {
                                    font.pointSize: 9
                                    text: layerViewItem.layerLoopTimeEnabled ? qsTr("End of section:") : qsTr("End of file:")
                                }
                                ComboBox {
                                    id: eofModeComboBox

                                    Layout.fillWidth: true
                                    focusPolicy: Qt.NoFocus
                                    textRole: "mode"

                                    model: ListModel {
                                        id: eofModeListModel

                                        ListElement {
                                            mode: "Pause"
                                            value: 0
                                        }
                                        ListElement {
                                            mode: "Loop"
                                            value: 2
                                        }
                                    }

                                    Component.onCompleted: {
                                        for (let i = 0; i < eofModeListModel.count; ++i) {
                                            if (eofModeListModel.get(i).value === layerViewItem.layerEofMode) {
                                                currentIndex = i;
                                                break;
                                            }
                                        }
                                    }
                                    onActivated: function(index) {
                                        layerViewItem.layerEofMode = model.get(index).value;
                                        CPlay.slides.needsSync = true;
                                    }
                                }
                            }
                        }
                        Rectangle {
                            color: Kirigami.Theme.alternateBackgroundColor
                            implicitHeight: 35
                            implicitWidth: 480
                            radius: 5

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 4

                                CheckBox {
                                    id: loopTimeEnabledCheckBox

                                    focusPolicy: Qt.NoFocus
                                    text: qsTr("Section")
                                    checked: layerViewItem.layerLoopTimeEnabled

                                    onToggled: {
                                        layerViewItem.layerLoopTimeEnabled = checked;
                                        CPlay.slides.needsSync = true;
                                    }
                                }
                                Label {
                                    font.pointSize: 9
                                    text: qsTr("Start:")
                                    enabled: loopTimeEnabledCheckBox.checked
                                }
                                TextField {
                                    id: loopTimeATextField

                                    enabled: loopTimeEnabledCheckBox.checked
                                    font.pointSize: 9
                                    implicitWidth: 70
                                    inputMask: "99:99:99"
                                    maximumLength: 8
                                    text: CPlay.formatTime(layerViewItem.layerLoopTimeA)

                                    validator: RegularExpressionValidator {
                                        regularExpression: /^([0-1\s]?[0-9\s]|2[0-3\s]):([0-5\s][0-9\s]):([0-5\s][0-9\s])$/
                                    }

                                    onEditingFinished: {
                                        layerViewItem.layerLoopTimeA = CPlay.timeToSeconds(text);
                                        CPlay.slides.needsSync = true;
                                    }
                                }
                                ToolButton {
                                    enabled: loopTimeEnabledCheckBox.checked
                                    focusPolicy: Qt.NoFocus
                                    font.pointSize: 9
                                    icon.height: 16
                                    icon.name: "go-previous-skip"

                                    onClicked: {
                                        loopTimeATextField.text = CPlay.formatTime(layerViewItem.layerPosition);
                                        layerViewItem.layerLoopTimeA = CPlay.timeToSeconds(loopTimeATextField.text);
                                        CPlay.slides.needsSync = true;
                                    }

                                    ToolTip {
                                        text: qsTr("Copy current time")
                                    }
                                }
                                Label {
                                    font.pointSize: 9
                                    text: qsTr("End:")
                                    enabled: loopTimeEnabledCheckBox.checked
                                }
                                TextField {
                                    id: loopTimeBTextField

                                    enabled: loopTimeEnabledCheckBox.checked
                                    font.pointSize: 9
                                    implicitWidth: 70
                                    inputMask: "99:99:99"
                                    maximumLength: 8
                                    text: CPlay.formatTime(layerViewItem.layerLoopTimeB)

                                    validator: RegularExpressionValidator {
                                        regularExpression: /^([0-1\s]?[0-9\s]|2[0-3\s]):([0-5\s][0-9\s]):([0-5\s][0-9\s])$/
                                    }

                                    onEditingFinished: {
                                        layerViewItem.layerLoopTimeB = CPlay.timeToSeconds(text);
                                        CPlay.slides.needsSync = true;
                                    }
                                }
                                ToolButton {
                                    enabled: loopTimeEnabledCheckBox.checked
                                    focusPolicy: Qt.NoFocus
                                    font.pointSize: 9
                                    icon.height: 16
                                    icon.name: "go-previous-skip"

                                    onClicked: {
                                        loopTimeBTextField.text = CPlay.formatTime(layerViewItem.layerPosition);
                                        layerViewItem.layerLoopTimeB = CPlay.timeToSeconds(loopTimeBTextField.text);
                                        CPlay.slides.needsSync = true;
                                    }

                                    ToolTip {
                                        text: qsTr("Copy current time")
                                    }
                                }
                                Label {
                                    enabled: loopTimeEnabledCheckBox.checked
                                    leftPadding: 10
                                    font.pointSize: 9
                                    fontSizeMode: Text.Fit
                                    horizontalAlignment: Qt.AlignHCenter
                                    text: "Duration: " + CPlay.formatTime(layerViewItem.layerLoopTimeB - layerViewItem.layerLoopTimeA)
                                }
                            }
                        }
                    }
                    RowLayout {
                        Rectangle {
                            color: Kirigami.Theme.alternateBackgroundColor
                            implicitHeight: 35
                            implicitWidth: 35
                            radius: 5

                            ToolButton {
                                id: playPauseButton

                                property string iconName: "media-playback-start"
                                property string toolTipText: "Start Playback"

                                focusPolicy: Qt.NoFocus
                                icon.name: playPauseButton.iconName
                                text: ""

                                onClicked: {
                                    if(layerViewItem.layerPause){
                                        if(layerViewItem.layerLoopTimeEnabled && layerViewItem.layerPosition < layerViewItem.layerLoopTimeA) {
                                            layerViewItem.layerPosition = layerViewItem.layerLoopTimeA;
                                        }
                                        layerViewItem.layerPause = false
                                    }
                                    else{
                                        layerViewItem.layerPause = true
                                        layerViewItem.layerPosition = mediaSlider.value
                                    }
                                    CPlay.slides.needsSync = true;
                                }

                                ToolTip {
                                    id: playPauseButtonToolTip
                                    text: playPauseButton.toolTipText
                                }
                            }
                        }
                        HProgressBar {
                            id: mediaSlider

                            implicitWidth: 400

                            from: 0
                            to: layerViewItem.layerDuration

                            onPressedChanged: {
                                if (pressed) {
                                    mediaSlider.seekStarted = true;
                                } else {
                                    layerViewItem.layerPause = true;
                                    layerViewItem.layerPosition = value;
                                    CPlay.slides.needsSync = true;
                                    mediaSlider.seekStarted = false;
                                }
                            }
                            onFromChanged: value = layerViewItem.layerPosition
                            onToChanged: value = layerViewItem.layerPosition

                            Connections {
                                function onLayerPositionChanged() {
                                    if (!mediaSlider.seekStarted) {
                                        mediaSlider.value = layerViewItem.layerPosition;
                                    }
                                    if (layerViewItem.layerPause) {
                                        playPauseButton.iconName = "media-playback-start";
                                        playPauseButton.toolTipText = "Start Playback";
                                    } else {
                                        playPauseButton.iconName = "media-playback-pause";
                                        playPauseButton.toolTipText = "Pause Playback";
                                    }
                                }
                                function onLayerValueChanged() {
                                    mediaSlider.sectionIndicator.startPosition = layerViewItem.layerLoopTimeEnabled ? layerViewItem.layerLoopTimeA : -1;
                                    mediaSlider.sectionIndicator.endPosition = layerViewItem.layerLoopTimeEnabled ? layerViewItem.layerLoopTimeB : -1;
                                }
                                function onLayerChanged() {
                                    mediaSlider.sectionIndicator.startPosition = layerViewItem.layerLoopTimeEnabled ? layerViewItem.layerLoopTimeA : -1;
                                    mediaSlider.sectionIndicator.endPosition = layerViewItem.layerLoopTimeEnabled ? layerViewItem.layerLoopTimeB : -1;
                                }

                                target: layerViewItem
                            }
                            Layout.fillWidth: true
                        }
                        Rectangle {
                            color: Kirigami.Theme.alternateBackgroundColor
                            implicitHeight: 35
                            implicitWidth: 35
                            radius: 5

                            ToolButton {
                                id: rewindButton

                                focusPolicy: Qt.NoFocus
                                icon.name: "media-playback-stop"
                                text: ""

                                onClicked: {
                                    layerViewItem.layerPause = true;
                                    layerViewItem.layerPosition = layerViewItem.layerLoopTimeEnabled ? layerViewItem.layerLoopTimeA : 0;
                                    CPlay.slides.needsSync = true;
                                }

                                ToolTip {
                                    id: rewindButtonToolTip

                                    text: PlaybackSettings.fadeDownBeforeRewind ? qsTr("Fade down then stop/rewind") : qsTr("Stop/rewind")
                                }
                            }
                        }
                        Rectangle {
                            color: Kirigami.Theme.alternateBackgroundColor
                            implicitHeight: 35
                            implicitWidth: 120
                            radius: 5

                            Row{
                                anchors.fill: parent
                                height: parent.height
                                width: parent.width

                                LabelWithTooltip {
                                    topPadding: 8.5
                                    leftPadding: 10

                                    id: timeInfo

                                    alwaysShowToolTip: true
                                    font.pointSize: 9
                                    fontSizeMode: Text.Fit
                                    horizontalAlignment: Qt.AlignHCenter
                                    text: CPlay.formatTime(layerViewItem.layerPosition) + " / " + CPlay.formatTime(layerViewItem.layerDuration)
                                    toolTipFontSize: timeInfo.font.pointSize + 2
                                    toolTipText: layerViewItem.layerLoopTimeEnabled
                                                 ? qsTr("Remaining: ") + CPlay.formatTime(Math.max(0, layerViewItem.layerLoopTimeB - layerViewItem.layerPosition))
                                                 : qsTr("Remaining: ") + CPlay.formatTime(layerViewItem.layerRemaining)
                                }
                            }
                        }
                    }
                    Connections {
                        function onLayerChanged() {
                            if(layerViewItem.layerIdx !== -1) {
                                for (let i = 0; i < eofModeListModel.count; ++i) {
                                    if (eofModeListModel.get(i).value === layerViewItem.layerEofMode) {
                                        eofModeComboBox.currentIndex = i;
                                        break;
                                    }
                                }
                                loopTimeEnabledCheckBox.checked = layerViewItem.layerLoopTimeEnabled;
                                loopTimeATextField.text = CPlay.formatTime(layerViewItem.layerLoopTimeA);
                                loopTimeBTextField.text = CPlay.formatTime(layerViewItem.layerLoopTimeB);
                                mediaSlider.value = layerViewItem.layerPosition;
                            }
                        }
                        function onLayerValueChanged() {
                            for (let i = 0; i < eofModeListModel.count; ++i) {
                                if (eofModeListModel.get(i).value === layerViewItem.layerEofMode) {
                                    eofModeComboBox.currentIndex = i;
                                    break;
                                }
                            }
                            loopTimeEnabledCheckBox.checked = layerViewItem.layerLoopTimeEnabled;
                            if (!loopTimeATextField.activeFocus)
                                loopTimeATextField.text = CPlay.formatTime(layerViewItem.layerLoopTimeA);
                            if (!loopTimeBTextField.activeFocus)
                                loopTimeBTextField.text = CPlay.formatTime(layerViewItem.layerLoopTimeB);
                            if (!mediaSlider.seekStarted)
                                mediaSlider.value = layerViewItem.layerPosition;
                        }

                        target: layerViewItem
                    }
                }
            }
        }
        Component {
            id: streamComponent

            Row {
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.bottom: parent.bottom
                bottomPadding: 60

                RowLayout {
                    Rectangle {
                        color: Kirigami.Theme.alternateBackgroundColor
                        implicitHeight: 35
                        implicitWidth: 35

                        ToolButton {
                            focusPolicy: Qt.NoFocus
                            icon.name: layerViewItem.layerPause ? "media-playback-start" : "media-playback-pause"
                            text: ""

                            onClicked: {
                                if(layerViewItem.layerPause){
                                    layerViewItem.layerPause = false
                                }
                                else{
                                    layerViewItem.layerPause = true
                                }
                                CPlay.slides.needsSync = true;
                            }

                            ToolTip {
                                text: layerViewItem.layerPause ? qsTr("Play Stream") : qsTr("Pause Stream");
                            }
                        }
                    }
                    Loader {
                        sourceComponent: mpvOptionsComponent
                        visible: CPlay.mpvOptionsModel.numberOfOptions > 1
                    }
                }
            }
        }
        Component {
            id: pdfPageComponent

            Row {
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.bottom: parent.bottom
                bottomPadding: 20

                RowLayout {
                    Rectangle {
                        color: Kirigami.Theme.alternateBackgroundColor
                        implicitHeight: 30
                        implicitWidth: 50
                        radius: 5

                        Label {
                            anchors.right: parent.right
                            topPadding: 5
                            font.pointSize: 10
                            text: "Page:"
                        }
                    }
                    DeferredSpinBox {
                        id: pageNum

                        from: 1
                        onValueModified: layerViewItem.layerPage = value
                        function syncPage() {
                            to = Math.max(1, layerViewItem.layerNumPages);
                            value = layerViewItem.layerPage;
                        }
                        Component.onCompleted: syncPage()
                        Connections {
                            target: layerViewItem
                            function onLayerValueChanged() { pageNum.syncPage(); }
                        }
                    }
                    Rectangle {
                        color: Kirigami.Theme.alternateBackgroundColor
                        implicitHeight: 30
                        implicitWidth: 100
                        radius: 5

                        Label {
                            anchors.left: parent.left
                            topPadding: 5
                            id: labelNumPages
                            font.pointSize: 10
                            text: qsTr("of %1 pages.").arg(Number(layerViewItem.layerNumPages));
                        }
                    }
                }
            }
        }
        Component {
            id: textComponent

            Row {
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.top: parent.top
                topPadding: 10

                Rectangle {
                    color: Kirigami.Theme.alternateBackgroundColor
                    implicitHeight: 35
                    implicitWidth: layerWindow.width - 40
                    radius: 5

                    GridLayout {
                        id: grid
                        columns: 2
                        rows: 2
                        anchors.fill: parent
                        anchors.margins: 5

                        RowLayout {
                            Label {
                                text: qsTr("Font:")
                                font.pointSize: 10
                            }
                            ComboBox {
                                id: textFontFamily
                                model: CPlay.fonts

                                delegate: ItemDelegate {
                                    id: choice
                                    required property var modelData
                                    Kirigami.Theme.colorSet: Kirigami.Theme.View
                                    width: textFontFamily.width
                                    implicitHeight: 28

                                    contentItem: RowLayout {
                                        Text {
                                            font.family: choice.modelData
                                            color: choice.highlighted ? Kirigami.Theme.highlightedTextColor : Kirigami.Theme.textColor
                                            text: choice.modelData;
                                        }
                                    }
                                }

                                Component.onCompleted: currentIndex = find(layerViewItem.layerTextFontName)
                                onActivated: {
                                    layerViewItem.layerTextFontName = textFontFamily.textAt(currentIndex);
                                }
                            }
                            Label {
                                Layout.alignment: Qt.AlignRight
                                text: qsTr("Size:")
                            }
                            DeferredSpinBox {
                                editable: true
                                from: 0
                                to: 500
                                value: layerViewItem.layerTextFontSize

                                onValueChanged: {
                                    layerViewItem.layerTextFontSize = value;
                                }
                            }
                            Label {
                                Layout.alignment: Qt.AlignRight
                                text: qsTr("Color:")
                            }
                            Rectangle {
                                Layout.preferredWidth: 64
                                Layout.preferredHeight: 32
                                color: layerViewItem.layerTextFontColor
                                border.color: "black"
                                border.width: 5
                                radius: 10
                            }
                            ToolButton {
                                id: textColorButton

                                focusPolicy: Qt.NoFocus
                                icon.height: 32
                                icon.name: "color-management"
                                text: ""

                                onClicked: {
                                    textColorDialog.open();
                                }
                            }
                        }
                        ScrollView {
                            id: view

                            TextArea {
                                id: textForLayer
                                text: layerViewItem.layerText

                                onTextChanged: {
                                    if(text !== layerViewItem.layerText)
                                        layerViewItem.layerText = textForLayer.text;
                                }
                            }

                            Layout.fillHeight: true
                            Layout.rowSpan: 2
                            Layout.fillWidth: true
                        }
                        RowLayout {
                            Label {
                                Layout.alignment: Qt.AlignRight
                                text: qsTr("Align:")
                            }
                            ComboBox {
                                id: textAlignmentComboBox

                                enabled: true
                                textRole: "mode"

                                model: ListModel {
                                    id: textAlignmentListModel

                                    ListElement {
                                        mode: "Left"
                                        value: 0
                                    }
                                    ListElement {
                                        mode: "Center"
                                        value: 1
                                    }
                                    ListElement {
                                        mode: "Right"
                                        value: 2
                                    }
                                }

                                Component.onCompleted: {
                                    for (let i = 0; i < textAlignmentListModel.count; ++i) {
                                        if (textAlignmentListModel.get(i).value === layerViewItem.layerTextAlignment) {
                                            currentIndex = i;
                                            break;
                                        }
                                    }
                                }
                                onActivated: {
                                    layerViewItem.layerTextAlignment = model.get(currentIndex).value;
                                }
                            }

                            Label {
                                Layout.alignment: Qt.AlignRight
                                text: qsTr("Render:")
                            }
                            DeferredSpinBox {
                                id: textTextureWidth
                                editable: true
                                from: 32
                                to: 8192
                                value: layerViewItem.layerTextRenderSize.width

                                onValueChanged: {
                                    updateTextTextureSize.enabled = true;
                                }
                            }
                            Label {
                                Layout.alignment: Qt.AlignCenter
                                text: qsTr("x")
                            }
                            DeferredSpinBox {
                                id: textTextureHeight
                                editable: true
                                from: 32
                                to: 8192
                                value: layerViewItem.layerTextRenderSize.height

                                onValueChanged: {
                                    updateTextTextureSize.enabled = true;
                                }
                            }
                            ToolButton {
                                id: updateTextTextureSize

                                focusPolicy: Qt.NoFocus
                                icon.height: 16
                                icon.name: "system-reboot-update"
                                text: ""

                                onClicked: {
                                    layerViewItem.layerTextRenderSize = Qt.size(textTextureWidth.value, textTextureHeight.value);
                                }

                                ToolTip {
                                    text: qsTr("Update text texture/render size")
                                }
                            }
                        }
                    }
                }
            }
        }
        Component {
            id: flipYComponent

            Row {
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.bottom: parent.bottom
                bottomPadding: 60

                RowLayout {
                    Rectangle {
                        color: Kirigami.Theme.alternateBackgroundColor
                        implicitHeight: 35
                        implicitWidth: 160
                        radius: 5

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 8

                            CheckBox {
                                id: flipYCheckBox

                                focusPolicy: Qt.NoFocus
                                text: qsTr("Flip Vertically")
                                checked: layerViewItem.layerFlipY

                                onToggled: {
                                    layerViewItem.layerFlipY = checked;
                                }
                            }
                        }
                    }
                }
                Connections {
                    function onLayerChanged() {
                        if (layerViewItem.layerIdx !== -1) {
                            flipYCheckBox.checked = layerViewItem.layerFlipY;
                        }
                    }
                    function onLayerValueChanged() {
                        flipYCheckBox.checked = layerViewItem.layerFlipY;
                    }

                    target: layerViewItem
                }
            }
        }
        Component {
            id: webrtcComponent

            Column {
                spacing: 6
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.bottom: parent.bottom
                bottomPadding: 60

                RowLayout {
                    Rectangle {
                        color: Kirigami.Theme.alternateBackgroundColor
                        implicitHeight: 35
                        implicitWidth: 480
                        radius: 5

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 8

                            Label {
                                font.pointSize: 9
                                text: qsTr("WHEP URL:")
                            }
                            TextField {
                                id: whepUrlEdit

                                Layout.fillWidth: true
                                implicitWidth: 340
                                placeholderText: "http://host:8889/live/stream/whep"
                                text: layerViewItem.layerWhepUrl

                                onEditingFinished: {
                                    if (text !== layerViewItem.layerWhepUrl) {
                                        layerViewItem.layerWhepUrl = text;
                                    }
                                }
                            }
                        }
                    }
                    Rectangle {
                        color: Kirigami.Theme.alternateBackgroundColor
                        implicitHeight: 35
                        implicitWidth: 320
                        radius: 5

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 8

                            CheckBox {
                                id: masterOnlyCheckBox

                                focusPolicy: Qt.NoFocus
                                text: qsTr("Master only")
                                checked: layerViewItem.layerExistOnMasterOnly

                                onToggled: {
                                    layerViewItem.layerExistOnMasterOnly = checked;
                                }

                                ToolTip {
                                    text: qsTr("When checked, this layer exists on the master only and is not synced to the nodes.")
                                }
                            }
                            CheckBox {
                                id: masterRelayCheckBox

                                focusPolicy: Qt.NoFocus
                                text: qsTr("Master relay")
                                checked: layerViewItem.layerMasterRelay

                                onToggled: {
                                    layerViewItem.layerMasterRelay = checked;
                                }

                                ToolTip {
                                    text: qsTr("The master pulls the stream once and relays it to all nodes. When off, every node with this layer pulls its own copy of the stream.")
                                }
                            }
                            Label {
                                font.pointSize: 9
                                text: qsTr("Sync delay:")
                                visible: masterRelayCheckBox.checked
                            }
                            DecimalSpinBox {
                                id: syncDelaySpinBox

                                decimals: 0
                                focusPolicy: Qt.StrongFocus
                                realFrom: 0
                                realStepSize: 10
                                realTo: 1000
                                realValue: layerViewItem.layerSyncDelay
                                suffix: " ms"
                                visible: masterRelayCheckBox.checked

                                onRealValueModified: (newValue) => {
                                    layerViewItem.layerSyncDelay = newValue;
                                }

                                ToolTip.text: qsTr("How far behind the live edge the master and all nodes show the stream, in sync. Raise it if nodes stutter; lower it for less latency.")
                                ToolTip.visible: hovered
                            }
                        }
                    }
                }
                RowLayout {
                    Rectangle {
                        color: Kirigami.Theme.alternateBackgroundColor
                        implicitHeight: 35
                        implicitWidth: 480
                        radius: 5

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 8

                            Label {
                                font.pointSize: 9
                                text: qsTr("Auth user:")
                            }
                            TextField {
                                id: whepAuthUserEdit

                                Layout.preferredWidth: 150
                                placeholderText: "username"
                                text: layerViewItem.layerWhepAuthUsername

                                onEditingFinished: {
                                    if (text !== layerViewItem.layerWhepAuthUsername) {
                                        layerViewItem.layerWhepAuthUsername = text;
                                    }
                                }
                            }
                            Label {
                                font.pointSize: 9
                                text: qsTr("password:")
                            }
                            TextField {
                                id: whepAuthPasswordEdit

                                Layout.fillWidth: true
                                echoMode: TextInput.Password
                                placeholderText: "password"
                                text: layerViewItem.layerWhepAuthPassword

                                onEditingFinished: {
                                    if (text !== layerViewItem.layerWhepAuthPassword) {
                                        layerViewItem.layerWhepAuthPassword = text;
                                    }
                                }
                            }
                        }
                    }
                }
                Connections {
                    function onLayerChanged() {
                        if (layerViewItem.layerIdx !== -1) {
                            whepUrlEdit.text = layerViewItem.layerWhepUrl;
                            masterOnlyCheckBox.checked = layerViewItem.layerExistOnMasterOnly;
                            masterRelayCheckBox.checked = layerViewItem.layerMasterRelay;
                            whepAuthUserEdit.text = layerViewItem.layerWhepAuthUsername;
                            whepAuthPasswordEdit.text = layerViewItem.layerWhepAuthPassword;
                        }
                    }
                    function onLayerValueChanged() {
                        whepUrlEdit.text = layerViewItem.layerWhepUrl;
                        masterOnlyCheckBox.checked = layerViewItem.layerExistOnMasterOnly;
                        masterRelayCheckBox.checked = layerViewItem.layerMasterRelay;
                        whepAuthUserEdit.text = layerViewItem.layerWhepAuthUsername;
                        whepAuthPasswordEdit.text = layerViewItem.layerWhepAuthPassword;
                    }

                    target: layerViewItem
                }
            }
        }
        Component {
            id: qrCodeComponent

            Row {
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.bottom: parent.bottom
                bottomPadding: 20

                RowLayout {
                    Rectangle {
                        color: Kirigami.Theme.alternateBackgroundColor
                        implicitHeight: 35
                        implicitWidth: 720
                        radius: 5

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 8

                            Label {
                                font.pointSize: 9
                                text: qsTr("Layer Operation:")
                            }
                            ComboBox {
                                id: textureDivisionModeComboBox

                                Layout.fillWidth: true
                                focusPolicy: Qt.NoFocus
                                textRole: "mode"
                                implicitWidth: 330

                                model: ListModel {
                                    id: textureDivisionModeList

                                    ListElement {
                                        mode: "None"
                                        value: 0
                                    }
                                    ListElement {
                                        mode: "ImPres Mode (QR)"
                                        value: 1
                                    }
                                    ListElement {
                                        mode: "Division Mode"
                                        value: 2
                                    }
                                    ListElement {
                                        mode: "Duplicate Mode"
                                        value: 3
                                    }
                                }

                                delegate: ItemDelegate {
                                    id: modeItem
                                    required property var model
                                    required property int index
                                    width: textureDivisionModeComboBox.width
                                    text: modeItem.model.mode
                                    height: visible ? implicitHeight : 0
                                    highlighted: textureDivisionModeComboBox.highlightedIndex === modeItem.index
                                }

                                Component.onCompleted: {
                                    for (let i = 0; i < textureDivisionModeList.count; ++i) {
                                        if (textureDivisionModeList.get(i).value === layerViewItem.layerTextureDivisionMode) {
                                            currentIndex = i;
                                            break;
                                        }
                                    }
                                }
                                onActivated: function(index) {
                                    var selectedValue = model.get(index).value;
                                    layerViewItem.layerTextureDivisionMode = selectedValue;
                                    // Sync QR detection enabled state with mode
                                    layerViewItem.layerQRCodeDetectionEnabled = (selectedValue === 1);
                                    // Reset sublayer selection when mode changes
                                    layerViewItem.layerSelectedSubLayer = 0;
                                }
                            }
                            Label {
                                font.pointSize: 9
                                text: qsTr("Division:")
                                enabled: textureDivisionModeComboBox.currentIndex === 2
                                visible: textureDivisionModeComboBox.currentIndex !== 3
                            }
                            ComboBox {
                                id: divisionGridComboBox

                                Layout.fillWidth: true
                                focusPolicy: Qt.NoFocus
                                textRole: "mode"
                                enabled: textureDivisionModeComboBox.currentIndex === 2
                                visible: textureDivisionModeComboBox.currentIndex !== 3

                                model: ListModel {
                                    id: divisionGridList

                                    ListElement {
                                        mode: "1x1"
                                        value: 0
                                    }
                                    ListElement {
                                        mode: "1x2"
                                        value: 1
                                    }
                                    ListElement {
                                        mode: "2x1"
                                        value: 2
                                    }
                                    ListElement {
                                        mode: "2x2"
                                        value: 3
                                    }
                                    ListElement {
                                        mode: "2x3"
                                        value: 4
                                    }
                                    ListElement {
                                        mode: "3x2"
                                        value: 5
                                    }
                                    ListElement {
                                        mode: "3x3"
                                        value: 6
                                    }
                                }

                                Component.onCompleted: {
                                    for (let i = 0; i < divisionGridList.count; ++i) {
                                        if (divisionGridList.get(i).value === layerViewItem.layerDivisionGrid) {
                                            currentIndex = i;
                                            break;
                                        }
                                    }
                                }
                                onActivated: function(index) {
                                    layerViewItem.layerDivisionGrid = model.get(index).value;
                                }
                            }
                            Label {
                                font.pointSize: 9
                                text: qsTr("Merge:")
                                enabled: textureDivisionModeComboBox.currentIndex === 2
                                visible: textureDivisionModeComboBox.currentIndex !== 3
                            }
                            ComboBox {
                                id: divisionMergeComboBox

                                Layout.fillWidth: true
                                focusPolicy: Qt.NoFocus
                                enabled: textureDivisionModeComboBox.currentIndex === 2
                                visible: textureDivisionModeComboBox.currentIndex !== 3
                                model: layerViewItem.layerDivisionMergeOptions
                                currentIndex: layerViewItem.layerDivisionMergeOptions.indexOf(layerViewItem.layerDivisionMerge)

                                ToolTip.visible: hovered
                                ToolTip.delay: 500
                                ToolTip.text: qsTr("Places the cells side by side on this grid around the Original layer's plane (Plane grid mode). Moving the Original or any cell moves them all. Custom keeps each cell's own grid parameters.")

                                onActivated: function(index) {
                                    layerViewItem.layerDivisionMerge = model[index];
                                }
                            }
                            Label {
                                font.pointSize: 9
                                text: qsTr("Copies:")
                                visible: textureDivisionModeComboBox.currentIndex === 3
                            }
                            ComboBox {
                                id: duplicateCountComboBox

                                Layout.fillWidth: true
                                focusPolicy: Qt.NoFocus
                                visible: textureDivisionModeComboBox.currentIndex === 3
                                model: [2, 3, 4, 5, 6, 7, 8, 9]
                                currentIndex: model.indexOf(layerViewItem.layerDuplicateCount)

                                ToolTip.visible: hovered
                                ToolTip.delay: 500
                                ToolTip.text: qsTr("Shows the layer this many times. Each duplicate uses the Original's texture and has its own grid parameters, selected through Sub-Layer or the layer list.")

                                onActivated: function(index) {
                                    layerViewItem.layerDuplicateCount = model[index];
                                }
                            }
                            Label {
                                font.pointSize: 9
                                text: qsTr("Sub-Layer:")
                                enabled: textureDivisionModeComboBox.currentIndex !== 0
                            }
                            ComboBox {
                                id: subLayerComboBox

                                Layout.fillWidth: true
                                implicitWidth: 300
                                focusPolicy: Qt.NoFocus
                                enabled: textureDivisionModeComboBox.currentIndex !== 0
                                model: layerViewItem.layerSubLayerNames
                                currentIndex: layerViewItem.layerSelectedSubLayer

                                // The Original is not rendered in duplicate mode.
                                delegate: ItemDelegate {
                                    required property int index
                                    required property string modelData

                                    width: subLayerComboBox.width
                                    text: modelData
                                    visible: !(index === 0 && layerViewItem.layerTextureDivisionMode === 3)
                                    height: visible ? implicitHeight : 0
                                    highlighted: subLayerComboBox.highlightedIndex === index
                                }

                                onActivated: function(index) {
                                    layerViewItem.layerSelectedSubLayer = index;
                                }
                            }
                            Label {
                                font.pointSize: 9
                                text: qsTr("Name:")
                                visible: textureDivisionModeComboBox.currentIndex === 3
                            }
                            TextField {
                                id: duplicateNameField

                                Layout.fillWidth: true
                                visible: textureDivisionModeComboBox.currentIndex === 3
                                text: layerViewItem.layerDuplicateName
                                placeholderText: layerViewItem.layerSelectedSubLayer

                                ToolTip.visible: hovered
                                ToolTip.delay: 500
                                ToolTip.text: qsTr("Name of the selected duplicate, shown in the layer list and the web layer view (for example Front or Back). Leave it empty to use its number.")

                                onEditingFinished: {
                                    layerViewItem.layerDuplicateName = text;
                                    // An empty name shows the number again.
                                    text = Qt.binding(function() { return layerViewItem.layerDuplicateName; });
                                }
                            }
                        }
                    }
                }
                Connections {
                    function onLayerChanged() {
                        if (layerViewItem.layerIdx !== -1) {
                            for (let i = 0; i < textureDivisionModeList.count; ++i) {
                                if (textureDivisionModeList.get(i).value === layerViewItem.layerTextureDivisionMode) {
                                    textureDivisionModeComboBox.currentIndex = i;
                                    break;
                                }
                            }
                            for (let j = 0; j < divisionGridList.count; ++j) {
                                if (divisionGridList.get(j).value === layerViewItem.layerDivisionGrid) {
                                    divisionGridComboBox.currentIndex = j;
                                    break;
                                }
                            }
                            divisionMergeComboBox.currentIndex = layerViewItem.layerDivisionMergeOptions.indexOf(layerViewItem.layerDivisionMerge);
                            duplicateCountComboBox.currentIndex = duplicateCountComboBox.model.indexOf(layerViewItem.layerDuplicateCount);
                            subLayerComboBox.currentIndex = layerViewItem.layerSelectedSubLayer;
                        }
                    }
                    function onLayerValueChanged() {
                        for (let i = 0; i < textureDivisionModeList.count; ++i) {
                            if (textureDivisionModeList.get(i).value === layerViewItem.layerTextureDivisionMode) {
                                textureDivisionModeComboBox.currentIndex = i;
                                break;
                            }
                        }
                        for (let j = 0; j < divisionGridList.count; ++j) {
                            if (divisionGridList.get(j).value === layerViewItem.layerDivisionGrid) {
                                divisionGridComboBox.currentIndex = j;
                                break;
                            }
                        }
                        divisionMergeComboBox.currentIndex = layerViewItem.layerDivisionMergeOptions.indexOf(layerViewItem.layerDivisionMerge);
                        duplicateCountComboBox.currentIndex = duplicateCountComboBox.model.indexOf(layerViewItem.layerDuplicateCount);
                        subLayerComboBox.currentIndex = layerViewItem.layerSelectedSubLayer;
                    }

                    target: layerViewItem
                }
            }
        }
        Connections {
            function onLayerChanged() {
                visibility_fade_in_animation.stop();
                visibility_fade_out_animation.stop();
                if(layerViewItem.layerIdx !== -1) {
                    layerViewItem.loadTracks();
                    layerWindow.title = layerViewItem.layerTitle;
                    if(visibilitySlider)
                        visibilitySlider.syncValue(layerViewItem.layerVisibility);
                    for (let sm = 0; sm < stereoscopicModeForLayerList.count; ++sm) {
                        if (stereoscopicModeForLayerList.get(sm).value === layerViewItem.layerStereoMode) {
                            stereoscopicModeForLayer.currentIndex = sm;
                            break;
                        }
                    }
                    for (let em = 0; em < eyeModeForLayerList.count; ++em) {
                        if (eyeModeForLayerList.get(em).value === layerViewItem.layerEyeMode) {
                            eyeModeForLayer.currentIndex = em;
                            break;
                        }
                    }
                    layerWindow.syncPlacementControls();
                    
                    if (layerViewItem.layerTypeName === "PDF") {
                        layerWindow.createPageComponents();
                        layerWindow.destroyAudioComponents();
                        layerWindow.destroyMediaComponents();
                        layerWindow.destroyStreamComponents();
                        layerWindow.destroyTextComponents();
                        layerWindow.destroyFlipYComponents();
                        layerWindow.destroyWebrtcComponents();
                    }
                    else if (layerViewItem.layerTypeName === "Video" 
                        || layerViewItem.layerTypeName === "Audio"
                        || layerViewItem.layerTypeName === "YouTube") {
                        layerWindow.destroyPageComponents();
                        layerWindow.createAudioComponents();
                        layerWindow.createMediaComponents();
                        layerWindow.destroyStreamComponents();
                        layerWindow.destroyTextComponents();
                        layerWindow.destroyFlipYComponents();
                        layerWindow.destroyWebrtcComponents();
                    }
                    else if (layerViewItem.layerTypeName === "Stream") {
                        layerWindow.destroyPageComponents();
                        layerWindow.createAudioComponents();
                        layerWindow.destroyMediaComponents();
                        layerWindow.createStreamComponents();
                        layerWindow.destroyTextComponents();
                        layerWindow.createFlipYComponents();
                        layerWindow.destroyWebrtcComponents();
                    }
                    else if (layerViewItem.layerTypeName === "NDI") {
                        layerWindow.destroyPageComponents();
                        layerWindow.createAudioComponents();
                        layerWindow.destroyMediaComponents();
                        layerWindow.destroyStreamComponents();
                        layerWindow.destroyTextComponents();
                        layerWindow.createFlipYComponents();
                        layerWindow.destroyWebrtcComponents();
                    }
                    else if (layerViewItem.layerTypeName === "OMT") {
                        layerWindow.destroyPageComponents();
                        layerWindow.createAudioComponents();
                        layerWindow.destroyMediaComponents();
                        layerWindow.destroyStreamComponents();
                        layerWindow.destroyTextComponents();
                        layerWindow.createFlipYComponents();
                        layerWindow.destroyWebrtcComponents();
                    }
                    else if (layerViewItem.layerTypeName === "Spout") {
                        layerWindow.destroyPageComponents();
                        layerWindow.destroyAudioComponents();
                        layerWindow.destroyMediaComponents();
                        layerWindow.destroyStreamComponents();
                        layerWindow.destroyTextComponents();
                        layerWindow.createFlipYComponents();
                        layerWindow.destroyWebrtcComponents();
                    }
                    else if (layerViewItem.layerTypeName === "Capture") {
                        layerWindow.destroyPageComponents();
                        layerWindow.destroyMediaComponents();
                        layerWindow.destroyStreamComponents();
                        layerWindow.destroyTextComponents();
                        layerWindow.destroyFlipYComponents();
                        layerWindow.destroyWebrtcComponents();
                        if (layerViewItem.layerHasAudio) {
                            layerWindow.createAudioComponents();
                        } else {
                            layerWindow.destroyAudioComponents();
                        }
                    }
                    else if (layerViewItem.layerTypeName === "WebRTC") {
                        layerWindow.destroyPageComponents();
                        layerWindow.destroyMediaComponents();
                        layerWindow.destroyStreamComponents();
                        layerWindow.destroyTextComponents();
                        layerWindow.createFlipYComponents();
                        layerWindow.createWebrtcComponents();
                        // The stream's audio is optional: only show the volume controls when
                        // the layer reports audio through BaseLayer::hasAudio().
                        if (layerViewItem.layerHasAudio) {
                            layerWindow.createAudioComponents();
                        } else {
                            layerWindow.destroyAudioComponents();
                        }
                    }
                    else if (layerViewItem.layerTypeName === "Text") {
                        layerWindow.destroyPageComponents();
                        layerWindow.destroyAudioComponents();
                        layerWindow.destroyMediaComponents();
                        layerWindow.destroyStreamComponents();
                        layerWindow.createTextComponents();
                        layerWindow.destroyFlipYComponents();
                        layerWindow.destroyWebrtcComponents();
                    }
                    else {
                        layerWindow.destroyPageComponents();
                        layerWindow.destroyAudioComponents();
                        layerWindow.destroyMediaComponents();
                        layerWindow.destroyStreamComponents();
                        layerWindow.destroyTextComponents();
                        layerWindow.destroyFlipYComponents();
                        layerWindow.destroyWebrtcComponents();
                    }
                    if (layerViewItem.layerSupportsTextureDivision) {
                        layerWindow.createQRCodeComponents();
                    }
                    else {
                        layerWindow.destroyQRCodeComponents();
                    }
                }
                else {
                    layerWindow.destroyRoiComponents();
                    layerWindow.destroyPageComponents();
                    layerWindow.destroyAudioComponents();
                    layerWindow.destroyMediaComponents();
                    layerWindow.destroyStreamComponents();
                    layerWindow.destroyTextComponents();
                    layerWindow.destroyQRCodeComponents();
                    layerWindow.destroyFlipYComponents();
                    layerWindow.destroyWebrtcComponents();
                }
            }
            function onLayerValueChanged() {
                if (visibilitySlider){
                    if(visibilitySlider.value !== layerViewItem.layerVisibility){
                        visibilitySlider.syncValue(layerViewItem.layerVisibility);
                    }
                }
            }

            // The WebRTC stream's audio is optional and can appear or disappear while the
            // view is open; keep the volume controls in sync with BaseLayer::hasAudio().
            function onLayerHasAudioChanged() {
                if (layerViewItem.layerIdx !== -1 && (layerViewItem.layerTypeName === "WebRTC" || layerViewItem.layerTypeName === "Capture")) {
                    if (layerViewItem.layerHasAudio) {
                        layerWindow.createAudioComponents();
                    } else {
                        layerWindow.destroyAudioComponents();
                    }
                }
            }

            target: layerViewItem
        }
    }
}
