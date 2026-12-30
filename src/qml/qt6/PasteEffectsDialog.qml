// SPDX-License-Identifier: GPL-3.0-or-later
pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Dialog {
    id: root
    required property var deck
    signal pasted(int count)

    property var slide: null
    property var targets: []
    readonly property var source: deck.copiedEffects
    readonly property bool anyChecked: entrance.checked || exitEffects.checked || post.checked
    readonly property bool allChecked: anyChecked && (!entrance.enabled || entrance.checked)
                                       && (!exitEffects.enabled || exitEffects.checked) && (!post.enabled || post.checked)

    parent: Overlay.overlay
    anchors.centerIn: parent
    modal: true
    focus: true
    title: qsTr("Paste Effects")
    width: Math.min(480, parent ? parent.width - 24 : 480)
    height: parent ? Math.min(implicitHeight, parent.height - 24) : implicitHeight

    function openFor(layers) {
        if (!layers.length)
            return;
        slide = deck.selected;
        targets = layers;
        entrance.checked = entrance.enabled;
        exitEffects.checked = exitEffects.enabled;
        post.checked = post.enabled;
        replace.checked = true;
        open();
    }

    onAccepted: {
        if (slide && slide === deck.selected && anyChecked) {
            const ids = targets.map(layer => layer.id);
            pasted(deck.pasteEffects(ids, entrance.checked, exitEffects.checked, post.checked, append.checked));
        }
    }
    onClosed: {
        slide = null;
        targets = [];
    }

    contentItem: ScrollView {
        id: scroll
        clip: true
        contentWidth: availableWidth
        implicitHeight: form.implicitHeight

        ColumnLayout {
            id: form
            width: scroll.availableWidth
            spacing: 6

            Label {
                Layout.fillWidth: true
                text: qsTr("From “%1”").arg(root.source.title ?? "")
                textFormat: Text.PlainText
                elide: Text.ElideRight
            }
            Label {
                Layout.fillWidth: true
                text: root.targets.length === 1 ? qsTr("To “%1”").arg(root.targets[0].title)
                    : qsTr("To %1 layers · %2").arg(root.targets.length).arg(root.targets.map(layer => layer.title).join(", "))
                textFormat: Text.PlainText
                elide: Text.ElideRight
            }
            CheckBox {
                text: qsTr("All effects")
                font.bold: true
                checkState: root.allChecked ? Qt.Checked : root.anyChecked ? Qt.PartiallyChecked : Qt.Unchecked
                nextCheckState: () => root.allChecked ? Qt.Unchecked : Qt.Checked
                onClicked: {
                    const select = checked;
                    entrance.checked = select && entrance.enabled;
                    exitEffects.checked = select && exitEffects.enabled;
                    post.checked = select && post.enabled;
                }
            }
            CheckBox {
                id: entrance
                Layout.leftMargin: 22
                text: qsTr("Entrance (%1)").arg(root.source.entrance ?? 0)
                enabled: root.source.entrance > 0
            }
            CheckBox {
                id: exitEffects
                Layout.leftMargin: 22
                text: qsTr("Exit (%1)").arg(root.source.exit ?? 0)
                enabled: root.source.exit > 0
            }
            CheckBox {
                id: post
                Layout.leftMargin: 22
                text: qsTr("Post process (%1)").arg(root.source.post ?? 0)
                enabled: root.source.post > 0
            }
            RowLayout {
                RadioButton {
                    id: replace
                    text: qsTr("Replace")
                    checked: true
                }
                RadioButton {
                    id: append
                    text: qsTr("Append")
                }
            }
            Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: replace.checked ? qsTr("Replace only the selected categories.")
                    : entrance.checked || exitEffects.checked ? qsTr("Add animations to the end of each sequence.")
                    : qsTr("Keep other post effects.")
            }
            Label {
                Layout.fillWidth: true
                visible: post.checked
                wrapMode: Text.Wrap
                text: append.checked ? qsTr("Matching post effects use the copied settings on every slide.")
                                     : qsTr("Post effects apply to every slide that uses the layer.")
            }
        }
    }

    footer: DialogButtonBox {
        Button {
            text: qsTr("Cancel")
            DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
        }
        Button {
            text: qsTr("Paste")
            highlighted: true
            enabled: root.anyChecked && !!root.slide && root.slide === root.deck.selected
            DialogButtonBox.buttonRole: DialogButtonBox.AcceptRole
        }
    }
}
