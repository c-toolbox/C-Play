/*
 * SPDX-FileCopyrightText: 2021 George Florea Bănuș <georgefb899@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

import QtQuick
import QtQuick.Layouts

import org.kde.kirigami as Kirigami

ColumnLayout {
    id: root

    property string text: ""
    property int level: 1

    spacing: 0

    RowLayout {
        Rectangle {
            color: Kirigami.Theme.alternateBackgroundColor
            Layout.preferredHeight: 1
            Layout.preferredWidth: Kirigami.Units.gridUnit
        }
        Kirigami.Heading {
            text: root.text
            level: root.level
        }
        Rectangle {
            Layout.fillWidth: true
            color: Kirigami.Theme.alternateBackgroundColor
            Layout.preferredHeight: 1
        }
    }
}
