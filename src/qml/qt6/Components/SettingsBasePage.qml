/*
 * SPDX-FileCopyrightText: 2021 George Florea Bănuș <georgefb899@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

import QtQuick
import QtQml
import org.ctoolbox.cplay

import org.kde.kirigami as Kirigami

Kirigami.ScrollablePage {
    id: root

    required property Main hostWindow
    readonly property MpvVideo video: hostWindow.video

    property bool hasHelp: true
    property string helpUrl: "https://c-toolbox.github.io/C-Play/versions/v_2_4/"

    actions: [
        Kirigami.Action {
            enabled: root.hasHelp
            icon.name: "system-help"
            text: qsTr("Help!")

            onTriggered: Qt.openUrlExternally(root.helpUrl)
        }
    ]
}
