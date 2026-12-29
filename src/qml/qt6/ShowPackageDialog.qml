// SPDX-License-Identifier: GPL-3.0-or-later
pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import org.ctoolbox.cplay

Dialog {
    id: root
    required property Main hostWindow
    property list<string> documents
    property bool busy: false
    property string output: ""

    title: qsTr("Collect and Package Show")
    modal: true
    anchors.centerIn: parent
    width: Math.min(640, parent.width - 24)
    closePolicy: busy ? Popup.NoAutoClose : Popup.CloseOnEscape

    function add(path: string) {
        if (path && !documents.includes(path))
            documents.push(path);
        output = "";
        status.text = "";
    }

    onAboutToShow: {
        documents = [];
        output = "";
        status.text = "";
        if (CPlay.slides.hasPresentationFile())
            add(CPlay.slides.getSlidesPath());
        const video = hostWindow.video;
        if (video.playlistModel.hasPlayListFile())
            add(video.playlistModel.getPlayListPath());
        const sections = video.playSectionsModel;
        if (sections.currentEditItemHasPlayFile() && sections.currentEditItem)
            add(sections.currentEditItem.filePath());
    }

    ShowPackager {
        id: worker
        onProgress: (name, fraction) => {
            bar.value = fraction;
            status.text = name;
        }
        onCompleted: (folder, message) => {
            root.output = folder;
            status.text = message;
        }
        onFinished: root.busy = false
    }

    CPlayFileDialog {
        id: source
        parentWindow: root.hostWindow
        title: qsTr("Add a saved show document")
        nameFilters: [qsTr("C-Play documents (*.cplaypres *.cplaylist *.cplayfile *.cplaymulti *.cplay_file *.cplay_list *.cplay_playlist)")]
        onAccepted: root.add(CPlay.urlToPath(selectedFile))
    }

    CPlayFileDialog {
        id: destination
        parentWindow: root.hostWindow
        title: qsTr("Choose where to create the package folder")
        useFolder: true
        onAccepted: {
            root.busy = true;
            root.output = "";
            status.text = qsTr("Checking files…");
            bar.value = 0;
            worker.collect(root.documents, CPlay.urlToPath(selectedFolder));
        }
    }

    contentItem: ColumnLayout {
        spacing: 10
        Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: qsTr("Collect the saved documents and their local media in a new folder. Save any edits first. Live inputs and device settings stay external.")
        }
        ListView {
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(180, Math.max(50, contentHeight))
            clip: true
            model: root.documents
            ScrollBar.vertical: ScrollBar {}
            delegate: RowLayout {
                id: row
                required property string modelData
                required property int index
                width: ListView.view.width - 14
                Label {
                    Layout.fillWidth: true
                    text: row.modelData
                    textFormat: Text.PlainText
                    elide: Text.ElideLeft
                    ToolTip.visible: hover.hovered
                    ToolTip.text: text
                    HoverHandler { id: hover }
                }
                Button {
                    text: qsTr("Remove")
                    enabled: !root.busy
                    onClicked: {
                        root.documents.splice(row.index, 1);
                        root.output = "";
                        status.text = "";
                    }
                }
            }
        }
        Button {
            text: qsTr("Add document…")
            enabled: !root.busy
            onClicked: source.open()
        }
        ProgressBar {
            id: bar
            visible: root.busy
            Layout.fillWidth: true
            indeterminate: value === 0
        }
        ScrollView {
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(120, status.implicitHeight)
            visible: status.text.length > 0
            contentWidth: availableWidth
            Label {
                id: status
                width: parent.width
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
            }
        }
        RowLayout {
            Layout.alignment: Qt.AlignRight
            Button {
                visible: root.output.length > 0
                text: qsTr("Open folder")
                onClicked: Qt.openUrlExternally(CPlay.pathToUrl(root.output))
            }
            Button {
                text: qsTr("Choose destination…")
                visible: !root.busy
                enabled: root.documents.length > 0
                onClicked: destination.open()
            }
            Button {
                text: root.busy ? qsTr("Cancel") : qsTr("Close")
                onClicked: root.busy ? worker.cancel() : root.close()
            }
        }
    }
}
