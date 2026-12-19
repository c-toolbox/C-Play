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

import org.ctoolbox.cplay

SettingsBasePage {
    id: root

    CPlayFileDialog {
        id: openPrimaryFileDialogLocation

        useFolder: true
        currentFolder: LocationSettings.fileDialogLocation !== "" ? CPlay.pathToUrl(LocationSettings.fileDialogLocation) : CPlay.pathToUrl(LocationSettings.fileDialogLastLocation)
        title: "Choose Primary File Dialog Location"

        onAccepted: {
            var filePath = CPlay.urlToPath(openPrimaryFileDialogLocation.selectedFolder);
            fileDialogLocationText.text = filePath;
            LocationSettings.fileDialogLocation = fileDialogLocationText.text;
            LocationSettings.save();
            root.video.focus = true;
        }
        onRejected: root.video.focus = true
    }
    CPlayFileDialog {
        id: openCPlayFileLocation

        useFolder: true
        currentFolder: LocationSettings.cPlayFileLocation !== "" ? CPlay.pathToUrl(LocationSettings.cPlayFileLocation) : CPlay.pathToUrl(LocationSettings.fileDialogLastLocation)
        title: "Choose Common C-Play File Location"

        onAccepted: {
            var filePath = CPlay.urlToPath(openCPlayFileLocation.selectedFolder);
            cPlayFileLocationText.text = filePath;
            LocationSettings.cPlayFileLocation = cPlayFileLocationText.text;
            LocationSettings.save();
            root.video.focus = true;
        }
        onRejected: root.video.focus = true
    }
    CPlayFileDialog {
        id: openCPlayMediaLocation

        useFolder: true
        currentFolder: LocationSettings.cPlayMediaLocation !== "" ? CPlay.pathToUrl(LocationSettings.cPlayMediaLocation) : CPlay.pathToUrl(LocationSettings.fileDialogLastLocation)
        title: "Choose Common C-Play Media Location"

        onAccepted: {
            var filePath = CPlay.urlToPath(openCPlayMediaLocation.selectedFolder);
            cPlayMediaLocationText.text = filePath;
            LocationSettings.cPlayMediaLocation = cPlayMediaLocationText.text;
            LocationSettings.save();
            root.video.focus = true;
        }
        onRejected: root.video.focus = true
    }
    CPlayFileDialog {
        id: openCueListLocation

        useFolder: true
        currentFolder: LocationSettings.cueListLocation !== "" ? CPlay.pathToUrl(LocationSettings.cueListLocation) : CPlay.pathToUrl(LocationSettings.fileDialogLastLocation)
        title: "Choose Cue List Location"

        onAccepted: {
            var filePath = CPlay.urlToPath(openCueListLocation.selectedFolder);
            cueListLocationText.text = filePath;
            LocationSettings.cueListLocation = cueListLocationText.text;
            LocationSettings.save();
            root.video.focus = true;
        }
        onRejected: root.video.focus = true
    }
    CPlayFileDialog {
        id: openPresentationThumbnailLocation

        useFolder: true
        currentFolder: LocationSettings.presentationThumbnailLocation !== "" ? CPlay.pathToUrl(LocationSettings.presentationThumbnailLocation) : CPlay.pathToUrl(LocationSettings.fileDialogLastLocation)
        title: "Choose Presentation Thumbnail Location"

        onAccepted: {
            var filePath = CPlay.urlToPath(openPresentationThumbnailLocation.selectedFolder);
            presentationThumbnailLocationText.text = filePath;
            LocationSettings.presentationThumbnailLocation = presentationThumbnailLocationText.text;
            LocationSettings.save();
            root.video.focus = true;
        }
        onRejected: root.video.focus = true
    }
    CPlayFileDialog {
        id: openUniviewVideoLocation

        useFolder: true
        currentFolder: LocationSettings.univiewVideoLocation !== "" ? CPlay.pathToUrl(LocationSettings.univiewVideoLocation) : CPlay.pathToUrl(LocationSettings.fileDialogLastLocation)
        title: "Choose Common Uniview Media Location"

        onAccepted: {
            var filePath = CPlay.urlToPath(openUniviewVideoLocation.selectedFolder);
            univiewVideoLocationText.text = filePath;
            LocationSettings.univiewVideoLocation = univiewVideoLocationText.text;
            LocationSettings.save();
            root.video.focus = true;
        }
        onRejected: root.video.focus = true
    }
    CPlayFileDialog {
        id: videoFileDialogLocation

        useFolder: true
        currentFolder: LocationSettings.videoFileDialogLocation !== "" ? CPlay.pathToUrl(LocationSettings.videoFileDialogLocation) : CPlay.pathToUrl(LocationSettings.videoFileDialogLastLocation)
        title: "Choose Common Media Location For Video Files"

        onAccepted: {
            var filePath = CPlay.urlToPath(videoFileDialogLocation.selectedFolder);
            videoFileDialogLocationText.text = filePath;
            LocationSettings.videoFileDialogLocation = videoFileDialogLocationText.text;
            LocationSettings.save();
            root.video.focus = true;
        }
        onRejected: root.video.focus = true
    }
    CPlayFileDialog {
        id: imageFileDialogLocation

        useFolder: true
        currentFolder: LocationSettings.imageFileDialogLocation !== "" ? CPlay.pathToUrl(LocationSettings.imageFileDialogLocation) : CPlay.pathToUrl(LocationSettings.imageFileDialogLastLocation)
        title: "Choose Common Media Location For Image Files"

        onAccepted: {
            var filePath = CPlay.urlToPath(imageFileDialogLocation.selectedFolder);
            imageFileDialogLocationText.text = filePath;
            LocationSettings.imageFileDialogLocation = imageFileDialogLocationText.text;
            LocationSettings.save();
            root.video.focus = true;
        }
        onRejected: root.video.focus = true
    }
    CPlayFileDialog {
        id: audioFileDialogLocation

        useFolder: true
        currentFolder: LocationSettings.audioFileDialogLocation !== "" ? CPlay.pathToUrl(LocationSettings.audioFileDialogLocation) : CPlay.pathToUrl(LocationSettings.audioFileDialogLastLocation)
        title: "Choose Common Media Location For Audio Files"

        onAccepted: {
            var filePath = CPlay.urlToPath(audioFileDialogLocation.selectedFolder);
            audioFileDialogLocationText.text = filePath;
            LocationSettings.audioFileDialogLocation = audioFileDialogLocationText.text;
            LocationSettings.save();
            root.video.focus = true;
        }
        onRejected: root.video.focus = true
    }
    CPlayFileDialog {
        id: pdfFileDialogLocation

        useFolder: true
        currentFolder: LocationSettings.pdfFileDialogLocation !== "" ? CPlay.pathToUrl(LocationSettings.pdfFileDialogLocation) : CPlay.pathToUrl(LocationSettings.pdfFileDialogLastLocation)
        title: "Choose Common Media Location For PDF Files"

        onAccepted: {
            var filePath = CPlay.urlToPath(pdfFileDialogLocation.selectedFolder);
            pdfFileDialogLocationText.text = filePath;
            LocationSettings.pdfFileDialogLocation = pdfFileDialogLocationText.text;
            LocationSettings.save();
            root.video.focus = true;
        }
        onRejected: root.video.focus = true
    }
    CPlayFileDialog {
        id: screenshotLocationDialog

        useFolder: true
        currentFolder: LocationSettings.screenshotPath !== "" ? CPlay.pathToUrl(LocationSettings.screenshotPath) : CPlay.pathToUrl(LocationSettings.fileDialogLastLocation)
        title: "Choose Screenshot Location"

        onAccepted: {
            var filePath = CPlay.urlToPath(screenshotLocationDialog.selectedFolder);
            screenshotPath.text = filePath;
            LocationSettings.screenshotPath = screenshotPath.text;
            LocationSettings.save();
            root.video.focus = true;
        }
        onRejected: root.video.focus = true
    }
    GridLayout {
        id: content

        columns: 3

        SettingsHeader {
            Layout.columnSpan: 3
            Layout.fillWidth: true
            text: qsTr("Relative path settings")
        }
        Label {
            Layout.alignment: Qt.AlignRight
            text: qsTr("Common C-play file location")
        }
        RowLayout {
            Layout.columnSpan: 2
            Layout.fillWidth: true

            TextField {
                id: cPlayFileLocationText

                placeholderText: qsTr("Set for relative cplayfile/list paths")
                text: LocationSettings.cPlayFileLocation

                onEditingFinished: {
                    LocationSettings.cPlayFileLocation = cPlayFileLocationText.text;
                    LocationSettings.save();
                }

                ToolTip {
                    text: qsTr("Common directory for where the C-play file(s) are stored.")
                }
            }
            ToolButton {
                id: cPlayFileLocationLoadButton

                focusPolicy: Qt.NoFocus
                icon.height: 16
                icon.name: "system-file-manager"
                text: ""

                onClicked: {
                    openCPlayFileLocation.open();
                }
            }
            ToolButton {
                id: cPlayFileLocationClearButton

                focusPolicy: Qt.NoFocus
                icon.height: 16
                icon.name: "edit-clear"
                text: ""

                onClicked: {
                    cPlayFileLocationText.text = "";
                    LocationSettings.cPlayFileLocation = "";
                    LocationSettings.save();
                }

                ToolTip {
                    text: qsTr("Clear path")
                }
            }
        }
        Label {
            Layout.alignment: Qt.AlignRight
            text: qsTr("Common C-play media location")
        }
        RowLayout {
            Layout.columnSpan: 2
            Layout.fillWidth: true

            TextField {
                id: cPlayMediaLocationText

                placeholderText: qsTr("Set for relative media paths")
                text: LocationSettings.cPlayMediaLocation

                onEditingFinished: {
                    LocationSettings.cPlayMediaLocation = cPlayMediaLocationText.text;
                    LocationSettings.save();
                }

                ToolTip {
                    text: qsTr("Common directory for where the media (video/audio/etc) are stored.")
                }
            }
            ToolButton {
                id: cPlayMediaLocationLoadButton

                focusPolicy: Qt.NoFocus
                icon.height: 16
                icon.name: "system-file-manager"
                text: ""

                onClicked: {
                    openCPlayMediaLocation.open();
                }
            }
            ToolButton {
                id: cPlayMediaLocationClearButton

                focusPolicy: Qt.NoFocus
                icon.height: 16
                icon.name: "edit-clear"
                text: ""

                onClicked: {
                    cPlayMediaLocationText.text = "";
                    LocationSettings.cPlayMediaLocation = "";
                    LocationSettings.save();
                }

                ToolTip {
                    text: qsTr("Clear path")
                }
            }
        }
        Label {
            Layout.alignment: Qt.AlignRight
            text: qsTr("Cue list location")
        }
        RowLayout {
            Layout.columnSpan: 2
            Layout.fillWidth: true

            TextField {
                id: cueListLocationText

                placeholderText: qsTr("Empty: next to the playlist")
                text: LocationSettings.cueListLocation

                onEditingFinished: {
                    LocationSettings.cueListLocation = cueListLocationText.text;
                    LocationSettings.save();
                }

                ToolTip {
                    text: qsTr("Folder where the movie view saves and opens cue lists (*.cplaycue). If empty, the folder of the open playlist (or the common C-play file location) is used.")
                }
            }
            ToolButton {
                focusPolicy: Qt.NoFocus
                icon.height: 16
                icon.name: "system-file-manager"
                text: ""

                onClicked: {
                    openCueListLocation.open();
                }
            }
            ToolButton {
                focusPolicy: Qt.NoFocus
                icon.height: 16
                icon.name: "edit-clear"
                text: ""

                onClicked: {
                    cueListLocationText.text = "";
                    LocationSettings.cueListLocation = "";
                    LocationSettings.save();
                }

                ToolTip {
                    text: qsTr("Clear path")
                }
            }
        }
        Label {
            Layout.alignment: Qt.AlignRight
            text: qsTr("Presentation thumbnail location")
        }
        RowLayout {
            Layout.columnSpan: 2
            Layout.fillWidth: true

            TextField {
                id: presentationThumbnailLocationText

                placeholderText: qsTr("Empty: next to the presentation")
                text: LocationSettings.presentationThumbnailLocation

                onEditingFinished: {
                    LocationSettings.presentationThumbnailLocation = presentationThumbnailLocationText.text;
                    LocationSettings.save();
                }

                ToolTip {
                    text: qsTr("Folder where a cplaypres_thumbnails folder is created for the slide thumbnails of all presentations. If empty, it is created next to the presentation, or in the common C-play file location for a presentation not saved yet.")
                }
            }
            ToolButton {
                focusPolicy: Qt.NoFocus
                icon.height: 16
                icon.name: "system-file-manager"
                text: ""

                onClicked: {
                    openPresentationThumbnailLocation.open();
                }
            }
            ToolButton {
                focusPolicy: Qt.NoFocus
                icon.height: 16
                icon.name: "edit-clear"
                text: ""

                onClicked: {
                    presentationThumbnailLocationText.text = "";
                    LocationSettings.presentationThumbnailLocation = "";
                    LocationSettings.save();
                }

                ToolTip {
                    text: qsTr("Clear path")
                }
            }
        }
        Label {
            Layout.alignment: Qt.AlignRight
            text: qsTr("File dialog location")
        }
        RowLayout {
            Layout.columnSpan: 2
            Layout.fillWidth: true

            TextField {
                id: fileDialogLocationText

                placeholderText: qsTr("Recommended empty...")
                text: LocationSettings.fileDialogLocation

                onEditingFinished: {
                    LocationSettings.fileDialogLocation = fileDialogLocationText.text;
                    LocationSettings.save();
                }

                ToolTip {
                    text: qsTr("If empty the file dialog will remember the last opened location.")
                }
            }
            ToolButton {
                id: fileDialogLocationLoadButton

                focusPolicy: Qt.NoFocus
                icon.height: 16
                icon.name: "system-file-manager"
                text: ""

                onClicked: {
                    openPrimaryFileDialogLocation.open();
                }
            }
            ToolButton {
                id: fileDialogLocationClearButton

                focusPolicy: Qt.NoFocus
                icon.height: 16
                icon.name: "edit-clear"
                text: ""

                onClicked: {
                    fileDialogLocationText.text = "";
                    LocationSettings.fileDialogLocation = "";
                    LocationSettings.save();
                }

                ToolTip {
                    text: qsTr("Clear path")
                }
            }
        }
        Label {
            Layout.alignment: Qt.AlignRight
            text: qsTr("Video file dialog location")
        }
        RowLayout {
            Layout.columnSpan: 2
            Layout.fillWidth: true

            TextField {
                id: videoFileDialogLocationText

                placeholderText: qsTr("For first lookup...")
                text: LocationSettings.videoFileDialogLocation

                onEditingFinished: {
                    LocationSettings.videoFileDialogLocation = videoFileDialogLocationText.text;
                    LocationSettings.save();
                }

                ToolTip {
                    text: qsTr("Will be used first time after launch. Then last opened location will be used.")
                }
            }
            ToolButton {
                id: videoFileDialogLocationLoadButton

                focusPolicy: Qt.NoFocus
                icon.height: 16
                icon.name: "system-file-manager"
                text: ""

                onClicked: {
                    videoFileDialogLocation.open();
                }
            }
            ToolButton {
                id: videoFileDialogLocationClearButton

                focusPolicy: Qt.NoFocus
                icon.height: 16
                icon.name: "edit-clear"
                text: ""

                onClicked: {
                    videoFileDialogLocationText.text = "";
                    LocationSettings.videoFileDialogLocation = "";
                    LocationSettings.save();
                }

                ToolTip {
                    text: qsTr("Clear path")
                }
            }
        }
        Label {
            Layout.alignment: Qt.AlignRight
            text: qsTr("Image file dialog location")
        }
        RowLayout {
            Layout.columnSpan: 2
            Layout.fillWidth: true

            TextField {
                id: imageFileDialogLocationText

                placeholderText: qsTr("For first lookup...")
                text: LocationSettings.imageFileDialogLocation

                onEditingFinished: {
                    LocationSettings.imageFileDialogLocation = imageFileDialogLocationText.text;
                    LocationSettings.save();
                }

                ToolTip {
                    text: qsTr("Will be used first time after launch. Then last opened location will be used.")
                }
            }
            ToolButton {
                id: imageFileDialogLocationLoadButton

                focusPolicy: Qt.NoFocus
                icon.height: 16
                icon.name: "system-file-manager"
                text: ""

                onClicked: {
                    imageFileDialogLocation.open();
                }
            }
            ToolButton {
                id: imageFileDialogLocationClearButton

                focusPolicy: Qt.NoFocus
                icon.height: 16
                icon.name: "edit-clear"
                text: ""

                onClicked: {
                    imageFileDialogLocationText.text = "";
                    LocationSettings.imageFileDialogLocation = "";
                    LocationSettings.save();
                }

                ToolTip {
                    text: qsTr("Clear path")
                }
            }
        }
        Label {
            Layout.alignment: Qt.AlignRight
            text: qsTr("Audio file dialog location")
        }
        RowLayout {
            Layout.columnSpan: 2
            Layout.fillWidth: true

            TextField {
                id: audioFileDialogLocationText

                placeholderText: qsTr("For first lookup...")
                text: LocationSettings.audioFileDialogLocation

                onEditingFinished: {
                    LocationSettings.audioFileDialogLocation = audioFileDialogLocationText.text;
                    LocationSettings.save();
                }

                ToolTip {
                    text: qsTr("Will be used first time after launch. Then last opened location will be used.")
                }
            }
            ToolButton {
                id: audioFileDialogLocationLoadButton

                focusPolicy: Qt.NoFocus
                icon.height: 16
                icon.name: "system-file-manager"
                text: ""

                onClicked: {
                    audioFileDialogLocation.open();
                }
            }
            ToolButton {
                id: audioFileDialogLocationClearButton

                focusPolicy: Qt.NoFocus
                icon.height: 16
                icon.name: "edit-clear"
                text: ""

                onClicked: {
                    audioFileDialogLocationText.text = "";
                    LocationSettings.audioFileDialogLocation = "";
                    LocationSettings.save();
                }

                ToolTip {
                    text: qsTr("Clear path")
                }
            }
        }
        Label {
            Layout.alignment: Qt.AlignRight
            text: qsTr("PDF file dialog location")
        }
        RowLayout {
            Layout.columnSpan: 2
            Layout.fillWidth: true

            TextField {
                id: pdfFileDialogLocationText

                placeholderText: qsTr("For first lookup...")
                text: LocationSettings.pdfFileDialogLocation

                onEditingFinished: {
                    LocationSettings.pdfFileDialogLocation = pdfFileDialogLocationText.text;
                    LocationSettings.save();
                }

                ToolTip {
                    text: qsTr("Will be used first time after launch. Then last opened location will be used.")
                }
            }
            ToolButton {
                id: pdfFileDialogLocationLoadButton

                focusPolicy: Qt.NoFocus
                icon.height: 16
                icon.name: "system-file-manager"
                text: ""

                onClicked: {
                    pdfFileDialogLocation.open();
                }
            }
            ToolButton {
                id: pdfFileDialogLocationClearButton

                focusPolicy: Qt.NoFocus
                icon.height: 16
                icon.name: "edit-clear"
                text: ""

                onClicked: {
                    pdfFileDialogLocationText.text = "";
                    LocationSettings.pdfFileDialogLocation = "";
                    LocationSettings.save();
                }

                ToolTip {
                    text: qsTr("Clear path")
                }
            }
        }
        Label {
            Layout.alignment: Qt.AlignRight
            text: qsTr("Uniview video location")
        }
        RowLayout {
            Layout.columnSpan: 2
            Layout.fillWidth: true

            TextField {
                id: univiewVideoLocationText

                placeholderText: qsTr("Only needed to load *.fdv files")
                text: LocationSettings.univiewVideoLocation

                onEditingFinished: {
                    LocationSettings.univiewVideoLocation = univiewVideoLocationText.text;
                    LocationSettings.save();
                }

                ToolTip {
                    text: qsTr("Common directory where the Uniview video files are stored.")
                }
            }
            ToolButton {
                id: univiewVideoLocationLoadButton

                focusPolicy: Qt.NoFocus
                icon.height: 16
                icon.name: "system-file-manager"
                text: ""

                onClicked: {
                    openUniviewVideoLocation.open();
                }
            }
            ToolButton {
                id: univiewVideoLocationClearButton

                focusPolicy: Qt.NoFocus
                icon.height: 16
                icon.name: "edit-clear"
                text: ""

                onClicked: {
                    univiewVideoLocationText.text = "";
                    LocationSettings.univiewVideoLocation = "";
                    LocationSettings.save();
                }

                ToolTip {
                    text: qsTr("Clear path")
                }
            }
        }
        Item {
            Layout.columnSpan: 3
            Layout.fillWidth: true
            // spacer item
            Layout.preferredHeight: 20
        }

        // ------------------------------------
        // Screenshot Format
        // ------------------------------------
        SettingsHeader {
            Layout.columnSpan: 3
            Layout.fillWidth: true
            text: qsTr("Screenshots")
        }

        // ------------------------------------
        // Screenshot path
        // ------------------------------------
        Label {
            Layout.alignment: Qt.AlignRight
            text: qsTr("Path")
        }
        RowLayout {
            Layout.fillWidth: true

            TextField {
                id: screenshotPath

                text: LocationSettings.screenshotPath

                onEditingFinished: {
                    LocationSettings.screenshotPath = text;
                    LocationSettings.save();
                }

                ToolTip {
                    text: qsTr("Path for screenshots on all nodes.")
                }
            }
            ToolButton {
                id: screenshotLocationLoadButton

                focusPolicy: Qt.NoFocus
                icon.height: 16
                icon.name: "system-file-manager"
                text: ""

                onClicked: {
                    screenshotLocationDialog.open();
                }
            }
            ToolButton {
                id: screenshotPathClearButton

                focusPolicy: Qt.NoFocus
                icon.height: 16
                icon.name: "edit-clear"
                text: ""

                onClicked: {
                    screenshotPath.text = "";
                    LocationSettings.screenshotPath = "";
                    LocationSettings.save();
                }

                ToolTip {
                    text: qsTr("Clear path")
                }
            }
            Label {
                Layout.alignment: Qt.AlignLeft
                text: qsTr("Note: Folder should be available on all nodes.")
                font.italic: true
                font.weight: Font.Light
            }
        }
        Item {
            Layout.fillWidth: true
        }

        // ------------------------------------
        // Capture Buffer Source
        // ------------------------------------
        Label {
            Layout.alignment: Qt.AlignRight
            text: qsTr("Buffer source")
        }
        RowLayout {
            ComboBox {
                id: captureBufferSource

                textRole: "key"

                model: ListModel {
                    ListElement {
                        key: "Before Warping and Blending"
                        value: false
                    }
                    ListElement {
                        key: "After Warping and Blending"
                        value: true
                    }
                }

                Component.onCompleted: {
                    currentIndex = 0;
                }
                onActivated: function(index) {
                    CPlay.player.setCaptureBackBuffer(model.get(index).value);
                }
            }
            Label {
                Layout.alignment: Qt.AlignLeft
                text: qsTr("Will look the same as \"Before..\" if no mesh and/or mask file is loaded.")
                font.italic: true
                font.weight: Font.Light
                visible: captureBufferSource.currentIndex === 1
            }
        }
        Item {
            Layout.fillWidth: true
        }

        // ------------------------------------
        // Capture Screenshot Button
        // ------------------------------------
        Label {
            Layout.alignment: Qt.AlignRight
            text: qsTr("Capture")
        }
        RowLayout {
            Button {
                id: captureScreenshotButton

                icon.name: "view-preview"
                text: qsTr("Take Screenshot")

                onClicked: {
                    CPlay.player.takeNodeScreenshot(LocationSettings.screenshotPath);
                }

                ToolTip {
                    text: qsTr("Capture a screenshot of all nodes.")
                }
            }
            Label {
                Layout.alignment: Qt.AlignLeft
                text: qsTr("Note: Remove old screenshots, as new ones will NOT overwrite old.")
                font.italic: true
                font.weight: Font.Light
            }
        }
        Item {
            Layout.fillWidth: true
        }
    }
}
