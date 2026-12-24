/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

import org.kde.kirigami as Kirigami
import org.ctoolbox.cplay

// Is everything ready for the show? Missing files, layers that are not loaded and nodes that
// have problems, on this computer and on every node. Checked for as long as the window is open.
Kirigami.ApplicationWindow {
    id: root

    required property Main hostWindow

    // Left and right of the rows and of the headings above them.
    readonly property real rowPadding: Kirigami.Units.largeSpacing
    readonly property color stateColor: PreShow.state === "problems" ? Kirigami.Theme.negativeTextColor
                                      : PreShow.state === "ready" ? Kirigami.Theme.positiveTextColor
                                      : PreShow.state === "waiting" ? Kirigami.Theme.neutralTextColor
                                      : Kirigami.Theme.textColor

    function notLoadedText(count) {
        return count === 1 ? qsTr("1 layer is not loaded yet") : qsTr("%1 layers are not loaded yet").arg(count);
    }

    // Selects the layer of a row in the slides and layers panels.
    function selectLayer(row) {
        if (row.slideIdx < -1)
            return;
        const window = root.hostWindow;
        if (window.slidesPanel.state === "hidden")
            window.playerActions.toggleSlidesAction.trigger();
        if (window.layersPanel.state === "hidden")
            window.playerActions.toggleLayersAction.trigger();
        CPlay.slides.selectedSlideIdx = row.slideIdx;
        window.layersPanel.layersView.forceLayout();
        window.layersPanel.layersView.currentIndex = row.row;
    }

    color: Kirigami.Theme.backgroundColor
    height: 560
    minimumHeight: 320
    minimumWidth: 640
    title: qsTr("Pre-show Check")
    visible: false
    width: 940

    onVisibleChanged: PreShow.active = visible

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: Kirigami.Units.largeSpacing
        spacing: Kirigami.Units.largeSpacing

        RowLayout {
            Layout.fillWidth: true
            spacing: Kirigami.Units.largeSpacing

            Kirigami.Icon {
                Layout.preferredHeight: Kirigami.Units.iconSizes.medium
                Layout.preferredWidth: Kirigami.Units.iconSizes.medium
                source: PreShow.state === "problems" ? "dialog-error"
                      : PreShow.state === "ready" ? "task-complete"
                      : PreShow.state === "waiting" ? "dialog-warning" : "view-refresh"
            }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 0

                Label {
                    id: headline

                    Layout.fillWidth: true
                    color: root.stateColor
                    font.bold: true
                    font.pointSize: 16
                    text: PreShow.state === "problems" ? (PreShow.problemCount === 1 ? qsTr("1 problem") : qsTr("%1 problems").arg(PreShow.problemCount))
                        : PreShow.state === "ready" ? qsTr("Ready")
                        : PreShow.state === "waiting" ? qsTr("Not everything is loaded") : qsTr("Checking...")
                    wrapMode: Text.WordWrap
                }
                Label {
                    Layout.fillWidth: true
                    text: PreShow.state === "ready" ? qsTr("No files are missing and every layer is loaded")
                        : PreShow.state === "waiting" ? qsTr("No problems found, but %1").arg(root.notLoadedText(PreShow.waitingCount))
                        : PreShow.waitingCount > 0 ? qsTr("Also, %1").arg(root.notLoadedText(PreShow.waitingCount)) : ""
                    visible: text !== ""
                    wrapMode: Text.WordWrap
                }
            }
            Button {
                enabled: !CPlay.slides.preLoadLayers
                icon.name: "address-book-new"
                text: CPlay.slides.preLoadLayers ? qsTr("Loading All Layers") : qsTr("Load All Layers")
                visible: PreShow.waitingCount > 0

                onClicked: {
                    CPlay.slides.preLoadLayers = true;
                    PreShow.check();
                }

                ToolTip {
                    text: qsTr("Loads the layers of every slide now, instead of shortly before they are shown. Turns on Preload Layers, as the button in the slides panel does.")
                }
            }
            Button {
                icon.name: "view-refresh"
                text: qsTr("Check Again")

                onClicked: PreShow.check()

                ToolTip {
                    text: qsTr("The check is also repeated every other second while this window is open")
                }
            }
        }

        // One entry per computer.
        Flow {
            Layout.fillWidth: true
            spacing: Kirigami.Units.smallSpacing

            Repeater {
                model: PreShow.computers

                delegate: Rectangle {
                    id: computer

                    required property var modelData

                    border.color: computer.modelData.ok ? Kirigami.Theme.disabledTextColor : Kirigami.Theme.negativeTextColor
                    border.width: 1
                    color: "transparent"
                    height: computerText.implicitHeight + 2 * Kirigami.Units.smallSpacing
                    radius: 3
                    width: Math.min(parent.width, computerText.implicitWidth + 4 * Kirigami.Units.smallSpacing)

                    Label {
                        id: computerText

                        anchors.centerIn: parent
                        elide: Text.ElideRight
                        horizontalAlignment: Text.AlignHCenter
                        text: "<b>" + computer.modelData.name + "</b><br>" + computer.modelData.status
                        textFormat: Text.StyledText
                        width: Math.min(implicitWidth, computer.parent.width - 4 * Kirigami.Units.smallSpacing)
                    }
                }
            }
        }

        RowLayout {
            Layout.fillWidth: false // layouts fill the width unless told not to
            Layout.leftMargin: root.rowPadding
            Layout.preferredWidth: rowsView.width - 2 * root.rowPadding
            spacing: Kirigami.Units.largeSpacing
            visible: rowsView.count > 0

            Label { text: qsTr("Problem"); font.bold: true; Layout.preferredWidth: 180 }
            Label { text: qsTr("Slide"); font.bold: true; Layout.preferredWidth: 130 }
            Label { text: qsTr("Layer"); font.bold: true; Layout.preferredWidth: 150 }
            Label { text: qsTr("File"); font.bold: true; Layout.fillWidth: true; Layout.preferredWidth: 200 }
            Label { text: qsTr("Where"); font.bold: true; Layout.preferredWidth: 140 }
        }

        ScrollView {
            Layout.fillHeight: true
            Layout.fillWidth: true

            ListView {
                id: rowsView

                // The rows are replaced when something changed: stay where the user was reading.
                property real keepY: 0

                clip: true
                model: PreShow.rows

                onModelChanged: Qt.callLater(() => {
                    rowsView.contentY = Math.max(0, Math.min(rowsView.keepY, rowsView.contentHeight - rowsView.height));
                })
                onMovementEnded: keepY = contentY

                delegate: ItemDelegate {
                    id: rowItem

                    required property int index
                    required property var modelData
                    readonly property bool problem: modelData.kind !== "waiting"

                    // Nothing to select for a node or a file outside the slides.
                    hoverEnabled: modelData.slideIdx >= -1
                    leftPadding: root.rowPadding
                    rightPadding: root.rowPadding
                    width: ListView.view.width

                    contentItem: RowLayout {
                        spacing: Kirigami.Units.largeSpacing

                        Label {
                            Layout.fillWidth: rowItem.modelData.kind === "node"
                            Layout.preferredWidth: 180
                            color: rowItem.problem ? Kirigami.Theme.negativeTextColor : Kirigami.Theme.neutralTextColor
                            text: rowItem.modelData.problem
                            wrapMode: Text.WordWrap
                        }
                        Label { text: rowItem.modelData.slide; elide: Text.ElideRight; Layout.preferredWidth: 130; visible: rowItem.modelData.kind !== "node" }
                        Label { text: rowItem.modelData.layer; elide: Text.ElideRight; Layout.preferredWidth: 150; visible: rowItem.modelData.kind !== "node" }
                        Label { text: rowItem.modelData.path; elide: Text.ElideMiddle; Layout.fillWidth: true; Layout.preferredWidth: 200; visible: rowItem.modelData.kind !== "node" }
                        Label { text: rowItem.modelData.where; elide: Text.ElideRight; Layout.preferredWidth: 140 }
                    }

                    onClicked: root.selectLayer(modelData)

                    ToolTip.delay: 600
                    ToolTip.text: (modelData.path !== "" ? modelData.path + "\n" : "") + modelData.where
                                  + (modelData.slideIdx >= -1 ? "\n" + qsTr("Click to select the layer") : "")
                    ToolTip.visible: hovered
                }
            }
        }
    }
}
