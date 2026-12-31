/*
 * SPDX-FileCopyrightText:
 * 2021-2026 Erik Sunden <eriksunden85@gmail.com>
 * 2020 George Florea Bănuș <georgefb899@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

import QtQuick
import QtQuick.Layouts
import QtQuick.Controls

import org.kde.kirigami as Kirigami
import org.ctoolbox.cplay

SettingsBasePage {
    id: root

    GridLayout {
        id: content

        columns: 2

        SettingsHeader {
            Layout.columnSpan: 2
            Layout.fillWidth: true
            text: qsTr("Playback settings")
        }
        Label {
            Layout.alignment: Qt.AlignRight
            text: qsTr("Media visibility at startup:")
        }
        Item {
            Layout.fillWidth: true
            Layout.preferredHeight: visibilityAtStartup.height

            DeferredSpinBox {
                id: visibilityAtStartup

                editable: true
                from: 0
                to: 100
                value: PlaybackSettings.visibility

                onValueChanged: {
                    PlaybackSettings.visibility = visibilityAtStartup.value;
                    PlaybackSettings.save();
                }
            }
        }
        Label {
            Layout.alignment: Qt.AlignRight
            text: qsTr("Set fade duration:")
        }
        RowLayout {
            DeferredSpinBox {
                id: fadeDuration

                from: 0
                to: 20000
                value: PlaybackSettings.fadeDuration

                onValueChanged: {
                    PlaybackSettings.fadeDuration = value;
                    PlaybackSettings.save();
                }
            }
            LabelWithTooltip {
                Layout.fillWidth: true
                elide: Text.ElideRight
                text: {
                    qsTr("ms = Fades out/in %1 seconds in total when loading new content").arg(Number((fadeDuration.value * 1.0) / 1000.0).toFixed(3));
                }
            }
        }
        Label {
            Layout.alignment: Qt.AlignRight
            text: qsTr("Fade to here duration:")
        }
        RowLayout {
            DeferredSpinBox {
                id: fadeToHereDuration

                from: 0
                to: 5000
                value: PlaybackSettings.fadeToHereDuration

                onValueChanged: {
                    PlaybackSettings.fadeToHereDuration = value;
                    PlaybackSettings.save();
                }
            }
            LabelWithTooltip {
                Layout.fillWidth: true
                elide: Text.ElideRight
                text: qsTr("ms = \"Fade to here\" (seek preview) fades out, seeks, plays and fades up, %1 seconds each way").arg(Number(fadeToHereDuration.value / 1000.0).toFixed(3))
            }
        }
        Label {
            Layout.alignment: Qt.AlignRight
            text: qsTr("Fade to here, longest seek wait:")
        }
        RowLayout {
            DeferredSpinBox {
                id: fadeToHereTimeout

                from: 500
                to: 30000
                value: PlaybackSettings.fadeToHereTimeout

                onValueChanged: {
                    PlaybackSettings.fadeToHereTimeout = value;
                    PlaybackSettings.save();
                }
            }
            LabelWithTooltip {
                Layout.fillWidth: true
                elide: Text.ElideRight
                text: qsTr("ms = Plays anyway when the master or a node has not shown the new time by then")
            }
        }
        Item {
            Layout.preferredHeight: 1
            Layout.preferredWidth: 1
        }
        CheckBox {
            checked: PlaybackSettings.fadeToHereAudio
            text: qsTr("Fade to here: fade the volume with the picture")

            onCheckedChanged: {
                PlaybackSettings.fadeToHereAudio = checked;
                PlaybackSettings.save();
            }
        }
        Item {
            Layout.preferredHeight: 1
            Layout.preferredWidth: 1
        }
        CheckBox {
            id: checkSyncVolumeVisibilityFading

            checked: PlaybackSettings.syncVolumeVisibilityFading
            text: qsTr("Startup: Sync media volume+visibility fading")

            onCheckedChanged: {
                PlaybackSettings.syncVolumeVisibilityFading = checked;
                PlaybackSettings.save();
            }
        }
        Item {
            Layout.preferredHeight: 1
            Layout.preferredWidth: 1
        }
        CheckBox {
            id: rewindMediaOnEOF

            checked: PlaybackSettings.rewindOnEOFwhenPause
            text: qsTr("Startup: Stop/Rewind media when end-of-file+pause")

            onCheckedChanged: {
                PlaybackSettings.rewindOnEOFwhenPause = checked;
                PlaybackSettings.save();
            }
        }
        Item {
            Layout.preferredHeight: 1
            Layout.preferredWidth: 1
        }
        CheckBox {
            id: fadeDownBeforeRewind

            checked: PlaybackSettings.fadeDownBeforeRewind
            text: qsTr("On Stop/Rewind: Fade down media visibility before")

            onCheckedChanged: {
                PlaybackSettings.fadeDownBeforeRewind = checked;
                PlaybackSettings.save();
            }
        }

        Label {
            Layout.alignment: Qt.AlignRight
            text: qsTr("Default EOF mode on file load:")
        }
        RowLayout {
            ComboBox {
                id: defaultEofModeOnFileLoadBox

                textRole: "label"

                model: ListModel {
                    id: defaultEofModeModel

                    ListElement {
                        label: "Use current EOF mode"
                        value: -1
                    }
                    ListElement {
                        label: "Pause"
                        value: 0
                    }
                    ListElement {
                        label: "Continue / Next"
                        value: 1
                    }
                    ListElement {
                        label: "Loop"
                        value: 2
                    }
                }

                Component.onCompleted: {
                    for (let i = 0; i < defaultEofModeModel.count; ++i) {
                        if (defaultEofModeModel.get(i).value === PlaybackSettings.defaultEofModeOnFileLoad) {
                            currentIndex = i;
                            break;
                        }
                    }
                }
                onActivated: function(index) {
                    PlaybackSettings.defaultEofModeOnFileLoad = model.get(index).value;
                    PlaybackSettings.save();
                }
            }
            LabelWithTooltip {
                Layout.fillWidth: true
                elide: Text.ElideRight
                text: qsTr("Used when a loaded file has no saved end-of-file mode (e.g. plain media files opened in the main player).")
            }
        }


               // Seek Small Step
        Label {
            Layout.alignment: Qt.AlignRight
            text: qsTr("Seek small step:")
        }
        Item {
            Layout.fillWidth: true
            Layout.preferredHeight: seekSmallStep.height

            DeferredSpinBox {
                id: seekSmallStep

                editable: true
                from: 0
                to: 100
                value: PlaybackSettings.seekSmallStep

                onValueChanged: {
                    PlaybackSettings.seekSmallStep = seekSmallStep.value;
                    PlaybackSettings.save();
                }
            }
        }

        // Seek Medium Step
        Label {
            Layout.alignment: Qt.AlignRight
            text: qsTr("Seek medium step:")
        }
        Item {
            Layout.fillWidth: true
            Layout.preferredHeight: seekMediumStep.height

            DeferredSpinBox {
                id: seekMediumStep

                editable: true
                from: 0
                to: 100
                value: PlaybackSettings.seekMediumStep

                onValueChanged: {
                    PlaybackSettings.seekMediumStep = seekMediumStep.value;
                    PlaybackSettings.save();
                }
            }
        }

        // Seek Big Step
        Label {
            Layout.alignment: Qt.AlignRight
            text: qsTr("Seek big step:")
        }
        Item {
            Layout.fillWidth: true
            Layout.preferredHeight: seekBigStep.height

            DeferredSpinBox {
                id: seekBigStep

                editable: true
                from: 0
                to: 100
                value: PlaybackSettings.seekBigStep

                onValueChanged: {
                    PlaybackSettings.seekBigStep = seekBigStep.value;
                    PlaybackSettings.save();
                }
            }
        }

        SettingsHeader {
            Layout.columnSpan: 2
            Layout.fillWidth: true
            text: qsTr("Sync correction")
            level: 4
        }

        Item {
            Layout.preferredHeight: 1
            Layout.preferredWidth: 1
        }
        CheckBox {
            id: useThresholdToSyncTimePositionCheckbox

            enabled: !useFrameSyncCorrectionCheckbox.checked
            checked: PlaybackSettings.useThresholdToSyncTimePosition
            text: qsTr("Use position threshold when frame sync correction is off")

            onCheckedChanged: {
                PlaybackSettings.useThresholdToSyncTimePosition = checked;
                PlaybackSettings.save();
            }
        }
        Label {
            Layout.alignment: Qt.AlignRight
            text: qsTr("Time position sync threshold:")
        }
        RowLayout {
            DeferredSpinBox {
                id: timeThresholdSaving

                enabled: useThresholdToSyncTimePositionCheckbox.enabled && useThresholdToSyncTimePositionCheckbox.checked
                from: 100
                to: 5000
                value: PlaybackSettings.thresholdToSyncTimePosition

                onValueChanged: {
                    PlaybackSettings.thresholdToSyncTimePosition = value;
                    PlaybackSettings.save();
                }
            }
            LabelWithTooltip {
                Layout.fillWidth: true
                elide: Text.ElideRight
                text: {
                    qsTr("ms = Set time position if it is %1 seconds off from master").arg(Number((timeThresholdSaving.value * 1.0) / 1000.0).toFixed(3));
                }
            }
        }
        Label {
            Layout.alignment: Qt.AlignRight
            text: qsTr("Time position skip iterations:")
        }
        RowLayout {
            DeferredSpinBox {
                id: timeSkipIterations

                enabled: useThresholdToSyncTimePositionCheckbox.enabled && useThresholdToSyncTimePositionCheckbox.checked
                from: 1
                to: 500
                value: PlaybackSettings.thresholdToSyncTimeSkipSets

                onValueChanged: {
                    PlaybackSettings.thresholdToSyncTimeSkipSets = value;
                    PlaybackSettings.save();
                }
            }
            LabelWithTooltip {
                Layout.fillWidth: true
                elide: Text.ElideRight
                text: {
                    timeSkipIterations.value > 1 ? qsTr("Performing time correction every %1th time.").arg(Number((timeSkipIterations.value))) : qsTr("Performing time correction every time.");
                }
            }
        }
        Item {
            Layout.preferredHeight: Kirigami.Units.gridUnit
            Layout.preferredWidth: Kirigami.Units.gridUnit
        }
        CheckBox {
            id: applyThresholdSyncOnLoopOnlyCheckbox

            Layout.fillWidth: true
            checked: PlaybackSettings.applyThresholdSyncOnLoopOnly
            enabled: useThresholdToSyncTimePositionCheckbox.enabled && useThresholdToSyncTimePositionCheckbox.checked
            text: qsTr("Apply sync threshold when looping(or beginning of video) only")

            onCheckedChanged: {
                PlaybackSettings.applyThresholdSyncOnLoopOnly = checked;
                PlaybackSettings.save();
            }
        }
        Item {
            Layout.preferredHeight: Kirigami.Units.gridUnit
            Layout.preferredWidth: Kirigami.Units.gridUnit
        }
        RowLayout {
            DeferredSpinBox {
                id: timeCheckThresholdOnLoopBox

                enabled: applyThresholdSyncOnLoopOnlyCheckbox.checked && applyThresholdSyncOnLoopOnlyCheckbox.enabled
                from: 0
                to: 20000
                value: PlaybackSettings.timeToCheckThresholdSyncAfterLoop

                onValueChanged: {
                    PlaybackSettings.timeToCheckThresholdSyncAfterLoop = value;
                    PlaybackSettings.save();
                }
            }
            LabelWithTooltip {
                Layout.fillWidth: true
                elide: Text.ElideRight
                text: {
                    qsTr("ms = Stops checking threshold sync %1 seconds after video start").arg(Number((timeCheckThresholdOnLoopBox.value * 1.0) / 1000.0).toFixed(3));
                }
            }
        }

        Item {
            Layout.preferredHeight: 1
            Layout.preferredWidth: 1
        }
        RowLayout {
            CheckBox {
                id: useFrameSyncCorrectionCheckbox

                checked: PlaybackSettings.useFrameSyncCorrection
                text: qsTr("Use frame sync correction")

                onCheckedChanged: {
                    PlaybackSettings.useFrameSyncCorrection = checked;
                    PlaybackSettings.save();
                }
            }
            Button {
                text: qsTr("Restore 8K preset")
                ToolTip.visible: hovered
                ToolTip.text: qsTr("One speed for all main video nodes, limited to 3%, with a 25 ms tolerance and zero offset.")
                onClicked: {
                    PlaybackSettings.frameSyncMaxSpeedAdjust = PlaybackSettings.defaultFrameSyncMaxSpeedAdjustValue;
                    PlaybackSettings.frameSyncSpeedAdjustThreshold = PlaybackSettings.defaultFrameSyncSpeedAdjustThresholdValue;
                    PlaybackSettings.frameSyncInitialOffset = PlaybackSettings.defaultFrameSyncInitialOffsetValue;
                    PlaybackSettings.frameSyncSeekThreshold = PlaybackSettings.defaultFrameSyncSeekThresholdValue;
                    PlaybackSettings.useFrameSyncCorrection = PlaybackSettings.defaultUseFrameSyncCorrectionValue;
                    PlaybackSettings.save();
                }
            }
        }
        Label {
            Layout.alignment: Qt.AlignRight
            text: qsTr("Frame sync seek threshold:")
        }
        RowLayout {
            DeferredSpinBox {
                id: frameSyncSeekThresholdBox

                enabled: useFrameSyncCorrectionCheckbox.checked
                from: 0
                to: 60
                value: PlaybackSettings.frameSyncSeekThreshold

                onValueChanged: {
                    PlaybackSettings.frameSyncSeekThreshold = value;
                    PlaybackSettings.save();
                }
            }
            LabelWithTooltip {
                Layout.fillWidth: true
                elide: Text.ElideRight
                text: frameSyncSeekThresholdBox.value === 0
                    ? qsTr("Shared main video speed. No automatic drift seeks.")
                    : qsTr("s of drift before a hard seek (0 for speed correction only)")
            }
        }
        Label {
            Layout.alignment: Qt.AlignRight
            text: qsTr("Frame sync in-sync threshold:")
        }
        RowLayout {
            DeferredSpinBox {
                id: frameSyncSpeedAdjustThresholdBox

                enabled: useFrameSyncCorrectionCheckbox.checked
                from: 10
                to: 500
                value: PlaybackSettings.frameSyncSpeedAdjustThreshold * 1000

                onValueChanged: {
                    PlaybackSettings.frameSyncSpeedAdjustThreshold = frameSyncSpeedAdjustThresholdBox.value / 1000.0;
                    PlaybackSettings.save();
                }
            }
            LabelWithTooltip {
                Layout.fillWidth: true
                elide: Text.ElideRight
                text: {
                    qsTr("ms = Considered in sync if time difference is below %1 ms").arg(Number((frameSyncSpeedAdjustThresholdBox.value * 1.0)).toFixed(0));
                }
            }
        }
        Label {
            Layout.alignment: Qt.AlignRight
            text: qsTr("Frame sync max speed adjustment:")
        }
        RowLayout {
            DeferredSpinBox {
                id: frameSyncMaxSpeedAdjustBox

                enabled: useFrameSyncCorrectionCheckbox.checked
                from: 1
                to: 100
                value: PlaybackSettings.frameSyncMaxSpeedAdjust * 100

                onValueChanged: {
                    PlaybackSettings.frameSyncMaxSpeedAdjust = frameSyncMaxSpeedAdjustBox.value / 100.0;
                    PlaybackSettings.save();
                }
            }
            LabelWithTooltip {
                Layout.fillWidth: true
                elide: Text.ElideRight
                text: {
                    qsTr("% = Maximum speed change (e.g. 50 = 50%% faster/slower)");
                }
            }
        }
        Label {
            Layout.alignment: Qt.AlignRight
            text: qsTr("Frame sync initial offset:")
        }
        RowLayout {
            DeferredSpinBox {
                id: frameSyncInitialOffsetBox

                enabled: useFrameSyncCorrectionCheckbox.checked
                from: 0
                to: 1000
                value: PlaybackSettings.frameSyncInitialOffset * 1000

                onValueChanged: {
                    PlaybackSettings.frameSyncInitialOffset = frameSyncInitialOffsetBox.value / 1000.0;
                    PlaybackSettings.save();
                }
            }
            LabelWithTooltip {
                Layout.fillWidth: true
                elide: Text.ElideRight
                text: {
                    qsTr("ms = Initial offset applied to target position on slaves");
                }
            }
        }

        SettingsHeader {
            Layout.columnSpan: 2
            Layout.fillWidth: true
            text: qsTr("Loaded MPV configuration")
            level: 4
        }
        Label {
            Layout.alignment: Qt.AlignRight
            text: qsTr("Loaded configuration:")
        }
        Label {
            Layout.fillWidth: true
            text: ConfigModel.mpvConfFolder !== ""
                  ? CPlay.loadedMpvConfiguration() + " " + qsTr("(from --mpvconf command-line option)")
                  : CPlay.loadedMpvConfiguration()
        }
        Label {
            Layout.alignment: Qt.AlignRight
            text: qsTr("Startup configuration:")
        }
        RowLayout {
            ComboBox {
                id: mpvConfigComboBox

                model: CPlay.mpvConfigurations()

                Component.onCompleted: currentIndex = find(PlaybackSettings.mpvConfigFolder)
                onActivated: {
                    PlaybackSettings.mpvConfigFolder = currentText;
                    PlaybackSettings.save();
                    conTextArea.shownConfiguration = currentText;
                }
            }
            ToolButton {
                enabled: mpvConfigComboBox.currentIndex >= 0
                focusPolicy: Qt.NoFocus
                icon.height: 16
                icon.name: "edit-copy"
                text: ""

                ToolTip.text: qsTr("Copy command line option") + ": --mpvconf " + mpvConfigComboBox.currentText
                ToolTip.visible: hovered
                ToolTip.delay: 500

                onClicked: CPlay.copyToClipboard("--mpvconf " + mpvConfigComboBox.currentText)
            }
            LabelWithTooltip {
                Layout.fillWidth: true
                elide: Text.ElideRight
                font.italic: true
                text: qsTr("Requires restart. Also used by the nodes. A --mpvconf command-line option takes priority.")
            }
        }
        // Render API ComboBox - only visible when --mpvapi is NOT set
        Label {
            visible: root.video.renderApiOpenglNextSupported() && !root.video.commandLineApiOverride()
            Layout.alignment: Qt.AlignRight
            text: qsTr("Render API:")
        }
        RowLayout {
            visible: root.video.renderApiOpenglNextSupported() && !root.video.commandLineApiOverride()

            ComboBox {
                id: renderApiComboBox

                textRole: "label"

                model: ListModel {
                    id: renderApiModel

                    ListElement {
                        label: "OpenGL"
                        value: 0
                    }
                    ListElement {
                        label: "OpenGL Next"
                        value: 1
                    }
                }

                Component.onCompleted: {
                    for (let i = 0; i < renderApiModel.count; ++i) {
                        if (renderApiModel.get(i).value === PlaybackSettings.renderApiType) {
                            currentIndex = i;
                            break;
                        }
                    }
                }
                onActivated: function(index) {
                    PlaybackSettings.renderApiType = model.get(index).value;
                    PlaybackSettings.save();
                }
            }
            LabelWithTooltip {
                Layout.fillWidth: true
                font.italic: true
                text: qsTr("Requires restart to take effect.")
            }
        }
        // Command-line API override status label - shown when --mpvapi IS set
        Item {
            visible: root.video.commandLineApiOverride() && root.video.renderApiOpenglNextSupported()
            Layout.fillWidth: true
        }
        Label {
            visible: root.video.commandLineApiOverride() && root.video.renderApiOpenglNextSupported()
            Layout.fillWidth: true
            font.italic: true
            color: "darkorange"
            text: qsTr("Render API overridden by --mpvapi command-line option") + ": " + (root.video.commandLineApiType() === 0 ? "OpenGL" : "OpenGL Next")
        }
        Label {
            Layout.alignment: Qt.AlignRight | Qt.AlignTop
            text: conTextArea.shownConfiguration === CPlay.loadedMpvConfiguration()
                  ? qsTr("Files of '%1' (loaded):").arg(conTextArea.shownConfiguration)
                  : qsTr("Files of '%1':").arg(conTextArea.shownConfiguration)
        }
        ScrollView {
            id: confText
            clip: true

            Layout.fillWidth: true

            TextArea {
                id: conTextArea

                // Starts with the loaded configuration, then follows the startup selection
                property string shownConfiguration: CPlay.loadedMpvConfiguration()

                Layout.fillWidth: true
                readOnly: true
                text: shownConfiguration === CPlay.loadedMpvConfiguration()
                      ? root.video.getReadableExternalConfiguration()
                      : root.video.getReadableExternalConfiguration(shownConfiguration)
            }
        }
    }
}
