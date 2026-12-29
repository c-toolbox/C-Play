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

    required property MpvVideo video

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
            text: root.video.gridToMapOn === 2
                ? qsTr("The main video is a rectangle cut from a fisheye image. Save a C-Play file to keep these values with the video.")
                : qsTr("The fisheye crop is used when the grid mode of the main video is Dome.")
            font.italic: root.video.gridToMapOn !== 2
        }

        FisheyeCropEditor {
            id: cropEditor

            Layout.fillWidth: true
            crop: root.video.fisheyeCrop
            readSgctConfig: function (url) { return root.video.fisheyeWindowsInSgctConfig(url); }
            dialogParent: root
            onValueEdited: (key, value) => {
                root.video.setFisheyeCropValue(key, value);
                root.video.playSectionsModel.currentEditItemIsEdited = true;
            }
            onCropImported: (values) => {
                root.video.fisheyeCrop = values;
                root.video.playSectionsModel.currentEditItemIsEdited = true;
            }
        }

        Item {
            Layout.fillHeight: true
        }
    }
}
