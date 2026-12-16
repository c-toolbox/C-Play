/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

import QtQuick
import QtQuick.Window
import QtQuick.Layouts
import QtQuick.Controls

import org.kde.kirigami as Kirigami
import org.ctoolbox.cplay

// Fisheye crop of the main video: a video that is a rectangle cut from a fisheye image,
// placed back where it belongs on the dome. Saved in C-Play files.
Kirigami.ApplicationWindow {
    id: root

    color: Kirigami.Theme.alternateBackgroundColor
    height: cropEditor.cropOn ? 300 : 170
    minimumWidth: 480
    title: qsTr("Main Video Fisheye Crop")
    visible: false
    width: 520

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: Kirigami.Units.largeSpacing
        spacing: Kirigami.Units.largeSpacing

        Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: mpv.gridToMapOn === 2
                ? qsTr("The main video is a rectangle cut from a fisheye image. Save a C-Play file to keep these values with the video.")
                : qsTr("The fisheye crop is used when the grid mode of the main video is Dome.")
            font.italic: mpv.gridToMapOn !== 2
        }

        FisheyeCropEditor {
            id: cropEditor

            Layout.fillWidth: true
            crop: mpv.fisheyeCrop
            readSgctConfig: function (url) { return mpv.fisheyeWindowsInSgctConfig(url); }
            dialogParent: root
            onValueEdited: (key, value) => mpv.setFisheyeCropValue(key, value)
            onCropImported: (values) => mpv.fisheyeCrop = values
        }

        Item {
            Layout.fillHeight: true
        }
    }
}
