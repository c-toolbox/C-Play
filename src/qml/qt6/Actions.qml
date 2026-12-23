/*
 * SPDX-FileCopyrightText:
 * 2021-2026 Erik Sunden <eriksunden85@gmail.com>
 * 2020 George Florea Bănuș <georgefb899@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

import QtQuick
import QtQuick.Controls

import org.ctoolbox.cplay
import "Components/WindowHelpers.js" as WindowHelpers

QtObject {
    id: root

    required property Main hostWindow
    readonly property MpvVideo video: hostWindow.video

    property bool isPrimary: true
    property real winOpacity: 1.0
    property var list: ({})

    property Action clearRecentMediaFilesAction: Action {
        id: clearRecentMediaFilesActionImpl

        text: qsTr("Clear Recent Media Files")

        onTriggered: {
            root.video.clearRecentMediaFilelist();
        }
    }
    property Action clearRecentPlaylistsAction: Action {
        id: clearRecentPlaylistsActionImpl

        text: qsTr("Clear Recent Playlists")

        onTriggered: {
            root.video.clearRecentPlaylist();
        }
    }
    property Action clearRecentPresentationsAction: Action {
        id: clearRecentPresentationsActionImpl

        text: qsTr("Clear Recent Presentations")

        onTriggered: {
            CPlay.slides.clearRecentPresentations();
        }
    }
    property Action syncAction: Action {
        id: syncActionImpl

        icon.name: CPlay.player.syncProperties ? "network-connect" : "network-disconnect"
        icon.color: CPlay.player.syncProperties ? "lime" : "crimson"
        text: CPlay.player.syncProperties ? qsTr("Sync properties between master and nodes is ON") : qsTr("Sync properties between master and nodes is OFF")

        onTriggered: {
            CPlay.player.syncProperties = !CPlay.player.syncProperties;
        }
    }
    property Action floatingWindowAction: Action {
        id: floatingWindowActionImpl

        icon.name: root.hostWindow.textureWindow.visible ? "view-task" : "view-close"
        icon.color: root.hostWindow.textureWindow.visible ? "lime" : "crimson"
        text: root.hostWindow.textureWindow.visible ? qsTr("Floating window is visible") : qsTr("Floating window is hidden")

        onTriggered: {
            root.hostWindow.textureWindow.visible = !root.hostWindow.textureWindow.visible;
        }
    }
    property Action ndiSenderAction: Action {
        id: ndiSenderActionImpl

        enabled: CPlay.ndiSender.available
        icon.name: "cloud-upload"
        icon.color: CPlay.ndiSender.enabled ? "lime" : "crimson"
        text: CPlay.ndiSender.enabled ? qsTr("NDI output is ON") : qsTr("NDI output is OFF")

        onTriggered: {
            CPlay.ndiSender.enabled = !CPlay.ndiSender.enabled;
        }
    }
    property Action windowOnTopAction: Action {
        id: windowOnTopActionImpl

        // The node windows on-top feature only works on windowed (non-fullscreen) node
        // windows; the cluster configuration is analysed at startup by ConfigModel.
        enabled: ConfigModel.nodeWindowTransparencySupported
        text: ConfigModel.nodeWindowTransparencySupported ?
            (CPlay.player.nodeWindowsOnTop ? qsTr("Node windows on-top feature is ON") : qsTr("Node windows on-top feature is OFF"))
            : qsTr("Node windows on-top unavailable (fullscreen nodes)")
        icon.name: CPlay.player.nodeWindowsOnTop ? "window-restore-pip" : "window-minimize-pip"
        icon.color: ConfigModel.nodeWindowTransparencySupported ?
            (CPlay.player.nodeWindowsOnTop ? "lime" : "crimson") : "gray"

        onTriggered: {
            CPlay.player.nodeWindowsOnTop = !CPlay.player.nodeWindowsOnTop;
        }
    }
    property Action windowOpacityAction: Action {
        id: windowOpacityActionImpl

        // Node window transparency/fading only works on windowed (non-fullscreen) node
        // windows; the cluster configuration is analysed at startup by ConfigModel.
        enabled: ConfigModel.nodeWindowTransparencySupported
        text: ConfigModel.nodeWindowTransparencySupported ? qsTr("Node windows are VISIBLE") : qsTr("Node window fading unavailable (fullscreen nodes)")
        icon.name: "view-visible"
        icon.color: ConfigModel.nodeWindowTransparencySupported ? "lime" : "gray"

        onTriggered: {
            if(CPlay.player.nodeWindowsOpacity > 0.0){
                window_fade_out_animation.start();
            }
            else {
                window_fade_in_animation.start();
            }
        }
    }

    onWinOpacityChanged : { 
        CPlay.player.nodeWindowsOpacity = winOpacity;

        if(winOpacity == 0.0){
            windowOpacityActionImpl.text = qsTr("Node windows are HIDDEN");
            windowOpacityActionImpl.icon.name = "view-hidden";
            windowOpacityActionImpl.icon.color = "crimson";
        }
        else if(winOpacity == 1.0){
            windowOpacityActionImpl.text = qsTr("Node windows are VISIBLE");
            windowOpacityActionImpl.icon.name = "view-visible";
            windowOpacityActionImpl.icon.color = "lime";
        }
        else {
            windowOpacityActionImpl.text = qsTr("Node windows are TRANSPARENT");
            windowOpacityActionImpl.icon.name = "view-visible";
            windowOpacityActionImpl.icon.color = "orange";
        }
    }

    property PropertyAnimation winFadeIn: PropertyAnimation {
        id: window_fade_in_animation
        duration: UserInterfaceSettings.windowFadeDuration
        property: "winOpacity"
        target: root
        to: 1.0
    }

    property PropertyAnimation winFadeOut: PropertyAnimation {
        id: window_fade_out_animation
        duration: UserInterfaceSettings.windowFadeDuration
        property: "winOpacity"
        target: root
        to: 0.0
    }

    property Action aboutCPlayAction: Action {
        id: aboutCPlayActionImpl

        property var qaction: CPlay.action("aboutCPlay")

        icon.name: qaction.iconName()
        shortcut: root.isPrimary ? qaction.shortcutName() : qaction.alternateName()
        text: qaction.text

        Component.onCompleted: root.list["aboutCPlayAction"] = aboutCPlayActionImpl
        function updateShortcuts() { shortcut = root.isPrimary ? qaction.shortcutName() : qaction.alternateName() }
        onTriggered: {
            CPlay.updateAboutOtherText(root.video.getProperty("mpv-version"), root.video.getProperty("ffmpeg-version"));
            qaction.trigger();
        }
    }
    property Action configureAction: Action {
        id: configureActionImpl

        property var qaction: CPlay.action("configure")

        icon.name: qaction.iconName()
        shortcut: root.isPrimary ? qaction.shortcutName() : qaction.alternateName()
        text: qaction.text

        Component.onCompleted: root.list["configureAction"] = configureActionImpl
        function updateShortcuts() { shortcut = root.isPrimary ? qaction.shortcutName() : qaction.alternateName() }
        onTriggered: {
            WindowHelpers.showWindow(root.hostWindow.preferences);
        }
    }
    property Action configureShortcutsAction: Action {
        id: configureShortcutsActionImpl

        property var qaction: CPlay.action("options_configure_keybinding")

        icon.name: qaction.iconName()
        shortcut: root.isPrimary ? qaction.shortcutName() : qaction.alternateName()
        text: qaction.text

        Component.onCompleted: root.list["configureShortcutsAction"] = configureShortcutsActionImpl
        function updateShortcuts() { shortcut = root.isPrimary ? qaction.shortcutName() : qaction.alternateName() }
        onTriggered: qaction.trigger()
    }
    property Action muteAction: Action {
        id: muteActionImpl

        property var qaction: CPlay.action("mute")

        icon.name: qaction.iconName()
        shortcut: root.isPrimary ? qaction.shortcutName() : qaction.alternateName()
        text: qaction.text

        Component.onCompleted: root.list["muteAction"] = muteActionImpl
        function updateShortcuts() { shortcut = root.isPrimary ? qaction.shortcutName() : qaction.alternateName() }
        onTriggered: {
            root.video.mute = !root.video.mute;
            if (root.video.mute) {
                text = qsTr("Unmute");
                icon.name = "player-volume-muted";
            } else {
                text = qaction.text;
                icon.name = qaction.iconName();
            }
        }
    }
    property Action openAction: Action {
        id: openActionImpl

        property var qaction: CPlay.action("openFile")

        icon.name: qaction.iconName()
        shortcut: root.isPrimary ? qaction.shortcutName() : qaction.alternateName()
        text: qaction.text

        Component.onCompleted: root.list["openAction"] = openActionImpl
        function updateShortcuts() { shortcut = root.isPrimary ? qaction.shortcutName() : qaction.alternateName() }
        onTriggered: root.hostWindow.mediaFileDialog.open()
    }
    property Action playNextAction: Action {
        id: playNextActionImpl

        property var qaction: CPlay.action("playNext")

        icon.name: qaction.iconName()
        shortcut: root.isPrimary ? qaction.shortcutName() : qaction.alternateName()
        text: qaction.text

        Component.onCompleted: root.list["playNextAction"] = playNextActionImpl
        function updateShortcuts() { shortcut = root.isPrimary ? qaction.shortcutName() : qaction.alternateName() }
        onTriggered: {
            const nextFileRow = root.video.playlistModel.getPlayingVideo() + 1;
            const updateLastPlayedFile = !root.hostWindow.playlistPanel.isYouTubePlaylist;
            if (nextFileRow < root.hostWindow.playlistPanel.playlistView.count) {
                root.video.pause = true;
                root.video.position = 0;
                root.video.playlistModel.setPlayingVideo(nextFileRow);
                root.hostWindow.loadingNotice.expectPlaylistItem(nextFileRow);
                root.video.loadItem(nextFileRow);
            } else {
                // Last file in playlist
                if (PlaylistSettings.repeat) {
                    root.video.pause = true;
                    root.video.position = 0;
                    root.video.playlistModel.setPlayingVideo(0);
                    root.hostWindow.loadingNotice.expectPlaylistItem(0);
                    root.video.loadItem(0);
                }
            }
        }
    }
    property Action playPauseAction: Action {
        id: playPauseActionImpl

        property var qaction: CPlay.action("play_pause")

        icon.name: qaction.iconName()
        shortcut: root.isPrimary ? qaction.shortcutName() : qaction.alternateName()
        text: qaction.text

        // Starting playback waits until the cluster nodes have the main video loaded.
        enabled: !root.video.pause || root.video.nodesLoadReady
        Component.onCompleted: root.list["playPauseAction"] = playPauseActionImpl
        function updateShortcuts() { shortcut = root.isPrimary ? qaction.shortcutName() : qaction.alternateName() }
        onTriggered: root.video.togglePlayPause()
    }
    property Action playPreviousAction: Action {
        id: playPreviousActionImpl

        property var qaction: CPlay.action("playPrevious")

        icon.name: qaction.iconName()
        shortcut: root.isPrimary ? qaction.shortcutName() : qaction.alternateName()
        text: qaction.text

        Component.onCompleted: root.list["playPreviousAction"] = playPreviousActionImpl
        function updateShortcuts() { shortcut = root.isPrimary ? qaction.shortcutName() : qaction.alternateName() }
        onTriggered: {
            if (root.video.playlistModel.getPlayingVideo() !== 0) {
                const previousFileRow = root.video.playlistModel.getPlayingVideo() - 1;
                const updateLastPlayedFile = !root.hostWindow.playlistPanel.isYouTubePlaylist;
                root.video.pause = true;
                root.video.position = 0;
                root.video.playlistModel.setPlayingVideo(previousFileRow);
                root.hostWindow.loadingNotice.expectPlaylistItem(previousFileRow);
                root.video.loadItem(previousFileRow);
            }
        }
    }
    property Action quitApplicationAction: Action {
        id: quitApplicationActionImpl

        property var qaction: CPlay.action("file_quit")

        icon.name: qaction.iconName()
        shortcut: root.isPrimary ? qaction.shortcutName() : qaction.alternateName()
        text: qaction.text

        Component.onCompleted: root.list["quitApplicationAction"] = quitApplicationActionImpl;
        function updateShortcuts() { shortcut = root.isPrimary ? qaction.shortcutName() : qaction.alternateName() }
        onTriggered: {
            qaction.trigger();
        }
    }
    property Action saveAsCPlayFileAction: Action {
        id: saveAsCPlayFileActionImpl

        property var qaction: CPlay.action("saveAsCPlayFile")

        enabled: false
        icon.color: root.video.playSectionsModel.currentEditItemIsEdited ? "orange" : "lime"
        icon.name: qaction.iconName()
        shortcut: root.isPrimary ? qaction.shortcutName() : qaction.alternateName()
        text: qaction.text

        Component.onCompleted: root.list["saveAsCPlayFileAction"] = saveAsCPlayFileActionImpl
        function updateShortcuts() { shortcut = root.isPrimary ? qaction.shortcutName() : qaction.alternateName() }
        onTriggered: {
            root.hostWindow.saveFileDialog.currentFile = root.video.playSectionsModel.getSuggestedFileURL();
            root.video.setLoadedAsCurrentEditItem();
            if (!root.video.playSectionsModel.isEmpty())
                WindowHelpers.showWindow(root.hostWindow.saveFileWindow);
        }
    }
    property Action seekBackwardBigAction: Action {
        id: seekBackwardBigActionImpl

        property var qaction: CPlay.action("seekBackwardBig")

        icon.name: qaction.iconName()
        shortcut: root.isPrimary ? qaction.shortcutName() : qaction.alternateName()
        text: qaction.text

        Component.onCompleted: root.list["seekBackwardBigAction"] = seekBackwardBigActionImpl
        function updateShortcuts() { shortcut = root.isPrimary ? qaction.shortcutName() : qaction.alternateName() }
        onTriggered: root.video.seek(-PlaybackSettings.seekBigStep)
    }
    property Action seekBackwardMediumAction: Action {
        id: seekBackwardMediumActionImpl

        property var qaction: CPlay.action("seekBackwardMedium")

        icon.name: qaction.iconName()
        shortcut: root.isPrimary ? qaction.shortcutName() : qaction.alternateName()
        text: qaction.text

        Component.onCompleted: root.list["seekBackwardMediumAction"] = seekBackwardMediumActionImpl
        function updateShortcuts() { shortcut = root.isPrimary ? qaction.shortcutName() : qaction.alternateName() }
        onTriggered: root.video.seek(-PlaybackSettings.seekMediumStep)
    }
    property Action seekBackwardSmallAction: Action {
        id: seekBackwardSmallActionImpl

        property var qaction: CPlay.action("seekBackwardSmall")

        icon.name: qaction.iconName()
        shortcut: root.isPrimary ? qaction.shortcutName() : qaction.alternateName()
        text: qaction.text

        Component.onCompleted: root.list["seekBackwardSmallAction"] = seekBackwardSmallActionImpl
        function updateShortcuts() { shortcut = root.isPrimary ? qaction.shortcutName() : qaction.alternateName() }
        onTriggered: root.video.seek(-PlaybackSettings.seekSmallStep)
    }
    property Action seekForwardBigAction: Action {
        id: seekForwardBigActionImpl

        property var qaction: CPlay.action("seekForwardBig")

        icon.name: qaction.iconName()
        shortcut: root.isPrimary ? qaction.shortcutName() : qaction.alternateName()
        text: qaction.text

        Component.onCompleted: root.list["seekForwardBigAction"] = seekForwardBigActionImpl
        function updateShortcuts() { shortcut = root.isPrimary ? qaction.shortcutName() : qaction.alternateName() }
        onTriggered: root.video.seek(PlaybackSettings.seekBigStep)
    }
    property Action seekForwardMediumAction: Action {
        id: seekForwardMediumActionImpl

        property var qaction: CPlay.action("seekForwardMedium")

        icon.name: qaction.iconName()
        shortcut: root.isPrimary ? qaction.shortcutName() : qaction.alternateName()
        text: qaction.text

        Component.onCompleted: root.list["seekForwardMediumAction"] = seekForwardMediumActionImpl
        function updateShortcuts() { shortcut = root.isPrimary ? qaction.shortcutName() : qaction.alternateName() }
        onTriggered: root.video.seek(PlaybackSettings.seekMediumStep)
    }
    property Action seekForwardSmallAction: Action {
        id: seekForwardSmallActionImpl

        property var qaction: CPlay.action("seekForwardSmall")

        icon.name: qaction.iconName()
        shortcut: root.isPrimary ? qaction.shortcutName() : qaction.alternateName()
        text: qaction.text

        Component.onCompleted: root.list["seekForwardSmallAction"] = seekForwardSmallActionImpl
        function updateShortcuts() { shortcut = root.isPrimary ? qaction.shortcutName() : qaction.alternateName() }
        onTriggered: root.video.seek(PlaybackSettings.seekSmallStep)
    }
    property Action stopRewindAction: Action {
        id: stopRewindActionImpl

        property var qaction: CPlay.action("stop_rewind")

        icon.name: qaction.iconName()
        shortcut: root.isPrimary ? qaction.shortcutName() : qaction.alternateName()
        text: qaction.text

        Component.onCompleted: root.list["stopRewindAction"] = stopRewindActionImpl
        function updateShortcuts() { shortcut = root.isPrimary ? qaction.shortcutName() : qaction.alternateName() }
        onTriggered: root.video.performRewind()
    }
    property Action toggleFullScreenAction: Action {
        id: toggleFullScreenActionImpl

        property var qaction: CPlay.action("toggleFullScreen")

        icon.name: qaction.iconName()
        shortcut: root.isPrimary ? qaction.shortcutName() : qaction.alternateName()
        text: qaction.text

        Component.onCompleted: root.list["toggleFullScreenAction"] = toggleFullScreenActionImpl
        function updateShortcuts() { shortcut = root.isPrimary ? qaction.shortcutName() : qaction.alternateName() }
        onTriggered: {
            if (!root.hostWindow.isFullScreenMode) {
                root.hostWindow.isFullScreenMode = true;
                CPlay.hideCursor();
            } else {
                root.hostWindow.isFullScreenMode = false;
                CPlay.showCursor();
            }
        }
    }
    property Action toggleHeaderAction: Action {
        id: toggleHeaderActionImpl

        property var qaction: CPlay.action("toggleHeader")

        icon.name: qaction.iconName()
        shortcut: root.isPrimary ? qaction.shortcutName() : qaction.alternateName()
        text: qaction.text

        Component.onCompleted: root.list["toggleHeaderAction"] = toggleHeaderActionImpl
        function updateShortcuts() { shortcut = root.isPrimary ? qaction.shortcutName() : qaction.alternateName() }
        onTriggered: UserInterfaceSettings.showHeader = !root.hostWindow.playerHeader.visible
    }
    property Action toggleFooterAction: Action {
        id: toggleFooterActionImpl

        property var qaction: CPlay.action("toggleFooter")

        icon.name: qaction.iconName()
        shortcut: root.isPrimary ? qaction.shortcutName() : qaction.alternateName()
        text: qaction.text

        Component.onCompleted: root.list["toggleFooterAction"] = toggleFooterActionImpl
        function updateShortcuts() { shortcut = root.isPrimary ? qaction.shortcutName() : qaction.alternateName() }
        onTriggered: UserInterfaceSettings.showFooter = !root.hostWindow.playerFooter.visible
    }
    property Action toggleLayersAction: Action {
        id: toggleLayersActionImpl

        property var qaction: CPlay.action("toggleLayers")

        icon.name: qaction.iconName()
        shortcut: root.isPrimary ? qaction.shortcutName() : qaction.alternateName()
        text: qaction.text

        Component.onCompleted: root.list["toggleLayersAction"] = toggleLayersActionImpl
        function updateShortcuts() { shortcut = root.isPrimary ? qaction.shortcutName() : qaction.alternateName() }
        onTriggered: {
            if (root.hostWindow.layersPanel.state === "hidden" && root.hostWindow.slidesPanel.state === "hidden") {
                root.hostWindow.layersPanel.state = "visible-without-partner";
            } else if (root.hostWindow.layersPanel.state === "hidden" && root.hostWindow.slidesPanel.state === "visible-without-partner") {
                root.hostWindow.slidesPanel.state = "visible-with-partner";
                root.hostWindow.layersPanel.state = "visible-with-partner";
            } else if (root.hostWindow.slidesPanel.state === "visible-with-partner") {
                root.hostWindow.slidesPanel.state = "visible-without-partner";
                root.hostWindow.layersPanel.state = "hidden";
            } else {
                root.hostWindow.layersPanel.state = "hidden";
            }
        }
    }
    property Action toggleMenuBarAction: Action {
        id: toggleMenuBarActionImpl

        property var qaction: CPlay.action("toggleMenuBar")

        icon.name: qaction.iconName()
        shortcut: root.isPrimary ? qaction.shortcutName() : qaction.alternateName()
        text: qaction.text

        Component.onCompleted: root.list["toggleMenuBarAction"] = toggleMenuBarActionImpl
        function updateShortcuts() { shortcut = root.isPrimary ? qaction.shortcutName() : qaction.alternateName() }
        onTriggered: root.hostWindow.playerMenuBar.hide = !root.hostWindow.playerMenuBar.hide
    }
    property Action togglePlaylistAction: Action {
        id: togglePlaylistActionImpl

        property var qaction: CPlay.action("togglePlaylist")

        icon.name: qaction.iconName()
        shortcut: root.isPrimary ? qaction.shortcutName() : qaction.alternateName()
        text: qaction.text

        Component.onCompleted: root.list["togglePlaylistAction"] = togglePlaylistActionImpl
        function updateShortcuts() { shortcut = root.isPrimary ? qaction.shortcutName() : qaction.alternateName() }
        onTriggered: {
            if (root.hostWindow.playlistPanel.state === "hidden" && root.hostWindow.sectionsPanel.state === "hidden") {
                root.hostWindow.playlistPanel.state = "visible-without-partner";
            } else if (root.hostWindow.playlistPanel.state === "hidden" && root.hostWindow.sectionsPanel.state === "visible-without-partner") {
                root.hostWindow.playlistPanel.state = "visible-with-partner";
                root.hostWindow.sectionsPanel.state = "visible-with-partner";
            } else if (root.hostWindow.sectionsPanel.state === "visible-with-partner") {
                root.hostWindow.sectionsPanel.state = "visible-without-partner";
                root.hostWindow.playlistPanel.state = "hidden";
            } else {
                root.hostWindow.playlistPanel.state = "hidden";
            }
        }
    }
    property Action toggleSectionsAction: Action {
        id: toggleSectionsActionImpl

        property var qaction: CPlay.action("toggleSections")

        icon.name: qaction.iconName()
        shortcut: root.isPrimary ? qaction.shortcutName() : qaction.alternateName()
        text: qaction.text

        Component.onCompleted: root.list["toggleSectionsAction"] = toggleSectionsActionImpl
        function updateShortcuts() { shortcut = root.isPrimary ? qaction.shortcutName() : qaction.alternateName() }
        onTriggered: {
            if (root.hostWindow.sectionsPanel.state === "hidden" && root.hostWindow.playlistPanel.state === "hidden") {
                root.hostWindow.sectionsPanel.state = "visible-without-partner";
            } else if (root.hostWindow.sectionsPanel.state === "hidden" && root.hostWindow.playlistPanel.state === "visible-without-partner") {
                root.hostWindow.playlistPanel.state = "visible-with-partner";
                root.hostWindow.sectionsPanel.state = "visible-with-partner";
            } else if (root.hostWindow.playlistPanel.state === "visible-with-partner") {
                root.hostWindow.playlistPanel.state = "visible-without-partner";
                root.hostWindow.sectionsPanel.state = "hidden";
            } else {
                root.hostWindow.sectionsPanel.state = "hidden";
            }
        }
    }
    property Action toggleSlidesAction: Action {
        id: toggleSlidesActionImpl

        property var qaction: CPlay.action("toggleSlides")

        icon.name: qaction.iconName()
        shortcut: root.isPrimary ? qaction.shortcutName() : qaction.alternateName()
        text: qaction.text

        Component.onCompleted: root.list["toggleSlidesAction"] = toggleSlidesActionImpl
        function updateShortcuts() { shortcut = root.isPrimary ? qaction.shortcutName() : qaction.alternateName() }
        onTriggered: {
            if (root.hostWindow.slidesPanel.state === "hidden" && root.hostWindow.layersPanel.state === "hidden") {
                root.hostWindow.slidesPanel.state = "visible-without-partner";
            } else if (root.hostWindow.slidesPanel.state === "hidden" && root.hostWindow.layersPanel.state === "visible-without-partner") {
                root.hostWindow.slidesPanel.state = "visible-with-partner";
                root.hostWindow.layersPanel.state = "visible-with-partner";
            } else if (root.hostWindow.layersPanel.state === "visible-with-partner") {
                root.hostWindow.layersPanel.state = "visible-without-partner";
                root.hostWindow.slidesPanel.state = "hidden";
            } else {
                root.hostWindow.slidesPanel.state = "hidden";
            }
        }
    }
    property Action layerCopyAction: Action {
        id: layerCopyActionImpl

        property var qaction: CPlay.action("layerCopy")

        enabled: qaction.enabled
        icon.name: qaction.iconName()
        shortcut: root.isPrimary ? qaction.shortcutName() : qaction.alternateName()
        text: qaction.text

        Component.onCompleted: root.list["layerCopyAction"] = layerCopyActionImpl
        function updateShortcuts() { shortcut = root.isPrimary ? qaction.shortcutName() : qaction.alternateName() }
        onTriggered: {
            if(enabled){
                CPlay.slides.copyLayer();
                CPlay.action("layerPaste").enabled = true;
                CPlay.action("layerPasteProperties").enabled = true;
            }
        }
    }
    property Action layerPasteAction: Action {
        id: layerPasteActionImpl

        property var qaction: CPlay.action("layerPaste")

        enabled: qaction.enabled
        icon.name: qaction.iconName()
        shortcut: root.isPrimary ? qaction.shortcutName() : qaction.alternateName()
        text: qaction.text

        Component.onCompleted: root.list["layerPasteAction"] = layerPasteActionImpl
        function updateShortcuts() { shortcut = root.isPrimary ? qaction.shortcutName() : qaction.alternateName() }
        onTriggered: {
            if(enabled){
                CPlay.slides.pasteLayer();
            }
        }
    }
    property Action layerPastePropertiesAction: Action {
        id: layerPastePropertiesActionImpl

        property var qaction: CPlay.action("layerPasteProperties")

        enabled: qaction.enabled
        icon.name: qaction.iconName()
        shortcut: root.isPrimary ? qaction.shortcutName() : qaction.alternateName()
        text: qaction.text

        Component.onCompleted: root.list["layerPastePropertiesAction"] = layerPastePropertiesActionImpl
        function updateShortcuts() { shortcut = root.isPrimary ? qaction.shortcutName() : qaction.alternateName() }
        onTriggered: {
            if(enabled && CPlay.slides.selected.layersEnabled){
                CPlay.slides.pasteLayerAsProperties(CPlay.slides.selected.layerToCopy);
            }
        }
    }
    property Action removeSelectedAction: Action {
        id: removeSelectedActionImpl

        property var qaction: CPlay.action("removeSelected")

        enabled: qaction.enabled
        icon.name: qaction.iconName()
        shortcut: root.isPrimary ? qaction.shortcutName() : qaction.alternateName()
        text: qaction.text

        Component.onCompleted: root.list["removeSelectedAction"] = removeSelectedActionImpl
        function updateShortcuts() { shortcut = root.isPrimary ? qaction.shortcutName() : qaction.alternateName() }
        onTriggered: {
            if(!enabled)
                return;
            // Acts on the list the user clicked last. Slides and layers fall back to
            // each other if that panel is not shown.
            if(root.hostWindow.removeShortcutTarget === "playlist"){
                root.hostWindow.playlistPanel.removeSelectedItems();
            }
            else if(root.hostWindow.removeShortcutTarget === "section"){
                root.hostWindow.sectionsPanel.removeSelectedSections();
            }
            else if(root.hostWindow.removeShortcutTarget === "slide"){
                if(!root.hostWindow.slidesPanel.removeSelectedSlide())
                    root.hostWindow.layersPanel.removeSelectedLayer();
            }
            else if(!root.hostWindow.layersPanel.removeSelectedLayer()){
                root.hostWindow.slidesPanel.removeSelectedSlide();
            }
        }
    }
    property Action undoRemoveAction: Action {
        id: undoRemoveActionImpl

        property var qaction: CPlay.action("undoRemove")

        enabled: qaction.enabled
        icon.name: qaction.iconName()
        shortcut: root.isPrimary ? qaction.shortcutName() : qaction.alternateName()
        text: qaction.text

        Component.onCompleted: root.list["undoRemoveAction"] = undoRemoveActionImpl
        function updateShortcuts() { shortcut = root.isPrimary ? qaction.shortcutName() : qaction.alternateName() }
        onTriggered: {
            if(enabled)
                root.hostWindow.undoLastRemoval();
        }
    }
    // Modifiers held while clicking list rows to mark them. Not QML Actions, so they never fire as
    // shortcuts; created at startup so the shortcut editor lists them.
    property var listMarkToggleQAction: CPlay.action("listMarkToggle")
    property var listMarkRangeQAction: CPlay.action("listMarkRange")
    property Action slidePreviousAction: Action {
        id: slidePreviousActionImpl

        property var qaction: CPlay.action("slidePrevious")
        // Set for one trigger: the Web layers' pages are not offered the step (already asked).
        property bool skipWebStep: false

        enabled: qaction.enabled
        icon.name: qaction.iconName()
        shortcut: root.isPrimary ? qaction.shortcutName() : qaction.alternateName()
        text: qaction.text

        Component.onCompleted: root.list["slidePreviousAction"] = slidePreviousActionImpl
        function updateShortcuts() { shortcut = root.isPrimary ? qaction.shortcutName() : qaction.alternateName() }
        onTriggered: {
            const offerWeb = !skipWebStep;
            skipWebStep = false;
            if(!root.hostWindow.slidesPanel.finishSlideFade())
                return;
            // Pages with own steps (Web layers with slide keys) step back first; the slide
            // steps when none of them used the key (webSlideStep below).
            if(enabled && offerWeb && CPlay.slides.selectedSlideIdx === CPlay.slides.triggeredSlideIdx && CPlay.slides.offerStepToWebLayers(false))
                return;
            if(enabled && CPlay.slides.selectedSlideIdx === CPlay.slides.triggeredSlideIdx && CPlay.slides.previousAnimationStep())
                return;
            if(enabled && (CPlay.slides.selectedSlideIdx > -2)){
                root.hostWindow.layersPanel.layersView.currentIndex = -1;
                if(CPlay.slides.selectedSlideIdx === CPlay.slides.triggeredSlideIdx){
                    const previousIdx = CPlay.slides.previousNotSkippedSlideIdx(CPlay.slides.triggeredSlideIdx);
                    CPlay.slides.slideFadeTime = PresentationSettings.fadeDurationToPreviousSlide;
                    CPlay.slides.selectedSlideIdx = previousIdx;
                    CPlay.slides.triggeredSlideIdx = previousIdx;
                    if(CPlay.slides.slideHasTimelineKeyframes(CPlay.slides.selectedSlideIdx)){
                        CPlay.slides.jumpToOutroStart(CPlay.slides.selectedSlideIdx);
                    }
                }
                else {
                    CPlay.slides.slideFadeTime = PresentationSettings.fadeDurationToNextSlide;
                    CPlay.slides.triggeredSlideIdx = CPlay.slides.selectedSlideIdx;
                }   
            }
        }
    }
    property Action slideNextAction: Action {
        id: slideNextActionImpl

        property var qaction: CPlay.action("slideNext")
        // Set for one trigger: the Web layers' pages are not offered the step (already asked).
        property bool skipWebStep: false

        enabled: qaction.enabled
        icon.name: qaction.iconName()
        shortcut: root.isPrimary ? qaction.shortcutName() : qaction.alternateName()
        text: qaction.text

        Component.onCompleted: root.list["slideNextAction"] = slideNextActionImpl
        function updateShortcuts() { shortcut = root.isPrimary ? qaction.shortcutName() : qaction.alternateName() }
        onTriggered: {
            const offerWeb = !skipWebStep;
            skipWebStep = false;
            if(!root.hostWindow.slidesPanel.finishSlideFade())
                return;
            // Pages with own steps (Web layers with slide keys) step first; the slide steps
            // when none of them used the key (webSlideStep below).
            if(enabled && offerWeb && CPlay.slides.selectedSlideIdx === CPlay.slides.triggeredSlideIdx && CPlay.slides.offerStepToWebLayers(true))
                return;
            if(enabled && CPlay.slides.selectedSlideIdx === CPlay.slides.triggeredSlideIdx && CPlay.slides.nextAnimationStep())
                return;
            if(enabled && CPlay.slides.selectedSlideIdx === CPlay.slides.triggeredSlideIdx){
                const nextIdx = CPlay.slides.nextNotSkippedSlideIdx(CPlay.slides.triggeredSlideIdx);
                if(nextIdx >= 0){
                    root.hostWindow.layersPanel.layersView.currentIndex = -1;
                    CPlay.slides.slideFadeTime = PresentationSettings.fadeDurationToNextSlide;
                    CPlay.slides.selectedSlideIdx = nextIdx;
                    CPlay.slides.triggeredSlideIdx = nextIdx;
                }
            }
            else if(enabled && (CPlay.slides.selectedSlideIdx < CPlay.slides.numberOfSlides())){
                root.hostWindow.layersPanel.layersView.currentIndex = -1;
                CPlay.slides.slideFadeTime = PresentationSettings.fadeDurationToNextSlide;
                CPlay.slides.triggeredSlideIdx = CPlay.slides.selectedSlideIdx;
            }
        }
    }
    // Steps without offering the step to the Web layers' pages first (a way out of a page that
    // uses the slide keys on every step).
    property Action slidePreviousSkipWebAction: Action {
        id: slidePreviousSkipWebActionImpl

        property var qaction: CPlay.action("slidePreviousSkipWeb")

        enabled: slidePreviousActionImpl.enabled
        icon.name: qaction.iconName()
        shortcut: root.isPrimary ? qaction.shortcutName() : qaction.alternateName()
        text: qaction.text

        Component.onCompleted: root.list["slidePreviousSkipWebAction"] = slidePreviousSkipWebActionImpl
        function updateShortcuts() { shortcut = root.isPrimary ? qaction.shortcutName() : qaction.alternateName() }
        onTriggered: {
            slidePreviousActionImpl.skipWebStep = true;
            slidePreviousActionImpl.trigger();
        }
    }
    property Action slideNextSkipWebAction: Action {
        id: slideNextSkipWebActionImpl

        property var qaction: CPlay.action("slideNextSkipWeb")

        enabled: slideNextActionImpl.enabled
        icon.name: qaction.iconName()
        shortcut: root.isPrimary ? qaction.shortcutName() : qaction.alternateName()
        text: qaction.text

        Component.onCompleted: root.list["slideNextSkipWebAction"] = slideNextSkipWebActionImpl
        function updateShortcuts() { shortcut = root.isPrimary ? qaction.shortcutName() : qaction.alternateName() }
        onTriggered: {
            slideNextActionImpl.skipWebStep = true;
            slideNextActionImpl.trigger();
        }
    }
    // No page used the step key, or a page called window.cplay.next()/previous(): step the
    // slide (once, from the primary set of actions).
    property Connections webStepConnections: Connections {
        target: CPlay.slides
        enabled: root.isPrimary
        function onWebSlideStep(forward) {
            if (forward) {
                slideNextActionImpl.skipWebStep = true;
                slideNextActionImpl.trigger();
            } else {
                slidePreviousActionImpl.skipWebStep = true;
                slidePreviousActionImpl.trigger();
            }
        }
    }
    property Action visibilityFadeDownAction: Action {
        id: visibilityFadeDownActionImpl

        property var qaction: CPlay.action("visibilityFadeDown")

        icon.name: qaction.iconName()
        shortcut: root.isPrimary ? qaction.shortcutName() : qaction.alternateName()
        text: qaction.text

        Component.onCompleted: root.list["visibilityFadeDownAction"] = visibilityFadeDownActionImpl
        function updateShortcuts() { shortcut = root.isPrimary ? qaction.shortcutName() : qaction.alternateName() }
        onTriggered: {
            root.video.fadeImageDown();
        }
    }
    property Action visibilityFadeUpAction: Action {
        id: visibilityFadeUpActionImpl

        property var qaction: CPlay.action("visibilityFadeUp")

        icon.name: qaction.iconName()
        shortcut: root.isPrimary ? qaction.shortcutName() : qaction.alternateName()
        text: qaction.text

        Component.onCompleted: root.list["visibilityFadeUpAction"] = visibilityFadeUpActionImpl
        function updateShortcuts() { shortcut = root.isPrimary ? qaction.shortcutName() : qaction.alternateName() }
        onTriggered: {
            root.video.fadeImageUp();
        }
    }
    property Action volumeDownAction: Action {
        id: volumeDownActionImpl

        property var qaction: CPlay.action("volumeDown")

        icon.name: qaction.iconName()
        shortcut: root.isPrimary ? qaction.shortcutName() : qaction.alternateName()
        text: qaction.text

        Component.onCompleted: root.list["volumeDownAction"] = volumeDownActionImpl
        function updateShortcuts() { shortcut = root.isPrimary ? qaction.shortcutName() : qaction.alternateName() }
        onTriggered: {
            root.video.volume = Math.max(0, root.video.volume - AudioSettings.volumeStep);
            root.hostWindow.displayOverlay.message(`Volume: ${root.video.volume}`);
        }
    }
    property Action volumeFadeDownAction: Action {
        id: volumeFadeDownActionImpl

        property var qaction: CPlay.action("volumeFadeDown")

        icon.name: qaction.iconName()
        shortcut: root.isPrimary ? qaction.shortcutName() : qaction.alternateName()
        text: qaction.text

        Component.onCompleted: root.list["volumeFadeDownAction"] = volumeFadeDownActionImpl
        function updateShortcuts() { shortcut = root.isPrimary ? qaction.shortcutName() : qaction.alternateName() }
        onTriggered: {
            root.video.fadeVolumeDown();
        }
    }
    property Action volumeFadeUpAction: Action {
        id: volumeFadeUpActionImpl

        property var qaction: CPlay.action("volumeFadeUp")

        icon.name: qaction.iconName()
        shortcut: root.isPrimary ? qaction.shortcutName() : qaction.alternateName()
        text: qaction.text

        Component.onCompleted: root.list["volumeFadeUpAction"] = volumeFadeUpActionImpl
        function updateShortcuts() { shortcut = root.isPrimary ? qaction.shortcutName() : qaction.alternateName() }
        onTriggered: {
            root.video.fadeVolumeUp();
        }
    }
    property Action volumeUpAction: Action {
        id: volumeUpActionImpl

        property var qaction: CPlay.action("volumeUp")

        icon.name: qaction.iconName()
        shortcut: root.isPrimary ? qaction.shortcutName() : qaction.alternateName()
        text: qaction.text

        Component.onCompleted: root.list["volumeUpAction"] = volumeUpActionImpl
        function updateShortcuts() { shortcut = root.isPrimary ? qaction.shortcutName() : qaction.alternateName() }
        onTriggered: {
            root.video.volume = Math.min(100, root.video.volume + AudioSettings.volumeStep);
            root.hostWindow.displayOverlay.message(`Volume: ${root.video.volume}`);
        }
    }

    function updateShortcuts() {
        aboutCPlayActionImpl.updateShortcuts();
        configureActionImpl.updateShortcuts();
        configureShortcutsActionImpl.updateShortcuts();
        muteActionImpl.updateShortcuts();
        openActionImpl.updateShortcuts();
        playNextActionImpl.updateShortcuts();
        playPauseActionImpl.updateShortcuts();
        playPreviousActionImpl.updateShortcuts();
        quitApplicationActionImpl.updateShortcuts();
        saveAsCPlayFileActionImpl.updateShortcuts();
        seekBackwardBigActionImpl.updateShortcuts();
        seekBackwardMediumActionImpl.updateShortcuts();
        seekBackwardSmallActionImpl.updateShortcuts();
        seekForwardBigActionImpl.updateShortcuts();
        seekForwardMediumActionImpl.updateShortcuts();
        seekForwardSmallActionImpl.updateShortcuts();
        stopRewindActionImpl.updateShortcuts();
        toggleHeaderActionImpl.updateShortcuts();
        toggleLayersActionImpl.updateShortcuts();
        toggleMenuBarActionImpl.updateShortcuts();
        togglePlaylistActionImpl.updateShortcuts();
        toggleSectionsActionImpl.updateShortcuts();
        toggleSlidesActionImpl.updateShortcuts();
        layerCopyActionImpl.updateShortcuts();
        layerPasteActionImpl.updateShortcuts();
        layerPastePropertiesActionImpl.updateShortcuts();
        removeSelectedActionImpl.updateShortcuts();
        undoRemoveActionImpl.updateShortcuts();
        slidePreviousActionImpl.updateShortcuts();
        slideNextActionImpl.updateShortcuts();
        slidePreviousSkipWebActionImpl.updateShortcuts();
        slideNextSkipWebActionImpl.updateShortcuts();
        visibilityFadeDownActionImpl.updateShortcuts();
        visibilityFadeUpActionImpl.updateShortcuts();
        volumeDownActionImpl.updateShortcuts();
        volumeFadeDownActionImpl.updateShortcuts();
        volumeFadeUpActionImpl.updateShortcuts();
        volumeUpActionImpl.updateShortcuts();
    }
}
