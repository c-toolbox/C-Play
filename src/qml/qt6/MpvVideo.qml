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
import QtQuick.Layouts

import org.ctoolbox.cplay
import org.kde.kirigami as Kirigami

MpvObject {
    id: root

    property bool sphereGrid: false
    property MpvView view: view
    // True while the initial startup file/playlist (if one is configured) is being loaded, so
    // onPlaylistModelChanged()/onPlaySectionsModelChanged() can apply the "show at startup" settings.
    property bool loadingStartupFile: false

    signal setAudio(int id)

    anchors.left: (window.hideUI ? parent.left : PlaylistSettings.position === "left" ? (playSections.visible ? playSections.right : playList.right) : (layers.visible ? layers.right : slides.right))
    anchors.right: (window.hideUI ? parent.right : PlaylistSettings.position === "right" ? (playList.visible ? playList.left : playSections.left) : (slides.visible ? slides.left : layers.left))
    anchors.top: parent.top
    height: footer.visible ? parent.height - footer.height : parent.height
    volume: AudioSettings.volume
    width: parent.width

    Component.onCompleted: {
        playerController.mpv = root;
        playerController.slides = app.slides;
        mpv.gridToMapOnChanged();
    }
    onEndFile: {
        if (reason === "error") {
            if (playlistModel.rowCount() === 0) {
                return;
            }
            const title = playlistModel.mediaTitle(playlistModel.getPlayingVideo());
            osd.message(qsTr("Could not play: %1").arg(title));
            // only skip to next video if it's a youtube playList
            // to do: figure out why playback fails and act accordingly
            if (!playList.isYouTubePlaylist) {
                return;
            }
            return;
        }
        if (mpv.eofMode === 0 && playerController.rewindMediaOnEOF()) {
            mpv.performRewind();
        } else if (mpv.eofMode === 1) {
            // Continue
            if (playList.playlistView.count <= 1) {
                return;
            }
            const nextFileRow = playlistModel.getPlayingVideo() + 1;
            if (nextFileRow < playList.playlistView.count) {
                mpv.pause = true;
                mpv.position = 0;
                mpv.loadItem(nextFileRow);
                mpv.playlistModel.setPlayingVideo(nextFileRow);
                if (PlaylistSettings.autoPlayNext)
                    playItem.start();
            } else {
                // Last file in playlist
                if (PlaylistSettings.repeat) {
                    mpv.pause = true;
                    mpv.position = 0;
                    mpv.loadItem(0);
                    mpv.playlistModel.setPlayingVideo(0);
                    if (PlaylistSettings.autoPlayNext)
                        playItem.start();
                }
            }
        }
    }
    onFadeDownTheRewind: {
        mpv.fadeImageDown();
        rewindAfterFades.start();
    }
    onFileLoaded: {
        if (mpv.standby.state === "fading") {
            playItem.stop();
            rewindAfterFades.stop();
        }
        loadingIndicatorParent.visible = false;
        header.audioTracks = getProperty("track-list").filter(track => track["type"] === "audio");
        mpv.pause = true;
        overlayImage.source = mpv.getOverlayFileUrl();
        overlayImage.opacity = (overlayImage.source !== "" ? 1 : 0);
    }
    onFileStarted: {
        if (playList.isYouTubePlaylist) {
            loadingIndicatorParent.visible = true;
        }
    }
    onGridToMapOnChanged: {
        if (mpv.gridToMapOn < 3) {
            if (root.sphereGrid)
                mpv.resetOrientation();
            root.sphereGrid = false;
        } else if (!root.sphereGrid) {
            mpv.resetOrientation();
            root.sphereGrid = true;
        }
    }
    onPauseChanged: {
        if (pause) {
            footer.playPauseButton.icon.name = "media-playback-start";
        } else {
            footer.playPauseButton.icon.name = "media-playback-pause";
        }
    }
    onPlaySectionsModelChanged: {
        // The views are shown automatically when their models have content, unless this is the
        // initial startup load and the corresponding "show at startup" setting says to keep it hidden.
        const showOnLoad = !loadingStartupFile || PlaylistSettings.playSectionsViewVisibilityAtStartup === 0;
        if (playSections.sectionsView.count > 0 && playSections.state === "hidden" && showOnLoad) {
            actions.toggleSectionsAction.trigger();
        }
    }
    onPlaylistModelChanged: {
        const showOnLoad = !loadingStartupFile || PlaylistSettings.playlistViewVisibilityAtStartup === 0;
        if (playList.playlistView.count > 0 && playList.state === "hidden" && showOnLoad) {
            actions.togglePlaylistAction.trigger();
        }
    }
    onReady: {
        setProperty("screenshot-template", LocationSettings.screenshotTemplate);
        setProperty("screenshot-format", LocationSettings.screenshotFormat);
        const preferredAudioTrack = AudioSettings.preferredTrack;
        setProperty("aid", preferredAudioTrack === 0 ? "auto" : preferredAudioTrack);
        setProperty("alang", AudioSettings.preferredLanguage);
        // "Show always at startup" - show the views right away, regardless of whether a
        // playlist/file is loaded (or will be loaded) at startup.
        if (PlaylistSettings.playlistViewVisibilityAtStartup === 1 && playList.state === "hidden") {
            actions.togglePlaylistAction.trigger();
        }
        if (PlaylistSettings.playSectionsViewVisibilityAtStartup === 1 && playSections.state === "hidden") {
            actions.toggleSectionsAction.trigger();
        }
        if (app.getStartupFile() !== "") {
            loadingStartupFile = true;
            openMediaFile(app.getStartupFile(), false, PlaylistSettings.loadSiblings);
            // The load above runs synchronously, so onPlaylistModelChanged()/onPlaySectionsModelChanged()
            // have already run if they were triggered - clear the startup flag either way so later
            // loads are not affected.
            loadingStartupFile = false;
        }
    }
    onResetOrientation: {
        mpv.angle = GridSettings.surfaceAngle;
        mpv.radius = GridSettings.surfaceRadius;
        mpv.fov = GridSettings.surfaceFov;
        mpv.rotate = Qt.vector3d(GridSettings.surfaceRotateX, GridSettings.surfaceRotateY, GridSettings.surfaceRotateZ);
        mpv.translate = Qt.vector3d(GridSettings.surfaceTranslateX, GridSettings.surfaceTranslateY, GridSettings.surfaceTranslateZ);
    }
    onSetAudio: {
        setProperty("aid", id);
    }
    onStandbyChanged: {
        if (standby.state === "failed")
            osd.message(qsTr("Could not prepare playlist item %1").arg(standby.index + 1));
    }

    Timer {
        id: rewindAfterFades

        interval: PlaybackSettings.fadeDuration

        onTriggered: {
            mpv.pause = true;
            mpv.position = 0;
            mpv.rewind();
        }
    }
    Timer {
        id: playItem

        interval: PlaylistSettings.autoPlayAfterTime * 1000

        onTriggered: {
            mpv.pause = false;
        }
    }
    Connections {
        function onBackgroundVisibilityChanged() {
            root.opacity = 1 - playerController.backgroundVisibilityOnMaster();
        }
        function onLoadFromPlaylist(index) {
            root.pause = true;
            root.position = 0;
            loadNotice.expectPlaylistItem(index);
            root.loadItem(index);
            root.playlistModel.setPlayingVideo(index);
            if (mpv.autoPlay)
                playItem.start();
        }
        function onLoadFromSections(index) {
            if(index >= 0){
                root.pause = true;
            }
            root.loadSection(index);
        }
        function onNext() {
            actions.playNextAction.trigger();
        }
        function onPause() {
            root.pause = true;
        }
        function onPlay() {
            root.pause = false;
        }
        function onPlaypause() {
            actions.playPauseAction.trigger();
        }
        function onPrevious() {
            actions.playPreviousAction.trigger();
        }
        function onSeek(offset) {
            root.command(["add", "time-pos", offset]);
        }
        function onStop() {
            root.position = 0;
            root.pause = true;
        }

        target: playerController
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
        id: view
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
        visible: floatingTextureWindow.visible && UserInterfaceSettings.floatingWindowShowsMainVideoLayer && !UserInterfaceSettings.floatingWindowShows3DView && UserInterfaceSettings.floatingWindowShowOnlyMainVideoInLayer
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
