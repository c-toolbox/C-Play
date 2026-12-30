// SPDX-License-Identifier: GPL-3.0-or-later
pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.ctoolbox.cplay

Dialog {
    id: root
    parent: Overlay.overlay
    anchors.centerIn: parent
    modal: true
    focus: true
    title: qsTr("Default slide transition")
    standardButtons: Dialog.Ok | Dialog.Cancel
    width: Math.min(parent.width - 24, Kirigami.Units.gridUnit * 26)
    height: Math.min(parent.height - 24, implicitHeight)

    property var slide: null
    property var choices: []
    property int preset: 1
    property int limitMs: 0
    readonly property bool spatial: preset !== 1
    readonly property bool directional: !!slide && slide.effectPresetUsesDirection(preset)
    readonly property bool feathered: !!slide && slide.effectPresetUsesFeather(preset)

    function openFor(target) {
        if (!target)
            return;
        slide = target;
        const names = target.effectPresetNames();
        const list = [{ id: 1, name: names[1] }];
        for (let i = 0; i < names.length; ++i) {
            if (target.effectPresetCategory(i) === 6)
                list.push({ id: i, name: names[i] });
        }
        choices = list;
        const steps = slide.introStepStarts();
        limitMs = slide.hasTimeline && slide.hasTimelineKeyframes() ? slide.introDuration() : 0;
        if (steps.length && slide.hasTimeline)
            limitMs = Math.min(limitMs, steps[0]);
        const settings = slide.slideTransition;
        preset = settings.preset;
        duration.value = settings.durationMs;
        direction.currentIndex = settings.direction;
        feather.value = Math.round(settings.feather * 100);
        open();
    }

    onAccepted: {
        if (slide)
            slide.slideTransition = { preset: preset, durationMs: duration.value,
                                      direction: direction.currentIndex, feather: feather.value / 100 };
    }
    onClosed: slide = null

    contentItem: ScrollView {
        id: scroll
        clip: true
        contentWidth: availableWidth
        implicitHeight: form.implicitHeight

        ColumnLayout {
            id: form
            width: scroll.availableWidth - Kirigami.Units.smallSpacing
            spacing: Kirigami.Units.smallSpacing

            Label {
                Layout.fillWidth: true
                text: qsTr("Applies when entering this slide. Layer entrances, exits and keyframes take priority. Layers kept across both slides stay in place.")
                wrapMode: Text.WordWrap
            }
            GridLayout {
                Layout.fillWidth: true
                columns: 4
                Repeater {
                    model: root.choices
                    EffectPreviewTile {
                        required property var modelData
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        checked: root.preset === preset
                        preset: modelData.id
                        name: modelData.name
                        onChosen: root.preset = preset
                    }
                }
            }
            Label {
                Layout.fillWidth: true
                visible: !root.spatial
                text: qsTr("Fade uses the existing slide timing.")
                wrapMode: Text.WordWrap
            }
            GridLayout {
                visible: root.spatial
                Layout.fillWidth: true
                columns: 2
                Label { text: qsTr("Duration (ms)") }
                SpinBox {
                    id: duration
                    editable: true
                    from: 1
                    to: 60000
                    stepSize: 100
                    Layout.fillWidth: true
                }
                Label { visible: root.directional; text: qsTr("From") }
                ComboBox {
                    id: direction
                    visible: root.directional
                    Layout.fillWidth: true
                    model: root.slide ? root.slide.effectDirectionNames() : []
                }
                Label { visible: root.feathered; text: qsTr("Feather (%)") }
                SpinBox {
                    id: feather
                    visible: root.feathered
                    editable: true
                    from: 0
                    to: 100
                    Layout.fillWidth: true
                }
            }
            Label {
                Layout.fillWidth: true
                visible: root.spatial && root.limitMs > 0 && duration.value > root.limitMs
                text: qsTr("The first timeline step limits this transition to %1 ms.").arg(root.limitMs)
                wrapMode: Text.WordWrap
            }
        }
    }
}
