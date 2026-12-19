/*
 * SPDX-FileCopyrightText: 2020 George Florea Bănuș <georgefb899@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

import QtQuick
import QtQuick.Controls

import org.kde.kirigami as Kirigami
import org.ctoolbox.cplay

Item {
    id: root

    property alias label: labelItem

    function message(text) {
        const osdFontSize = parseInt(UserInterfaceSettings.osdFontSize);
        labelItem.text = text;
        if (osdFontSize === 0) {
            return;
        }
        if (labelItem.visible) {
            timer.restart();
        } else {
            timer.start();
        }
        labelItem.visible = true;
    }

    Label {
        id: labelItem

        color: Kirigami.Theme.textColor
        font.pointSize: parseInt(UserInterfaceSettings.osdFontSize)
        padding: 5
        visible: false
        x: 10
        y: 10

        background: Rectangle {
            color: Kirigami.Theme.backgroundColor
        }
    }
    Timer {
        id: timer

        interval: 3000
        repeat: false
        running: false

        onTriggered: {
            labelItem.visible = false;
        }
    }
}
