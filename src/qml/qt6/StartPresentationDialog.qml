/*
 * SPDX-FileCopyrightText: 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Dialog {
    id: root

    required property var deck
    required property var controller
    required property var video
    required property var lighting
    signal startRequested(int index, int hold, int wait)

    property int index: -1
    property var target: null
    property var state: ({})
    property bool loading: false
    property bool loadFailed: false
    readonly property var player: state.player
    readonly property var media: resolveMedia()
    readonly property bool canRestoreLights: !!lighting && lighting.connected && lighting.liveMode
            && state.servers?.length === 1 && state.servers[0] === lighting.serverUrl.replace(/\/+$/, "")
    modal: true
    width: Math.min(510, parent ? parent.width - 24 : 510)
    title: qsTr("Start presentation from slide %1").arg(index + 1)

    function openFor(row, holdSeconds, waitSeconds) {
        target = deck.slide(row);
        if (!target)
            return;
        index = row;
        if (!loading)
            loadFailed = false;
        hold.value = holdSeconds;
        click.value = waitSeconds;
        updateState();
        restorePlayer.checked = !!player && media.ready;
        restoreScenes.checked = canRestoreLights;
        open();
    }

    function updateState() {
        state = deck.timelineModel.slideStartInfo(index, hold.value * 1000, click.value * 1000);
    }

    // Control layers name an item by its zero-based row or by its display name.
    function resolveRow(key, count, matches) {
        if (/^\d+$/.test(key))
            return Number(key) < count ? Number(key) : -1;
        for (let i = 0; i < count; ++i) {
            if (matches(i))
                return i;
        }
        return -1;
    }

    function resolveMedia() {
        if (!player || !video)
            return {};
        const list = video.playlistModel;
        if (player.source) {
            const i = resolveRow(player.source, list.getPlayListSize(), row => list.mediaTitle(row) === player.source
                                 || list.listTitle(row) === player.source || list.fileName(row) === player.source);
            if (i < 0)
                return { note: qsTr("Playlist item missing · %1").arg(player.source) };
            if (loading)
                return { note: qsTr("Loading %1…").arg(player.source) };
            if (i !== list.playingVideo || loadFailed || !(video.duration > 0)) {
                if (video.playSectionsModel.currentEditItemNeedsSave())
                    return { note: qsTr("Save the current item's edits before cueing %1.").arg(player.source) };
                return { cue: i, note: qsTr("Cue %1 paused to restore its position. Cueing changes the main output immediately.").arg(player.source) };
            }
        }
        const sections = video.playSectionsModel;
        let section = -1;
        let position = player.position;
        let playing = player.playing;
        if (player.section) {
            section = resolveRow(player.section, sections.getNumberOfSections(), i => sections.sectionTitle(i) === player.section);
            if (section < 0)
                return { note: qsTr("Section missing · %1").arg(player.section) };
            const start = sections.sectionStartTime(section);
            const end = sections.sectionEndTime(section);
            if (!player.known)
                position += start;
            const mode = sections.sectionEOSMode(section);
            if (end > start && position >= end) {
                if (mode === 4)
                    position = start + (position - start) % (end - start);
                else if (mode === 0 || mode === 1) {
                    position = end;
                    playing = false;
                } else if (mode === 3)
                    return { note: qsTr("Automatic section changes need a manual cue.") };
            }
        }
        if (!(video.duration > 0) || position > video.duration)
            return { note: qsTr("The estimated position is outside the loaded media.") };
        return { ready: true, section: section, position: position, playing: playing };
    }

    function startLive() {
        // A remote edit can move a row while this dialog is open.
        if (!target || target !== deck.slide(index)) {
            reject();
            return;
        }
        updateState();
        const m = resolveMedia();
        if (restorePlayer.checked && m.ready) {
            controller.Pause();
            video.loadSection(m.section);
            controller.SetSpeed(player.speed);
            controller.SetPosition(m.position);
            if (m.playing)
                controller.Play();
        }
        // Only reconcile scenes addressed by this show on the connected live
        // server. Never dispatch old REST/TCP layers or queue preview changes.
        if (restoreScenes.checked && canRestoreLights) {
            for (const name of state.sceneNames) {
                const active = lighting.appliedScenes.includes(name);
                if (state.scenes.includes(name) && !active)
                    lighting.applyScene(name);
                else if (!state.scenes.includes(name) && active)
                    lighting.unapplyScene(name);
            }
        }
        accept();
        startRequested(index, hold.value, click.value);
    }

    Connections {
        target: root.deck
        function onSlideModelChanged() {
            if (root.visible)
                root.reject();
        }
    }
    Connections {
        target: root.video
        function onFileLoaded() {
            if (root.loading) {
                root.loading = false;
                restorePlayer.checked = root.media.ready === true;
            }
        }
        function onEndFile(reason) {
            if (root.loading && reason === "error") {
                root.loadFailed = true;
                root.loading = false;
            }
        }
    }

    component Note: Label {
        Layout.fillWidth: true
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
    }

    contentItem: ColumnLayout {
        spacing: 10
        Note {
            font.bold: true
            text: root.target ? root.target.getLayersName() : ""
        }
        Note {
            text: qsTr("This replaces the live slide on all nodes. The chosen slide runs its entrance and commands. Earlier one-shot commands stay silent.")
        }
        Note {
            visible: root.target?.slideSkipped ?? false
            text: qsTr("This slide is skipped. It will play once and keep its skip setting.")
        }
        GridLayout {
            visible: root.state.previous >= 0
            columns: 2
            Label { text: qsTr("Manual hold (seconds)") }
            SpinBox {
                id: hold
                editable: true
                from: 0
                to: 86400
                onValueModified: root.updateState()
            }
            Label { text: qsTr("Wait per click (seconds)") }
            SpinBox {
                id: click
                editable: true
                from: 0
                to: 86400
                onValueModified: root.updateState()
            }
        }
        Note {
            text: qsTr("Estimated show time · %1 s").arg(((root.state.now ?? 0) / 1000).toFixed(2))
                + (root.state.unmodelled ? qsTr("   ·   %n earlier cue(s) omitted", "", root.state.unmodelled) : "")
        }
        CheckBox {
            id: restorePlayer
            visible: root.media.ready === true
            text: qsTr("Restore main player · %1 s · %2").arg((root.media.position ?? 0).toFixed(2))
                    .arg(root.media.playing ? qsTr("Play") : qsTr("Pause"))
        }
        Note {
            visible: !!root.player && !root.media.ready
            text: qsTr("Main player restore unavailable. %1").arg(root.media.note ?? "")
        }
        Button {
            visible: root.media.cue !== undefined
            text: qsTr("Cue playlist item paused")
            onClicked: {
                const row = root.media.cue;
                root.loading = true;
                root.loadFailed = false;
                root.video.cuePlaylistItem(row, false, true);
            }
        }
        CheckBox {
            id: restoreScenes
            visible: !!root.state.sceneNames?.length && root.canRestoreLights
            text: qsTr("Restore C-Lux scene switches")
        }
        Note {
            visible: !!root.state.sceneNames?.length
            text: {
                if (!root.canRestoreLights)
                    return qsTr("Restoring C-Lux scenes needs a live connection to the show's light server.");
                const names = root.state.sceneNames.filter(n => root.state.scenes.includes(n));
                return (names.length ? qsTr("Active scenes · %1").arg(names.join(", ")) : qsTr("Turn off the show's scenes."))
                        + " " + qsTr("Newly applied lighting timelines start at zero.");
            }
        }
    }
    footer: DialogButtonBox {
        Button {
            text: qsTr("Cancel")
            DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
        }
        Button {
            text: qsTr("Start live")
            enabled: !root.loading && !!root.target
            highlighted: true
            DialogButtonBox.buttonRole: DialogButtonBox.ActionRole
            onClicked: root.startLive()
        }
    }
}
