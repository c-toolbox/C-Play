/*
 * SPDX-FileCopyrightText: 2020 George Florea Bănuș <georgefb899@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

pragma ComponentBehavior: Bound

import org.ctoolbox.cplay
import QtQml.Models
import QtQuick
import QtQuick.Controls
import "../Components/WindowHelpers.js" as WindowHelpers

Menu {
    id: root

    required property Main hostWindow

    title: qsTr("&File")

    onOpened: {
        recentMediaFilesMenuInstantiator.model = root.hostWindow.video.recentMediaFiles;
        recentPlaylistsMenuInstantiator.model = root.hostWindow.video.recentPlaylists;
    }

    MenuItem {
        action: root.hostWindow.playerActions["openAction"]
    }
    Menu {
        id: recentMediaFilesMenu

        title: qsTr("Open Recent Media Files")
        icon.source: "qrc:/filetypes/cplayfile.ico"
        icon.color: "transparent"

        Instantiator {
            id: recentMediaFilesMenuInstantiator

            model: root.hostWindow.video.recentMediaFiles;

            delegate: MenuItem {
                id: mediaItem
                required property var modelData
                text: mediaItem.modelData
                icon.source: CPlay.documentIcon(mediaItem.modelData)
                icon.color: "transparent"

                onTriggered: root.hostWindow.openRecentMediaFile(mediaItem.modelData)
            }

            onObjectAdded: function(index, object) {
                recentMediaFilesMenu.insertItem(index, object)
            }
            onObjectRemoved: function(index, object) {
                recentMediaFilesMenu.removeItem(object)
            }
        }
        Connections {
            function onRecentMediaFilesChanged() {
                recentMediaFilesMenuInstantiator.model = root.hostWindow.video.recentMediaFiles;
            }

            target: root.hostWindow.video
        }
        MenuSeparator {
        }
        MenuItem {
            action: root.hostWindow.playerActions["clearRecentMediaFilesAction"]
        }
    }
    Menu {
        id: recentPlaylistsMenu

        title: qsTr("Open Recent Playlists")
        icon.source: "qrc:/filetypes/cplaylist.ico"
        icon.color: "transparent"

        Instantiator {
            id: recentPlaylistsMenuInstantiator

            model: root.hostWindow.video.recentPlaylists;

            delegate: MenuItem {
                id: playlistItem
                required property var modelData
                text: playlistItem.modelData
                icon.source: CPlay.documentIcon(playlistItem.modelData)
                icon.color: "transparent"

                onTriggered: {
                    root.hostWindow.loadingNotice.expect(playlistItem.modelData);
                    root.hostWindow.video.loadFile(playlistItem.modelData);
                }
            }

            onObjectAdded: function(index, object) {
                recentPlaylistsMenu.insertItem(index, object)
            }
            onObjectRemoved: function(index, object) {
                recentPlaylistsMenu.removeItem(object)
            }
        }
        Connections {
            function onRecentPlaylistsChanged() {
                recentPlaylistsMenuInstantiator.model = root.hostWindow.video.recentPlaylists;
            }

            target: root.hostWindow.video
        }
        MenuSeparator {
        }
        MenuItem {
            action: root.hostWindow.playerActions["clearRecentPlaylistsAction"]
        }
    }

    Menu {
        id: recentPresentationsMenu

        title: qsTr("Open Recent Presentations")
        icon.source: "qrc:/filetypes/cplaypres.ico"
        icon.color: "transparent"

        Instantiator {
            id: recentPresentationsMenuInstantiator

            model: CPlay.slides.recentPresentations;

            delegate: MenuItem {
                id: presentationItem
                required property var modelData
                text: presentationItem.modelData
                icon.source: CPlay.documentIcon(presentationItem.modelData)
                icon.color: "transparent"

                onTriggered: {
                    root.hostWindow.slidesPanel.presentationToLoad = presentationItem.modelData;
                    root.hostWindow.slidesPanel.openCPlayPresentation();
                }
            }

            onObjectAdded: function(index, object) {
                recentPresentationsMenu.insertItem(index, object)
            }
            onObjectRemoved: function(index, object) {
                recentPresentationsMenu.removeItem(object)
            }
        }
        Connections {
            function onRecentPresentationsChanged() {
                recentPresentationsMenuInstantiator.model = CPlay.slides.recentPresentations;
            }

            target: CPlay.slides
        }
        MenuSeparator {
        }
        MenuItem {
            action: root.hostWindow.playerActions["clearRecentPresentationsAction"]
        }
    }

    // Autosaves of edited presentations, playlists and C-Play files, kept next to the
    // application settings so the loaded files are never overwritten.
    Menu {
        id: autosavedFilesMenu

        title: qsTr("Open Autosaved")
        icon.name: "document-save"

        // CPlay.autosavedFiles() grouped by type, each group under a heading.
        function autosavedFilesModel() {
            const files = CPlay.autosavedFiles();
            if (files.length === 0)
                return [{ heading: true, text: qsTr("No autosaved files") }];
            const headings = { "cplaypres": qsTr("Presentations"), "cplaylist": qsTr("Playlists"), "cplayfile": qsTr("C-Play Files") };
            const result = [];
            let type = "";
            for (const file of files) {
                if (file.type !== type) {
                    type = file.type;
                    result.push({ heading: true, text: headings[type] });
                }
                result.push({ heading: false, text: file.text, type: file.type, path: file.path });
            }
            return result;
        }

        onAboutToShow: autosavedFilesMenuInstantiator.model = autosavedFilesModel()

        Instantiator {
            id: autosavedFilesMenuInstantiator

            model: []

            delegate: MenuItem {
                id: recentItem
                required property var modelData
                text: recentItem.modelData.text
                icon.source: recentItem.modelData.heading ? "" : CPlay.documentIcon(recentItem.modelData.path)
                icon.color: "transparent"
                enabled: !recentItem.modelData.heading
                font.bold: recentItem.modelData.heading

                onTriggered: {
                    if (recentItem.modelData.type === "cplaypres") {
                        root.hostWindow.slidesPanel.presentationToLoad = recentItem.modelData.path;
                        root.hostWindow.slidesPanel.openCPlayPresentation();
                    }
                    else {
                        root.hostWindow.loadingNotice.expect(recentItem.modelData.path);
                        root.hostWindow.video.loadFile(recentItem.modelData.path);
                    }
                }
            }

            onObjectAdded: function(index, object) {
                autosavedFilesMenu.insertItem(index, object)
            }
            onObjectRemoved: function(index, object) {
                autosavedFilesMenu.removeItem(object)
            }
        }
        MenuSeparator {
        }
        MenuItem {
            text: qsTr("Clear Autosaved Files")
            icon.name: "edit-clear-history"

            onTriggered: {
                CPlay.clearAutosavedFiles();
                autosavedFilesMenuInstantiator.model = [];
            }
        }
    }

    MenuSeparator {
    }
    MenuItem {
        action: root.hostWindow.playerActions["saveAsCPlayFileAction"]
    }
    MenuItem {
        text: qsTr("Save Presentation")
        icon.name: "system-save-session"
        enabled: !root.hostWindow.slidesPanel.busyIndicator
        onTriggered: root.hostWindow.slidesPanel.savePresentation(null)
    }
    MenuItem {
        text: qsTr("Save Presentation As...")
        icon.name: "document-save-as"
        enabled: !root.hostWindow.slidesPanel.busyIndicator
        onTriggered: root.hostWindow.slidesPanel.savePresentationAs(null)
    }
    MenuItem {
        text: qsTr("Collect and Package Show...")
        icon.name: "package-x-generic"
        onTriggered: root.hostWindow.showPackage.open()
    }
    MenuItem {
        visible: CPlay.hasPdf
        height: visible ? implicitHeight : 0
        text: qsTr("Import PDF as Slides...")
        icon.name: "document-import"
        enabled: !root.hostWindow.slidesPanel.busyIndicator
        onTriggered: root.hostWindow.pdfImport.chooseFile()
    }
    MenuItem {
        text: qsTr("Multi-Video Composer...")
        icon.name: "view-split-left-right"
        onTriggered: WindowHelpers.showWindow(root.hostWindow.videoComposer)
    }
    //MenuItem { action: actions["openUrlAction"] }

    MenuSeparator {
    }
    MenuItem {
        visible: Qt.platform.os === "windows"
        text: qsTr("File Associations...")
        onTriggered: {
            if (!CPlay.openFileAssociations())
                root.hostWindow.displayOverlay.message(qsTr("Could not start file-associations.exe"));
        }
    }
    MenuItem {
        action: root.hostWindow.playerActions["quitApplicationAction"]
    }
}
