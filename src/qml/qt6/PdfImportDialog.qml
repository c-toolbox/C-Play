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

// Adds the pages of a PDF file to the open presentation, one slide per page.
Dialog {
    id: root

    required property Main hostWindow
    property string file: ""
    readonly property string fileName: file.split("/").pop()
    property int pages: 0
    // Selected layer (row in the selected slide) that the pages can be placed like, -1: none.
    property int templateRow: -1

    // Asks for the file, then for the placement of its pages.
    function chooseFile() {
        Qt.callLater(pdfFileDialog.open);
    }

    function askPlacement() {
        pages = CPlay.slides.pdfPageCount(file);
        if (pages <= 0) {
            hostWindow.displayOverlay.message(pages < 0
                                              ? qsTr("%1 is password protected and can not be imported").arg(fileName)
                                              : qsTr("Could not read %1").arg(fileName));
            hostWindow.video.focus = true;
            return;
        }
        const slide = CPlay.slides.selectedSlideIdx;
        const where = slide < 0 || slide >= CPlay.slides.numberOfSlides() - 1
                    ? qsTr("at the end of the presentation") : qsTr("after slide %1").arg(slide + 1);
        summary.text = pages === 1 ? qsTr("%1 has 1 page. It is added as a slide %2.").arg(fileName).arg(where)
                                   : qsTr("%1 has %2 pages. Each page is added as a slide, %3.").arg(fileName).arg(pages).arg(where);

        const layers = hostWindow.layersPanel.layersView;
        templateRow = layers.currentIndex < layers.count ? layers.currentIndex : -1;
        sameAsLayer.text = qsTr("Place the pages like the selected layer \"%1\"").arg(CPlay.slides.selected.layerTitle(templateRow));
        // A selected PDF layer is most likely a page that was placed as an example.
        sameAsLayer.checked = templateRow >= 0 && hostWindow.layerEditor.layerItem.layerTypeName === "PDF";
        gridModeForPages.currentIndex = PresentationSettings.defaultGridModeForLayers;
        open();
    }

    anchors.centerIn: parent
    closePolicy: Popup.CloseOnEscape
    modal: true
    standardButtons: Dialog.Ok | Dialog.Cancel
    title: qsTr("Import PDF as slides")
    width: 420

    onAccepted: {
        const first = CPlay.slides.addPdfSlides(file, CPlay.slides.selectedSlideIdx, gridModeForPages.currentIndex,
                                                sameAsLayer.checked ? templateRow : -1);
        const panel = hostWindow.slidesPanel;
        if (first < 0) {
            hostWindow.displayOverlay.message(qsTr("Could not read %1").arg(fileName));
        } else {
            panel.selectAddedSlide(first);
            hostWindow.scrollToRowsLater(panel.slidesView, first);
            if (panel.state === "hidden")
                hostWindow.playerActions.toggleSlidesAction.trigger();
        }
        hostWindow.video.focus = true;
    }
    onRejected: hostWindow.video.focus = true

    CPlayFileDialog {
        id: pdfFileDialog

        parentWindow: root.hostWindow
        fileMode: CPlayFileDialog.OpenFile
        currentFolder: CPlay.pathToUrl(LocationSettings.pdfFileDialogLocation !== "" ? LocationSettings.pdfFileDialogLocation : LocationSettings.pdfFileDialogLastLocation)
        nameFilters: ["PDF files (*.pdf)"]
        title: "Import PDF as slides"

        onAccepted: {
            root.file = CPlay.urlToPath(pdfFileDialog.selectedFile);
            LocationSettings.pdfFileDialogLastLocation = CPlay.parentUrl(pdfFileDialog.selectedFile);
            LocationSettings.save();
            root.askPlacement();
        }
        onRejected: root.hostWindow.video.focus = true
    }

    ColumnLayout {
        spacing: Kirigami.Units.largeSpacing
        width: parent.width

        Label {
            id: summary

            Layout.fillWidth: true
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
        }
        CheckBox {
            id: sameAsLayer

            Layout.fillWidth: true
            visible: root.templateRow >= 0
        }
        RowLayout {
            enabled: !sameAsLayer.checked

            Label {
                text: qsTr("Grid mode of the pages:")
            }
            ComboBox {
                id: gridModeForPages

                Layout.fillWidth: true
                // In the order of the grid mode values.
                model: ["None/Pre-split", "Plane/Flat", "Dome", "Sphere EQR", "Sphere EAC"]
            }
        }
    }
}
