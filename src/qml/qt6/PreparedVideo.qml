// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import org.ctoolbox.cplay
import org.kde.kirigami as Kirigami

Pane {
    id: panel

    required property MpvObject player
    property bool showPreview: true
    property real maximumHeight: 24 * Kirigami.Units.gridUnit
    readonly property real minimumPanelWidth: leftPadding + rightPadding + timeField.Layout.preferredWidth
                                              + durationLabel.implicitWidth + fadeButton.Layout.minimumWidth
                                              + 2 * Kirigami.Units.smallSpacing
    readonly property var cue: player.standby
    readonly property bool ready: cue.state === "ready"
    readonly property string file: player.playlistModel.mediaFile(cue.index)
    readonly property real start: timeline.pressed ? timeline.value : cue.position

    visible: showPreview && (ready || cue.state === "loading")
    height: Math.min(implicitHeight, maximumHeight)
    padding: Kirigami.Units.largeSpacing

    background: Rectangle {
        color: Kirigami.Theme.backgroundColor
        border.color: Kirigami.Theme.highlightColor
        border.width: 2
        radius: Kirigami.Units.smallSpacing
        opacity: 0.95
    }

    function stamp(seconds, precise) {
        const ms = Math.round(seconds * 1000)
        const pad = n => String(n).padStart(2, "0")
        const hours = Math.floor(ms / 3600000)
        return (hours ? pad(hours) + ":" : "") + pad(Math.floor(ms / 60000) % 60)
                + ":" + pad(Math.floor(ms / 1000) % 60)
                + (precise ? "." + String(ms % 1000).padStart(3, "0") : "")
    }

    function commit(id, seconds) {
        if (ready && id === cue.id && Number.isFinite(seconds)) {
            const target = Math.round(seconds * 1000) / 1000
            if (!player.seekPreparedVideo(id, target))
                errorTip.show(qsTr("Could not change the start time"), 2500)
        }
        timeline.value = cue.position
        timeField.text = stamp(cue.position, true)
    }

    onStartChanged: if (!timeField.activeFocus) timeField.text = stamp(start, true)
    onCueChanged: {
        if (!timeline.pressed)
            timeline.value = cue.position
        if (timeField.editId !== cue.id)
            timeField.focus = false
    }

    contentItem: ColumnLayout {
        spacing: Kirigami.Units.smallSpacing

        RowLayout {
            Layout.fillWidth: true
            spacing: Kirigami.Units.smallSpacing
            BusyIndicator {
                visible: !panel.ready
                running: visible
                Layout.preferredWidth: Kirigami.Units.iconSizes.small
                Layout.preferredHeight: Kirigami.Units.iconSizes.small
            }
            Label {
                Layout.fillWidth: true
                elide: Text.ElideMiddle
                textFormat: Text.PlainText
                font.bold: true
                readonly property string title: panel.player.playlistModel.mediaTitle(panel.cue.index) || panel.file.split(/[\\/]/).pop()
                text: panel.ready ? qsTr("Prepared: %1").arg(title) : qsTr("Preparing %1…").arg(title)
            }
            ToolButton {
                objectName: "preparedDiscard"
                icon.name: "dialog-cancel"
                Accessible.name: qsTr("Discard prepared video")
                ToolTip.text: Accessible.name
                ToolTip.visible: hovered
                ToolTip.delay: Kirigami.Units.toolTipDelay
                onClicked: panel.player.discardVideo(panel.cue.id)
            }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.preferredHeight: panel.availableWidth * 9 / 16
            color: "black"
            PreparedVideoView {
                objectName: "preparedPicture"
                anchors.fill: parent
                mpvObject: panel.player
            }
            // While dragging use the existing asynchronous seek pictures. Only
            // release commits a seek to the paused decoder and the cluster.
            Image {
                id: scrub
                anchors.fill: parent
                fillMode: Image.PreserveAspectFit
                asynchronous: true
                cache: false
                visible: timeline.pressed && status === Image.Ready
                Timer {
                    interval: 100
                    running: timeline.pressed && panel.visible
                    repeat: true
                    onTriggered: {
                        if (scrub.status !== Image.Loading)
                            scrub.source = "image://seekpreview/480/" + panel.start.toFixed(3) + "/" + encodeURIComponent(panel.file)
                    }
                }
            }
        }
        ComboBox {
            id: sectionPicker
            objectName: "preparedSection"
            Accessible.name: qsTr("Prepared video section")
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            visible: count > 1
            enabled: panel.ready && panel.cue.seekable
            model: {
                const choices = [qsTr("No section")]
                const sections = panel.player.preparedSections
                for (let index = 0; index < sections.length; ++index) {
                    const section = sections[index]
                    const title = section.title || qsTr("Section %1").arg(index + 1)
                    choices.push(panel.stamp(section.start, false) + "  " + title)
                }
                return choices
            }
            currentIndex: panel.cue.section + 1
            onActivated: index => {
                if (!panel.player.selectPreparedSection(panel.cue.id, index - 1)) {
                    currentIndex = Qt.binding(() => panel.cue.section + 1)
                    sectionError.show(qsTr("Cannot prepare this section"), 2500)
                }
            }
            ToolTip { id: sectionError }
        }
        HProgressBar {
            id: timeline
            objectName: "preparedTimeline"
            Accessible.name: qsTr("Prepared video start time")
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            property int dragId: 0
            readonly property bool showRange: to > 0 && (panel.cue.section >= 0 || panel.cue.from > 0 || panel.cue.to < to)
            enabled: panel.ready && panel.cue.seekable && to > 0
            previewEnabled: false // The picture above already follows the drag.
            to: panel.cue.duration
            sectionStart: showRange ? panel.cue.from : -1
            sectionEnd: showRange ? panel.cue.to : -1
            value: panel.cue.position
            onToChanged: if (!pressed) value = panel.cue.position
            onPressedChanged: {
                if (pressed)
                    dragId = panel.cue.id
                else {
                    scrub.source = ""
                    panel.commit(dragId, value)
                }
            }
            onMoved: if (!pressed) panel.commit(panel.cue.id, value)
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: Kirigami.Units.smallSpacing
            Label {
                text: qsTr("Start at")
                visible: panel.availableWidth >= implicitWidth + timeField.Layout.preferredWidth
                         + durationLabel.implicitWidth + fadeButton.implicitWidth + 3 * parent.spacing
            }
            TextField {
                id: timeField
                objectName: "preparedStart"
                property int editId: 0
                Accessible.name: qsTr("Start at")
                Layout.preferredWidth: Math.ceil(timeMetrics.advanceWidth) + leftPadding + rightPadding + Kirigami.Units.smallSpacing
                TextMetrics {
                    id: timeMetrics
                    font: timeField.font
                    text: timeline.to >= 3600 ? "00:00:00.000" : "00:00.000"
                }
                enabled: timeline.enabled
                text: panel.stamp(panel.start, true)
                horizontalAlignment: Text.AlignHCenter
                selectByMouse: true
                onActiveFocusChanged: if (activeFocus) {
                    editId = panel.cue.id
                    selectAll()
                }
                onEditingFinished: {
                    const input = text.trim()
                    if (/^(?:\d+:)?(?:\d+:)?\d+(?:[.,]\d{1,3})?$/.test(input)) {
                        const seconds = input.replace(",", ".").split(":").reduce((v, part) => 60 * v + Number(part), 0)
                        panel.commit(editId, seconds)
                    } else {
                        text = panel.stamp(panel.cue.position, true)
                        errorTip.show(qsTr("Enter seconds or hh:mm:ss.sss"), 2500)
                    }
                }
                Keys.onEscapePressed: {
                    text = panel.stamp(panel.cue.position, true)
                    focus = false
                }
                ToolTip { id: errorTip }
            }
            Label {
                id: durationLabel
                Layout.fillWidth: true
                Layout.minimumWidth: implicitWidth
                text: timeline.to > 0 ? "/ " + panel.stamp(timeline.to, false) : ""
            }
            Button {
                id: fadeButton
                objectName: "preparedFade"
                Layout.minimumWidth: implicitContentWidth + leftPadding + rightPadding
                enabled: panel.ready && !timeline.pressed
                text: qsTr("Fade")
                onClicked: panel.player.takeVideo(panel.cue.id, 1)
                ToolTip.text: qsTr("Play the prepared video and crossfade picture and sound")
                ToolTip.visible: hovered
                ToolTip.delay: Kirigami.Units.toolTipDelay
            }
        }
    }
}
