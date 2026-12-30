/*
 * SPDX-FileCopyrightText:
 * 2021-2026 Erik Sunden <eriksunden85@gmail.com>
 * 2020 George Florea Bănuș <georgefb899@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

import QtQuick
import QtQuick.Window
import QtQuick.Controls

import org.ctoolbox.cplay
import org.kde.kirigami as Kirigami

MpvObject {
    id: root

    required property Main hostWindow

    property bool sphereGrid: false
    property MpvView view: viewItem
    // True while the initial startup file/playlist (if one is configured) is being loaded, so
    // onPlaylistModelChanged()/onPlaySectionsModelChanged() can apply the "show at startup" settings.
    property bool loadingStartupFile: false
    property bool startupComplete: false
    property bool autoPlayPending: false
    property bool playAfterLoad: false

    signal setAudio(int id)

    anchors.left: (root.hostWindow.hideUI ? parent.left : PlaylistSettings.position === "left" ? (root.hostWindow.sectionsPanel.visible ? root.hostWindow.sectionsPanel.right : root.hostWindow.playlistPanel.right) : (root.hostWindow.layersPanel.visible ? root.hostWindow.layersPanel.right : root.hostWindow.slidesPanel.right))
    anchors.right: (root.hostWindow.hideUI ? parent.right : PlaylistSettings.position === "right" ? (root.hostWindow.playlistPanel.visible ? root.hostWindow.playlistPanel.left : root.hostWindow.sectionsPanel.left) : (root.hostWindow.slidesPanel.visible ? root.hostWindow.slidesPanel.left : root.hostWindow.layersPanel.left))
    anchors.top: parent.top
    height: root.hostWindow.playerFooter.visible ? parent.height - root.hostWindow.playerFooter.height : parent.height
    volume: AudioSettings.volume
    width: parent.width

    Component.onCompleted: {
        CPlay.player.mpv = root;
        CPlay.player.slides = CPlay.slides;
        root.gridToMapOnChanged();
    }
    function cuePlaylistItem(index, automatic, cueOnly = false) {
        if (index < 0 || index >= playlistModel.getPlayListSize())
            return;
        playItem.stop();
        root.pause = true;
        if (!automatic)
            root.hostWindow.loadingNotice.expectPlaylistItem(index);
        playItem.manualLoad = !automatic;
        autoPlayPending = !cueOnly && (automatic ? PlaylistSettings.autoPlayNext : root.autoPlay);
        root.loadItem(index);
        playlistModel.setPlayingVideo(index);
    }

    onPlaylistLoadFailed: path => {
        root.hostWindow.loadingNotice.expecting = false;
        root.hostWindow.displayOverlay.message(qsTr("Could not open playlist %1").arg(path));
    }
    onEndFile: function(reason) {
        if (reason === "error") {
            playAfterLoad = false;
            autoPlayPending = false;
            playItem.stop();
            if (playlistModel.rowCount() === 0) {
                return;
            }
            const title = playlistModel.mediaTitle(playlistModel.getPlayingVideo());
            root.hostWindow.displayOverlay.message(qsTr("Could not play: %1").arg(title));
            // only skip to next video if it's a youtube playList
            // to do: figure out why playback fails and act accordingly
            if (!root.hostWindow.playlistPanel.isYouTubePlaylist) {
                return;
            }
            return;
        }
        if (root.eofMode === 0 && CPlay.player.rewindMediaOnEOF()) {
            root.performRewind();
        } else if (root.eofMode === 1) {
            const current = playlistModel.getPlayingVideo();
            const count = playlistModel.getPlayListSize();
            if (current < 0 || count === 0 || (current + 1 >= count && !PlaylistSettings.repeat)) {
                root.pause = true;
                return;
            }
            cuePlaylistItem((current + 1) % count, true);
        }
    }
    onFadeDownTheRewind: {
        root.fadeImageDown();
        rewindAfterFades.start();
    }
    onFileLoaded: {
        if (root.standby.state === "fading") {
            playItem.stop();
            rewindAfterFades.stop();
            autoPlayPending = false;
            playAfterLoad = false;
        }
        loadingIndicatorParent.visible = false;
        root.hostWindow.playerHeader.audioTracks = getProperty("track-list").filter(track => track["type"] === "audio");
        if (root.standby.state !== "fading")
            root.pause = true;
        // The delay starts only after the new cue is ready and the load has paused it.
        if (playAfterLoad && playlistModel.getPlayingVideo() >= 0)
            playItem.restart();
        playAfterLoad = false;
        overlayImage.source = root.getOverlayFileUrl();
        overlayImage.opacity = (overlayImage.source !== "" ? 1 : 0);
    }
    onFileStarted: {
        playItem.stop();
        playAfterLoad = autoPlayPending;
        autoPlayPending = false;
        if (root.hostWindow.playlistPanel.isYouTubePlaylist) {
            loadingIndicatorParent.visible = true;
        }
    }
    onGridToMapOnChanged: {
        if (root.gridToMapOn < 3) {
            if (root.sphereGrid)
                root.resetOrientation();
            root.sphereGrid = false;
        } else if (!root.sphereGrid) {
            root.resetOrientation();
            root.sphereGrid = true;
        }
    }
    onPauseChanged: {
        if (pause) {
            root.hostWindow.playerFooter.playPauseButton.icon.name = "media-playback-start";
        } else {
            playItem.stop();
            root.hostWindow.playerFooter.playPauseButton.icon.name = "media-playback-pause";
        }
    }
    onPlaySectionsModelChanged: {
        // The views are shown automatically when their models have content, unless this is the
        // initial startup load and the corresponding "show at startup" setting says to keep it hidden.
        const showOnLoad = !loadingStartupFile || PlaylistSettings.playSectionsViewVisibilityAtStartup === 0;
        if (root.hostWindow.sectionsPanel.sectionsView.count > 0 && root.hostWindow.sectionsPanel.state === "hidden" && showOnLoad) {
            root.hostWindow.playerActions.toggleSectionsAction.trigger();
        }
    }
    onPlaylistModelChanged: {
        const showOnLoad = !loadingStartupFile || PlaylistSettings.playlistViewVisibilityAtStartup === 0;
        if (root.hostWindow.playlistPanel.playlistView.count > 0 && root.hostWindow.playlistPanel.state === "hidden" && showOnLoad) {
            root.hostWindow.playerActions.togglePlaylistAction.trigger();
        }
    }
    onReady: {
        const preferredAudioTrack = AudioSettings.preferredTrack;
        setProperty("aid", preferredAudioTrack === 0 ? "auto" : preferredAudioTrack);
        setProperty("alang", AudioSettings.preferredLanguage);
        // "Show always at startup" - show the views right away, regardless of whether a
        // playlist/file is loaded (or will be loaded) at startup.
        if (PlaylistSettings.playlistViewVisibilityAtStartup === 1 && root.hostWindow.playlistPanel.state === "hidden") {
            root.hostWindow.playerActions.togglePlaylistAction.trigger();
        }
        if (PlaylistSettings.playSectionsViewVisibilityAtStartup === 1 && root.hostWindow.sectionsPanel.state === "hidden") {
            root.hostWindow.playerActions.toggleSectionsAction.trigger();
        }
        if (root.hostWindow.startupMedia !== "") {
            loadingStartupFile = true;
            // Opened by the user in Explorer: ask for its mapping as File > Open does.
            if (ConfigModel.startupFileFromExplorer && root.hostWindow.startupMedia === ConfigModel.startupFile)
                root.hostWindow.openFile(CPlay.pathToUrl(root.hostWindow.startupMedia));
            else
                root.hostWindow.openMediaFile(root.hostWindow.startupMedia, false, PlaylistSettings.loadSiblings);
            // The load above runs synchronously, so onPlaylistModelChanged()/onPlaySectionsModelChanged()
            // have already run if they were triggered - clear the startup flag either way so later
            // loads are not affected.
            loadingStartupFile = false;
        }
        startupComplete = true;
        root.hostWindow.openPendingFiles();
    }
    onResetOrientation: {
        root.angle = GridSettings.surfaceAngle;
        root.radius = GridSettings.surfaceRadius;
        root.fov = GridSettings.surfaceFov;
        root.rotate = Qt.vector3d(GridSettings.surfaceRotateX, GridSettings.surfaceRotateY, GridSettings.surfaceRotateZ);
        root.translate = Qt.vector3d(GridSettings.surfaceTranslateX, GridSettings.surfaceTranslateY, GridSettings.surfaceTranslateZ);
    }
    onSetAudio: function(id) {
        setProperty("aid", id);
    }
    onStandbyChanged: {
        if (standby.state === "failed")
            root.hostWindow.displayOverlay.message(qsTr("Could not prepare playlist item %1").arg(standby.index + 1));
    }

    Timer {
        id: rewindAfterFades

        interval: PlaybackSettings.fadeDuration

        onTriggered: {
            root.pause = true;
            root.position = 0;
            root.rewind();
        }
    }
    Timer {
        id: playItem

        interval: PlaylistSettings.autoPlayAfterTime * 1000

        onTriggered: {
            if (root.playlistModel.getPlayingVideo() >= 0 && (manualLoad ? root.autoPlay : PlaylistSettings.autoPlayNext))
                root.pause = false;
        }
        property bool manualLoad: false
    }
    Connections {
        function onBackgroundVisibilityChanged() {
            root.opacity = 1 - CPlay.player.backgroundVisibilityOnMaster();
        }
        function onLoadFromPlaylist(index) {
            root.cuePlaylistItem(index, false);
        }
        function onLoadFromSections(index) {
            if(index >= 0){
                root.pause = true;
            }
            root.loadSection(index);
        }
        function onNext() {
            root.hostWindow.playerActions.playNextAction.trigger();
        }
        function onPause() {
            playItem.stop();
            root.playAfterLoad = false;
            root.autoPlayPending = false;
            root.pause = true;
        }
        function onPlay() {
            root.pause = false;
        }
        function onPlaypause() {
            root.hostWindow.playerActions.playPauseAction.trigger();
        }
        function onPrevious() {
            root.hostWindow.playerActions.playPreviousAction.trigger();
        }
        function onSeek(offset) {
            root.command(["add", "time-pos", offset]);
        }
        function onStop() {
            root.position = 0;
            root.pause = true;
        }

        target: CPlay.player
    }
    Rectangle {
        id: loadingIndicatorParent

        anchors.centerIn: parent
        color: {
            let color = Kirigami.Theme.backgroundColor;
            Qt.hsla(color.hslHue, color.hslSaturation, color.hslLightness, 0.2);
        }
        visible: false

        Kirigami.Icon {
            id: loadingIndicator

            anchors.centerIn: parent
            height: Kirigami.Units.iconSizes.large
            source: "view-refresh"
            width: Kirigami.Units.iconSizes.large

            Component.onCompleted: {
                parent.width = width + 10;
                parent.height = height + 10;
            }

            RotationAnimator {
                duration: 1500
                from: 0
                loops: Animation.Infinite
                running: true
                target: loadingIndicator
                to: 360
            }
        }
    }
    // Keeps the main video black while a file loads or nothing is loaded, so the background
    // image behind it does not flash through (the video's opacity follows the visibility).
    Rectangle {
        anchors.fill: parent
        color: "black"
    }
    MpvView {
        id: viewItem
        anchors.fill: parent
        mpvObject: root
        renderingPriority: 2
    }
    Image {
        id: overlayImage
        anchors.fill: parent
        fillMode: Image.PreserveAspectFit
        opacity: 1
    }
    Label {
        id: label
        anchors.fill: parent
        color: Kirigami.Theme.textColor
        visible: root.hostWindow.textureWindow.visible && UserInterfaceSettings.floatingWindowShowsMainVideoLayer && !UserInterfaceSettings.floatingWindowShows3DView && UserInterfaceSettings.floatingWindowShowOnlyMainVideoInLayer
        font.pointSize: parseInt(UserInterfaceSettings.osdFontSize)
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        text: "Main video playing in floating window"
        background: Rectangle {
            color: Kirigami.Theme.backgroundColor
            opacity: 0.5
        }
    }
}
