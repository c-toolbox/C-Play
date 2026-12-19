/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Window
import QtQuick.Layouts
import QtQuick.Controls

import org.kde.kirigami as Kirigami
import org.ctoolbox.cplay
import "Components/WindowHelpers.js" as WindowHelpers

Kirigami.ApplicationWindow {
    id: root

    required property Main hostWindow

    color: Kirigami.Theme.alternateBackgroundColor
    height: 800
    title: qsTr("Log and Measurements")
    visible: false
    width: 1300

    ListModel { id: statsModel }

    ListModel { id: nodeModel }

    ListModel { id: loadFailuresModel }

    ListModel { id: measurementModel }

    ListModel { id: displaySyncModel }

    ListModel { id: displayIssueModel }

    // Last result from CPlay.player.nodeDisplaySync.
    property var displaySync: ({})

    // Last summary from CPlay.player.nodeMeasurement.
    property var measurement: ({})
    readonly property bool measurementRunning: measurement.running === true
    readonly property bool measurementHasData: (measurement.rows || []).length > 0

    // --- measurement timeline graph ---
    // Downsampled series from CPlay.player.nodeMeasurementTimeline().
    property var timeline: ({})
    property real timelineCrosshair: -1
    readonly property bool timelineVisible: root.visible && nodeTelemetryCheck.checked
                                            && root.measurementHasData && measurementTabs.currentIndex === 1

    // Categorical palette (validated for colour-vision deficiency in this fixed order), one
    // step set per theme. A node keeps its slot by its position: master first, then node id.
    readonly property bool darkTheme: Kirigami.ColorUtils.brightnessForColor(Kirigami.Theme.backgroundColor) === Kirigami.ColorUtils.Dark
    readonly property var seriesPalette: darkTheme
        ? ["#3987e5", "#d95926", "#199e70", "#c98500", "#d55181", "#0ca30c", "#9085e9", "#e66767"]
        : ["#2a78d6", "#eb6834", "#1baf7a", "#eda100", "#e87ba4", "#008300", "#6250d6", "#e34948"]

    // Per series { color, other }. Up to 8 nodes get a colour each; with more, the first 7
    // keep theirs and the rest fold into thin muted "other" lines (never a generated 9th hue).
    readonly property var timelineStyles: {
        const n = (timeline.series || []).length;
        const coloured = n <= seriesPalette.length ? n : seriesPalette.length - 1;
        const styles = [];
        for (let i = 0; i < n; ++i)
            styles.push(i < coloured ? { "color": seriesPalette[i], "other": false }
                                     : { "color": Kirigami.Theme.disabledTextColor, "other": true });
        return styles;
    }

    readonly property var timelineLegend: {
        const series = timeline.series || [];
        const legend = [];
        let others = 0;
        for (let i = 0; i < series.length; ++i) {
            const style = timelineStyles[i] || {};
            if (style.other)
                others++;
            else
                legend.push({ "name": series[i].name, "color": style.color, "other": false });
        }
        if (others > 0)
            legend.push({ "name": qsTr("Other nodes (%1)").arg(others), "color": Kirigami.Theme.disabledTextColor, "other": true });
        return legend;
    }

    // Name the lines at their ends when there are few enough to read that way.
    readonly property bool timelineDirectLabels: (timeline.series || []).length <= 4

    function refreshTimeline() {
        if (!timelineVisible)
            return;
        // About one time slot per two pixels of plot width.
        timeline = CPlay.player.nodeMeasurementTimeline(Math.max(50, Math.floor((renderChart.plotW || 600) / 2)));
    }

    onTimelineVisibleChanged: refreshTimeline()

    // Reports arrive per node and per interval: redraw at most once a second while recording.
    Timer {
        id: timelineRefreshTimer
        interval: 1000
        onTriggered: root.refreshTimeline()
    }

    onVisibleChanged: {
        if (visible) {
            // Center over the main application window. From this nested component "window" is
            // that outer window, not this one. The top edge is clamped so a dialog taller than
            // the main window never rises above its top corner.
            x = root.hostWindow.x + (root.hostWindow.width - width) / 2;
            y = Math.max(root.hostWindow.y, root.hostWindow.y + (root.hostWindow.height - height) / 2);
            if (nodeTelemetryCheck.checked) {
                updateNodeTable();
                updateDisplaySyncTable();
                updateMeasurementTable();
            }
            updateNodeLoadFailureTable();
        }
    }

    Connections {
        target: CPlay.player
        function onNodeTelemetryChanged() {
            if (root.visible && nodeTelemetryCheck.checked)
                root.updateNodeTable();
        }
        function onNodeDisplaySyncChanged() {
            if (root.visible && nodeTelemetryCheck.checked)
                root.updateDisplaySyncTable();
        }
        function onNodeMeasurementChanged() {
            if (!root.visible)
                return;
            root.updateMeasurementTable();
            if (!root.measurementRunning)
                root.refreshTimeline();          // started, stopped: show it now
            else if (!timelineRefreshTimer.running)
                timelineRefreshTimer.start();
        }
    }

    // --- node measurement over time ---------------------------------------------------

    function fmtDuration(ms) {
        const total = Math.floor(Math.max(0, ms || 0) / 1000);
        const h = Math.floor(total / 3600);
        const m = Math.floor((total % 3600) / 60);
        const s = total % 60;
        const pad = n => (n < 10 ? "0" : "") + n;
        return (h > 0 ? h + ":" + pad(m) : String(m)) + ":" + pad(s);
    }

    // "avg / peak" of a stat map ({count, avg, min, max}); "n/a" when never measured.
    function pctAvgPeak(s) {
        if (!s || s.count === 0)
            return "n/a";
        return fmt(s.avg, 0) + " / " + fmt(s.max, 0) + " %";
    }

    function mbps(v) {
        return (v === undefined || v === null || v < 0) ? "n/a" : fmt(v, v < 10 ? 1 : 0) + " MB/s";
    }

    function mbpsAvgPeak(s) {
        if (!s || s.count === 0)
            return "n/a";
        return fmt(s.avg, s.avg < 10 ? 1 : 0) + " / " + fmt(s.max, s.max < 10 ? 1 : 0) + " MB/s";
    }

    function measurementInputTip(r) {
        return [qsTr("Read by the video layers from their files, average / peak over %1 reports.").arg(r.samples),
                qsTr("What playback pulls, whether from the disk or the OS file cache.")].join("\n");
    }

    function measurementDiskTip(r) {
        const lines = [qsTr("Volume of the main video, all readers, physical reads only (Windows counters)."),
                       qsTr("Average / peak over the reports that had a value.")];
        if (!r.diskVolume)
            return lines.concat([qsTr("No volume measured (no local file, or counters unavailable).")]).join("\n");
        lines.push("");
        lines.push(qsTr("Volume: %1").arg(r.diskVolume + (r.diskNetwork ? qsTr(" (network share)") : "")));
        lines.push(qsTr("Read: %1").arg(mbpsAvgPeak(r.diskReadMBps)));
        if (!r.diskNetwork)
            lines.push(qsTr("Busy: %1").arg(pctAvgPeak(r.diskBusy)));
        const ms = r.diskReadMs;
        lines.push(qsTr("Read time: %1").arg(ms && ms.count > 0 ? fmt(ms.avg, 2) + " / " + fmt(ms.max, 2) + " ms" : "n/a"));
        return lines.join("\n");
    }

    function measurementStatusText() {
        const m = measurement;
        if (!m.startMs)
            return qsTr("No measurement yet");
        const parts = [m.running ? qsTr("Recording") : qsTr("Stopped"),
                       fmtDuration(m.durationMs),
                       qsTr("%1 reports").arg(m.sampleCount || 0)];
        if (m.truncated)
            parts.push(qsTr("CSV sample limit reached"));
        return parts.join(" · ");
    }

    function measurementGpuTip(r, title) {
        const lines = [title, qsTr("Average / peak over %1 reports (%2).").arg(r.samples).arg(fmtDuration(r.durationMs))];
        const engines = r.gpuEngines || {};
        const types = Object.keys(engines);
        if (types.length === 0)
            return lines.concat([qsTr("No GPU counters on this computer (Windows only).")]).join("\n");
        types.sort((a, b) => engines[b].avg - engines[a].avg);
        lines.push("");
        for (const t of types)
            lines.push(t + ": " + pctAvgPeak(engines[t]));
        lines.push("");
        lines.push(qsTr("Busiest engine: %1").arg(pctAvgPeak(r.gpuLoad)));
        return lines.join("\n");
    }

    function updateMeasurementTable() {
        measurement = CPlay.player.nodeMeasurement || {};
        const rows = measurement.rows || [];
        // Updated in place, like the telemetry table, so open tooltips stay open.
        while (measurementModel.count > rows.length)
            measurementModel.remove(measurementModel.count - 1);
        for (let i = 0; i < rows.length; ++i) {
            const r = rows[i];
            const fps = r.fps || {};
            const entry = {
                "rowName": r.name,
                "rowSamples": String(r.samples),
                "rowFps": fps.count > 0 ? fmt(fps.avg, 1) + " / " + fmt(fps.min, 1) : "-",
                "rowGpu": pctAvgPeak(r.gpuRender && r.gpuRender.count > 0 ? r.gpuRender : r.gpuLoad),
                "rowGpuDec": pctAvgPeak(r.gpuDecode),
                "rowVoDrops": String(r.voDrops),
                "rowDecDrops": String(r.decoderDrops),
                "rowOffset": r.syncOffsetMs && r.syncOffsetMs.count > 0 ? fmt(r.syncOffsetMs.max, 1) + " ms" : "-",
                "rowInput": mbpsAvgPeak(r.inputMBps),
                "rowDisk": mbpsAvgPeak(r.diskReadMBps),
                "tipInput": measurementInputTip(r),
                "tipDisk": measurementDiskTip(r),
                "rowDecoder": decoderCell(r),
                "tipName": qsTr("%1 reports over %2.").arg(r.samples).arg(fmtDuration(r.durationMs)),
                "tipFps": fps.count > 0
                          ? qsTr("Average / lowest frame rate while a video was playing (%1 of %2 reports).").arg(fps.count).arg(r.samples)
                          : qsTr("No video was playing during the measurement."),
                "tipGpu": measurementGpuTip(r, qsTr("Render load (busiest 3D engine).")),
                "tipGpuDec": measurementGpuTip(r, qsTr("Hardware video decode load (busiest VideoDecode engine, e.g. NVDEC).")),
                "tipDecoder": decoderTip(r)
            };
            if (i < measurementModel.count)
                measurementModel.set(i, entry);
            else
                measurementModel.append(entry);
        }
    }

    // Node load failures are always-on (independent of the telemetry toggle), so this table is
    // refreshed whenever the failure set changes and shown only while there are entries.
    Connections {
        target: CPlay.player
        function onNodeLoadFailuresChanged() {
            if (root.visible)
                root.updateNodeLoadFailureTable();
        }
    }

    function updateNodeLoadFailureTable() {
        loadFailuresModel.clear();
        const rows = CPlay.player.nodeLoadFailures;
        if (!rows)
            return;
        for (const r of rows) {
            let layerText = r.layerTitle || "-";
            if (r.layerType && r.layerType !== "")
                layerText += " (" + r.layerType + ")";
            loadFailuresModel.append({
                "rowName": r.name,
                "rowPath": r.path,
                "rowLayer": layerText,
                "rowError": r.error
            });
        }
    }

    function fmt(v, digits) {
        return (v === undefined || v === null) ? "-" : Number(v).toFixed(digits);
    }

    // --- node telemetry: cell summaries and hover details ------------------------------

    function layerName(d) {
        const name = d.layer || qsTr("video layer");
        return d.file ? name + " (" + d.file + ")" : name;
    }

    // Short decoder label: "Vulkan HW", "Vulkan SW", "d3d11va", "SW".
    function decoderLabel(d) {
        if (d.engine === "vulkan")
            return d.hw ? qsTr("Vulkan HW") : qsTr("Vulkan SW");
        return d.hw ? d.hwdec : qsTr("SW");
    }

    function decoderSummary(d) {
        const codec = (d.codec || "?").toUpperCase();
        return codec + " · " + decoderLabel(d);
    }

    function decoderCell(r) {
        const layers = r.layers || [];
        if (layers.length === 0) // node without per-layer details (older build) or nothing loaded
            return r.layerCount > 0 ? ((r.hwCurrent && r.hwCurrent !== "no" ? r.hwCurrent : "sw") + " / " + (r.videoCodec || "-")) : "-";
        const first = decoderSummary(layers[0]);
        const others = layers.slice(1).filter(d => decoderSummary(d) !== first).length;
        return others > 0 ? first + " +" + others : first;
    }

    function decoderTip(r) {
        const layers = r.layers || [];
        if (layers.length === 0)
            return qsTr("Decoder and codec of the first video layer.\nNo per-layer details from this node.");
        const blocks = [];
        for (const d of layers) {
            const lines = [layerName(d)];
            const size = d.width > 0 && d.height > 0 ? d.width + "×" + d.height : "";
            const rate = d.nominalFps > 0 ? fmt(d.nominalFps, 3) + " fps" : "";
            if (d.engine === "vulkan") {
                lines.push(qsTr("  Engine: Vulkan engine (FFmpeg + libplacebo)"));
                lines.push(d.hw ? qsTr("  Decoding: hardware (Vulkan Video)")
                                : qsTr("  Decoding: software (CPU), no Vulkan decoder for this stream"));
                lines.push(d.upload === "interop" ? qsTr("  To OpenGL: zero-copy interop (video memory)")
                                                  : qsTr("  To OpenGL: host memory upload (slower fallback)"));
                lines.push(qsTr("  Codec: %1").arg([d.codec || "?", size, rate].filter(s => s).join(" · ")));
                if (d.outputFormat)
                    lines.push(qsTr("  Output: %1").arg(d.outputFormat));
            } else {
                lines.push(qsTr("  Engine: mpv"));
                lines.push(d.hw ? qsTr("  Decoding: hardware (%1)").arg(d.hwdec)
                                : qsTr("  Decoding: software (CPU)"));
                const codec = d.codecLong && d.codecLong !== d.codec ? (d.codec || "?") + " (" + d.codecLong + ")" : (d.codec || "?");
                lines.push(qsTr("  Codec: %1").arg([codec, size, rate].filter(s => s).join(" · ")));
                if (d.pixfmt)
                    lines.push(qsTr("  Pixel format: %1").arg(d.hwPixfmt ? d.pixfmt + " (hw: " + d.hwPixfmt + ")" : d.pixfmt));
            }
            blocks.push(lines.join("\n"));
        }
        return blocks.join("\n\n");
    }

    function fpsTip(r) {
        const lines = [qsTr("Lowest frame rate shown across the video layers (worst case).")];
        for (const d of (r.layers || [])) {
            const shown = d.fps >= 0 ? fmt(d.fps, 1) : qsTr("measuring");
            const nominal = d.nominalFps > 0 ? qsTr(" of %1").arg(fmt(d.nominalFps, 3)) : "";
            lines.push("  " + layerName(d) + ": " + shown + nominal + " fps");
        }
        return lines.join("\n");
    }

    function voDropsTip(r) {
        const lines = [qsTr("Frames decoded but dropped because they were late for display, since the previous report.")];
        for (const d of (r.layers || []))
            lines.push("  " + layerName(d) + ": " + (d.voDrops ?? 0));
        return lines.join("\n");
    }

    function decDropsTip(r) {
        const lines = [qsTr("Frames the decoder skipped to keep up, since the previous report.")];
        for (const d of (r.layers || [])) {
            if (d.engine === "vulkan")
                lines.push("  " + layerName(d) + ": " + qsTr("n/a (the Vulkan engine counts late frames under VO drops)"));
            else
                lines.push("  " + layerName(d) + ": " + (d.decDrops ?? 0));
        }
        return lines.join("\n");
    }

    function layersTip(r) {
        const layers = r.layers || [];
        if (layers.length === 0)
            return qsTr("Video layers with media loaded.");
        return layers.map(d => layerName(d) + " — " + (d.engine === "vulkan" ? qsTr("Vulkan engine") : qsTr("mpv"))).join("\n");
    }

    // Render (3D engine) load; older nodes only report the summed "gpuLoad".
    function gpuRenderCell(r) {
        if (!r.online)
            return "-";
        if (r.gpuRender >= 0)
            return fmt(r.gpuRender, 0) + " %";
        return r.gpuLoad >= 0 ? fmt(r.gpuLoad, 0) + " %" : "n/a";
    }

    function gpuDecodeCell(r) {
        if (!r.online)
            return "-";
        return (r.gpuDecode >= 0) ? fmt(r.gpuDecode, 0) + " %" : "n/a";
    }

    function gpuTip(r) {
        const lines = [qsTr("GPU load per engine (Windows performance counters, n/a elsewhere).")];
        if (!r.online)
            return lines[0];
        const engines = r.gpuEngines || {};
        const types = Object.keys(engines);
        if (types.length === 0) {
            if (r.gpuLoad >= 0)
                lines.push(qsTr("This node reports only a total (older C-Play version)."));
            return lines.join("\n");
        }
        types.sort((a, b) => engines[b] - engines[a]);
        lines.push("");
        for (const t of types)
            lines.push(t + ": " + fmt(engines[t], 0) + " %");
        lines.push("");
        lines.push(qsTr("Busiest engine: %1 %").arg(fmt(r.gpuLoad, 0)));
        lines.push(qsTr("Engines run in parallel; each value is the load of the busiest engine of that type."));
        return lines.join("\n");
    }

    function inputCell(r) {
        return r.online ? mbps(r.inputMBps) : "-";
    }

    function inputTip(r) {
        const lines = [qsTr("Read by the video layers from their files, since the previous report."),
                       qsTr("What playback pulls, whether from the disk or the OS file cache.")];
        for (const d of (r.layers || []))
            lines.push("  " + layerName(d) + ": " + mbps(d.inputMBps));
        return lines.join("\n");
    }

    function diskCell(r) {
        if (!r.online)
            return "-";
        if (!r.diskVolume)
            return r.layerCount > 0 ? "n/a" : "-";
        return mbps(r.diskReadMBps);
    }

    function diskTip(r) {
        const lines = [qsTr("Read activity of the volume the main video (first layer) is on, from Windows performance counters."),
                       qsTr("Counts every process reading it, physical reads only.")];
        if (!r.online)
            return lines.join("\n");
        lines.push("");
        if (!r.diskVolume) {
            lines.push(r.layerCount > 0 ? qsTr("No local disk or network share for this video (stream, older node, or not Windows).")
                                        : qsTr("No video loaded."));
            return lines.join("\n");
        }
        lines.push(qsTr("Volume: %1").arg(r.diskVolume + (r.diskNetwork ? qsTr(" (network share)") : "")));
        lines.push(qsTr("Read: %1").arg(mbps(r.diskReadMBps)));
        if (!r.diskNetwork)
            lines.push(qsTr("Busy: %1").arg(r.diskBusy >= 0 ? fmt(r.diskBusy, 0) + " %" : "n/a"));
        lines.push(qsTr("Average read time: %1").arg(r.diskReadMs >= 0 ? fmt(r.diskReadMs, 2) + " ms" : "n/a"));
        lines.push("");
        lines.push(qsTr("Near 0 while the input rate is high: the file is served from the OS file cache (RAM)."));
        return lines.join("\n");
    }

    function statusTip(r) {
        if (r.isMaster)
            return qsTr("This computer (the master's own playback).");
        if (!r.lastSeenMs)
            return qsTr("No report received.");
        const ago = Math.max(0, (Date.now() - r.lastSeenMs) / 1000);
        return qsTr("Last report %1 s ago.").arg(fmt(ago, 1));
    }

    function updateNodeTable() {
        const rows = CPlay.player.nodeTelemetry || [];
        // Rows are updated in place (set), not cleared: recreated delegates would close the
        // tooltip being read on every report.
        while (nodeModel.count > rows.length)
            nodeModel.remove(nodeModel.count - 1);
        for (let i = 0; i < rows.length; ++i) {
            const r = rows[i];
            const entry = {
                "rowName": r.name,
                "rowOnline": r.online,
                "rowFps": r.online ? fmt(r.fps, 1) : "-",
                "rowVoDrops": r.online ? String(r.voDrops) : "-",
                "rowDecDrops": r.online ? String(r.decoderDrops) : "-",
                "rowOffset": r.online ? fmt(r.syncOffsetMs, 1) + " ms" : "-",
                "rowGpu": gpuRenderCell(r),
                "rowGpuDec": gpuDecodeCell(r),
                "rowInput": inputCell(r),
                "rowDisk": diskCell(r),
                "rowDiskBusy": (r.online && r.diskBusy !== undefined) ? r.diskBusy : -1,
                "tipInput": r.online ? inputTip(r) : "",
                "tipDisk": diskTip(r),
                "rowDecoder": r.online ? decoderCell(r) : "-",
                "rowLayers": r.online ? String(r.layerCount) : "-",
                "rowLatency": (r.online && r.latencyMs >= 0) ? fmt(r.latencyMs, 2) + " ms" : "n/a",
                "tipName": r.address ? qsTr("Address: %1").arg(r.address) : "",
                "tipFps": r.online ? fpsTip(r) : "",
                "tipVoDrops": r.online ? voDropsTip(r) : "",
                "tipDecDrops": r.online ? decDropsTip(r) : "",
                "tipDecoder": r.online ? decoderTip(r) : "",
                "tipLayers": r.online ? layersTip(r) : "",
                "tipGpu": gpuTip(r),
                "tipStatus": statusTip(r)
            };
            if (i < nodeModel.count)
                nodeModel.set(i, entry);
            else
                nodeModel.append(entry);
        }
    }

    // --- display and sync check -------------------------------------------------------

    function severityColor(s) {
        switch (s) {
        case "error": return "crimson";
        case "warn": return "orange";
        case "ok": return "lime";
        default: return Kirigami.Theme.disabledTextColor;
        }
    }

    function severityText(s) {
        switch (s) {
        case "error": return qsTr("problem");
        case "warn": return qsTr("check");
        case "ok": return qsTr("ok");
        default: return "-";
        }
    }

    function displaySyncSummary() {
        const errors = displaySync.errors || 0;
        const warnings = displaySync.warnings || 0;
        const nodes = displaySync.nodes || 0;
        if (nodes === 0)
            return qsTr("Waiting for node reports.");
        if (errors === 0 && warnings === 0)
            return qsTr("%1 nodes: same refresh rate, no frame lock problems found.").arg(nodes);
        const parts = [];
        if (errors > 0)
            parts.push(qsTr("%1 problem(s)").arg(errors));
        if (warnings > 0)
            parts.push(qsTr("%1 to check").arg(warnings));
        return parts.join(", ") + ".";
    }

    function updateDisplaySyncTable() {
        displaySync = CPlay.player.nodeDisplaySync || {};
        const rows = displaySync.rows || [];
        // Updated in place, like the node table, so an open tooltip stays.
        while (displaySyncModel.count > rows.length)
            displaySyncModel.remove(displaySyncModel.count - 1);
        for (let i = 0; i < rows.length; ++i) {
            const r = rows[i];
            const issues = (r.issues || []).map(x => "• " + x.text);
            const entry = {
                "rowName": r.name,
                "rowOnline": r.online,
                "rowGpu": r.online ? (r.gpu || "-") : "-",
                "rowDriver": r.online ? (r.driver || "-") : "-",
                "rowDisplays": r.online ? (r.displays || "-") : "-",
                "rowSwap": r.online ? (r.swap || "-") : "-",
                "rowFrame": r.online ? (r.frame || "-") : "-",
                "rowBoard": r.online ? (r.syncBoard || "-") : "-",
                "rowSeverity": r.online ? r.severity : "info",
                "tipDetails": [r.tip || "", issues.join("\n")].filter(s => s.length > 0).join("\n\n")
            };
            if (i < displaySyncModel.count)
                displaySyncModel.set(i, entry);
            else
                displaySyncModel.append(entry);
        }
        const issues = (displaySync.issues || []).filter(x => x.severity === "error" || x.severity === "warn");
        while (displayIssueModel.count > issues.length)
            displayIssueModel.remove(displayIssueModel.count - 1);
        for (let j = 0; j < issues.length; ++j) {
            const entry = { "rowNode": issues[j].node, "rowText": issues[j].text, "rowSeverity": issues[j].severity };
            if (j < displayIssueModel.count)
                displayIssueModel.set(j, entry);
            else
                displayIssueModel.append(entry);
        }
    }

    // A table cell that shows its full details on hover.
    component TipLabel: Label {
        property string tip: ""
        HoverHandler { id: tipHover }
        ToolTip.visible: tip.length > 0 && tipHover.hovered
        ToolTip.text: tip
        ToolTip.delay: 300
    }

    Connections {
        target: CPlay.player.mpv
        function onPerformanceStatsChanged() {
            root.updateStatsTable();
        }
    }

    function updateStatsTable() {
        statsModel.clear();
        if (!CPlay.player.mpv)
            return;
        var stats = CPlay.player.mpv.performanceStats;
        if (!stats)
            return;
        // Show the drop counters first, then all perf-info entries in their original order.
        statsModel.append({ name: qsTr("VO dropped frames (since enabled)"), value: String(stats["vo-frame-drop-count"] ?? 0) });
        statsModel.append({ name: qsTr("Decoder dropped frames (since enabled)"), value: String(stats["decoder-frame-drop-count"] ?? 0) });
        for (let key in stats) {
            if (key === "vo-frame-drop-count" || key === "decoder-frame-drop-count")
                continue;
            statsModel.append({ name: key, value: String(stats[key]) });
        }
    }

    // The page scrolls vertically when its sections need more height than the window has;
    // while everything fits, the tables stretch to fill the window.
    ScrollView {
        id: pageScroll
        anchors.fill: parent
        anchors.margins: Kirigami.Units.largeSpacing
        contentWidth: availableWidth
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
        // Keep the content clear of the vertical scroll bar.
        rightPadding: ScrollBar.vertical.width + Kirigami.Units.smallSpacing

        ColumnLayout {
            width: pageScroll.availableWidth
            height: Math.max(implicitHeight, pageScroll.availableHeight)
            spacing: Kirigami.Units.smallSpacing

            Label {
                text: qsTr("General logging")
                font.pointSize: 14
                font.bold: true
            }
            CheckBox {
                id: generalLoggingCheck
                checked: LoggingSettings.generalLoggingEnabled
                text: qsTr("Enable general logging (application + MPV log messages)")
                onCheckedChanged: {
                    LoggingSettings.generalLoggingEnabled = checked;
                    LoggingSettings.save();
                    if (CPlay.player.mpv)
                        CPlay.player.mpv.loggingEnabled = checked;
                }
            }
            Label {
                text: qsTr("When enabled, all MPV log messages (debug level) and application debug output are reported to the console and appended to each computer's local data/log/cplay_general.log, on the master and all nodes. When disabled, only errors are reported unless command-line logging is enabled.")
                font.italic: true
                opacity: 0.7
                wrapMode: Text.WordWrap
                Layout.fillWidth: true
            }

            Label {
                text: qsTr("Performance metrics")
                font.pointSize: 14
                font.bold: true
                Layout.topMargin: Kirigami.Units.largeSpacing
            }
            CheckBox {
                id: perfMetricsCheck
                checked: LoggingSettings.performanceMetricsEnabled
                text: qsTr("Enable MPV performance statistics (perf-info + frame drop counters)")
                onCheckedChanged: {
                    LoggingSettings.performanceMetricsEnabled = checked;
                    LoggingSettings.save();
                    if (CPlay.player.mpv)
                        CPlay.player.mpv.performanceMetricsEnabled = checked;
                }
            }

            Label {
                visible: perfMetricsCheck.checked
                text: qsTr("Statistics (updated every second while enabled)")
                font.pointSize: 14
                font.bold: true
                Layout.topMargin: Kirigami.Units.largeSpacing
            }
            Label {
                visible: perfMetricsCheck.checked
                text: qsTr("perf-info values are rates measured by MPV since the previous update. Drop counters show frames dropped since metrics were enabled.")
                font.italic: true
                opacity: 0.7
                wrapMode: Text.WordWrap
                Layout.fillWidth: true
            }

            ListView {
                id: statsTable
                visible: perfMetricsCheck.checked
                clip: true
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumHeight: Math.min(contentHeight, 120)
                Layout.preferredHeight: Math.min(contentHeight, 300)

                model: statsModel

                header: RowLayout {
                    width: statsTable.width
                    spacing: Kirigami.Units.smallSpacing

                    Label {
                        text: qsTr("Metric")
                        font.bold: true
                        Layout.fillWidth: true
                    }
                    Label {
                        text: qsTr("Value")
                        font.bold: true
                        Layout.preferredWidth: 140
                    }
                }

                delegate: RowLayout {
                    id: valueRow
                    required property var model
                    width: statsTable.width
                    spacing: Kirigami.Units.smallSpacing

                    Label {
                        text: valueRow.model.name
                        elide: Text.ElideRight
                        Layout.fillWidth: true
                    }
                    Label {
                        text: valueRow.model.value
                        horizontalAlignment: Text.AlignLeft
                        Layout.preferredWidth: 140
                    }
                }

                ScrollBar.vertical: ScrollBar {}
            }

            Label {
                text: qsTr("Sync test pattern")
                font.pointSize: 14
                font.bold: true
                Layout.topMargin: Kirigami.Units.largeSpacing
            }
            ComboBox {
                id: syncTestCombo
                model: [qsTr("Off"), qsTr("Pattern only"), qsTr("Pattern over the content")]
                currentIndex: CPlay.player.nodeSyncTestMode
                onActivated: CPlay.player.nodeSyncTestMode = currentIndex
                Layout.preferredWidth: Kirigami.Units.gridUnit * 14
            }
            Label {
                text: qsTr("The nodes draw a dome test pattern from the master's frame number, without decoding any video: frame numbers on both sides of every seam, sweeping lines and a rising ring that move one step per frame, a frame ladder, odd-frame patches and a white flash every 600 frames. The centre of each projector shows the node id, the eye, and the late frames on that node (frames that missed a display refresh; also in the node log). If the pattern runs smoothly while a video stutters, look at decoding and video timing; if the pattern also stutters, look at the display refresh, framelock, swap lock or desktop composition. Not saved: off after a restart.")
                font.italic: true
                opacity: 0.7
                wrapMode: Text.WordWrap
                Layout.fillWidth: true
            }

            RowLayout {
                Layout.fillWidth: true
                Layout.topMargin: Kirigami.Units.largeSpacing

                Label {
                    text: qsTr("Node telemetry")
                    font.pointSize: 14
                    font.bold: true
                }
                Item {
                    Layout.fillWidth: true
                }
                Button {
                    icon.name: "network-workgroup"
                    text: qsTr("Node Configuration...")
                    onClicked: WindowHelpers.showWindow(root.hostWindow.nodeSettings)
                    ToolTip.visible: hovered
                    ToolTip.text: qsTr("Edit data/nodes.json: which IP address is which node id.")
                }
            }
            CheckBox {
                id: nodeTelemetryCheck
                checked: LoggingSettings.nodeTelemetryEnabled
                text: qsTr("Enable per-node telemetry (FPS, dropped frames, sync offset, GPU render/decode load, decoder state, latency)")
                onCheckedChanged: {
                    if (checked !== LoggingSettings.nodeTelemetryEnabled) {
                        LoggingSettings.nodeTelemetryEnabled = checked;
                        LoggingSettings.save();
                    }
                    CPlay.player.setNodeTelemetryEnabled(checked);
                    if (checked) {
                        root.updateNodeTable();
                        root.updateDisplaySyncTable();
                        root.updateMeasurementTable();
                    }
                }
            }
            Label {
                visible: nodeTelemetryCheck.checked
                text: qsTr("Nodes report once per second over the cluster data-transfer channel. Latency is the sync round-trip time measured by the master. GPU load is only available on Windows nodes. A node is marked offline when no report arrives for 3 seconds.")
                font.italic: true
                opacity: 0.7
                wrapMode: Text.WordWrap
                Layout.fillWidth: true
            }

            ListView {
                id: nodeTable
                visible: nodeTelemetryCheck.checked
                clip: true
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumHeight: 120
                Layout.preferredHeight: Math.max(120, Math.min(contentHeight, 320))

                model: nodeModel

                header: RowLayout {
                    width: nodeTable.width
                    spacing: Kirigami.Units.smallSpacing

                    Label { text: qsTr("Node"); font.bold: true; Layout.fillWidth: true }
                    Label { text: qsTr("FPS"); font.bold: true; Layout.preferredWidth: 52 }
                    Label { text: qsTr("VO drops"); font.bold: true; Layout.preferredWidth: 70 }
                    Label { text: qsTr("Dec drops"); font.bold: true; Layout.preferredWidth: 70 }
                    Label { text: qsTr("Sync offset"); font.bold: true; Layout.preferredWidth: 82 }
                    Label { text: qsTr("GPU"); font.bold: true; Layout.preferredWidth: 46 }
                    Label { text: qsTr("Decode"); font.bold: true; Layout.preferredWidth: 52 }
                    Label { text: qsTr("Input"); font.bold: true; Layout.preferredWidth: 76 }
                    Label { text: qsTr("Disk"); font.bold: true; Layout.preferredWidth: 76 }
                    Label { text: qsTr("Decoder"); font.bold: true; Layout.preferredWidth: 170 }
                    Label { text: qsTr("Layers"); font.bold: true; Layout.preferredWidth: 48 }
                    Label { text: qsTr("Latency"); font.bold: true; Layout.preferredWidth: 76 }
                    Label { text: qsTr("Status"); font.bold: true; Layout.preferredWidth: 60 }
                }

                delegate: RowLayout {
                    id: nodeRow
                    required property var model
                    width: nodeTable.width
                    spacing: Kirigami.Units.smallSpacing

                    TipLabel { text: nodeRow.model.rowName; tip: nodeRow.model.tipName; elide: Text.ElideRight; Layout.fillWidth: true }
                    TipLabel {
                        text: nodeRow.model.rowFps
                        tip: nodeRow.model.tipFps
                        Layout.preferredWidth: 52
                        color: nodeRow.model.rowOnline && Number(nodeRow.model.rowFps) < 24 ? "orange" : Kirigami.Theme.textColor
                    }
                    TipLabel {
                        text: nodeRow.model.rowVoDrops
                        tip: nodeRow.model.tipVoDrops
                        Layout.preferredWidth: 70
                        color: nodeRow.model.rowOnline && Number(nodeRow.model.rowVoDrops) > 0 ? "orange" : Kirigami.Theme.textColor
                    }
                    TipLabel {
                        text: nodeRow.model.rowDecDrops
                        tip: nodeRow.model.tipDecDrops
                        Layout.preferredWidth: 70
                        color: nodeRow.model.rowOnline && Number(nodeRow.model.rowDecDrops) > 0 ? "orange" : Kirigami.Theme.textColor
                    }
                    TipLabel {
                        text: nodeRow.model.rowOffset
                        tip: nodeRow.model.rowOnline ? qsTr("Distance between this node's playback position and the master's.\nRed above 100 ms. Not measured for live streams.") : ""
                        Layout.preferredWidth: 82
                        color: nodeRow.model.rowOnline && parseFloat(nodeRow.model.rowOffset) > 100 ? "crimson" : Kirigami.Theme.textColor
                    }
                    TipLabel {
                        text: nodeRow.model.rowGpu
                        tip: qsTr("Render load (busiest 3D engine).") + "\n" + nodeRow.model.tipGpu
                        Layout.preferredWidth: 46
                    }
                    TipLabel {
                        text: nodeRow.model.rowGpuDec
                        tip: qsTr("Hardware video decode load (busiest VideoDecode engine, e.g. NVDEC).") + "\n" + nodeRow.model.tipGpu
                        Layout.preferredWidth: 52
                    }
                    TipLabel { text: nodeRow.model.rowInput; tip: nodeRow.model.tipInput; Layout.preferredWidth: 76 }
                    TipLabel {
                        text: nodeRow.model.rowDisk
                        tip: nodeRow.model.tipDisk
                        Layout.preferredWidth: 76
                        // Orange when the disk is busy nearly all the time: it may not keep up.
                        color: nodeRow.model.rowDiskBusy >= 90 ? "orange" : Kirigami.Theme.textColor
                    }
                    TipLabel { text: nodeRow.model.rowDecoder; tip: nodeRow.model.tipDecoder; elide: Text.ElideRight; Layout.preferredWidth: 170 }
                    TipLabel { text: nodeRow.model.rowLayers; tip: nodeRow.model.tipLayers; Layout.preferredWidth: 48 }
                    TipLabel {
                        text: nodeRow.model.rowLatency
                        tip: qsTr("Sync round-trip time between the master and this node, measured by the master.")
                        Layout.preferredWidth: 76
                    }
                    TipLabel {
                        text: nodeRow.model.rowOnline ? qsTr("online") : qsTr("offline")
                        tip: nodeRow.model.tipStatus
                        Layout.preferredWidth: 60
                        color: nodeRow.model.rowOnline ? "lime" : "crimson"
                    }
                }

                ScrollBar.vertical: ScrollBar {}
            }

            RowLayout {
                visible: nodeTelemetryCheck.checked
                Layout.fillWidth: true
                Layout.topMargin: Kirigami.Units.largeSpacing
                spacing: Kirigami.Units.largeSpacing

                Label {
                    text: qsTr("Display and sync")
                    font.pointSize: 12
                    font.bold: true
                }
                Label {
                    text: root.displaySyncSummary()
                    color: (root.displaySync.errors || 0) > 0 ? "crimson"
                         : (root.displaySync.warnings || 0) > 0 ? "orange"
                         : Kirigami.Theme.textColor
                    elide: Text.ElideRight
                    Layout.fillWidth: true
                }
            }
            Label {
                visible: nodeTelemetryCheck.checked
                text: qsTr("Per computer: the GPU and driver, the displays the C-Play windows are on (signal resolution and exact refresh rate), the NVIDIA swap group and swap barrier, the frame lock counter, and the sync board (NVIDIA Quadro Sync or AMD GL-Sync/S400). Red: refresh rates that differ, a node out of frame lock or without sync signal, a swap barrier that is not bound, or frames shown out of step. Hover a row for details. Problems are also written to the log.")
                font.italic: true
                opacity: 0.7
                wrapMode: Text.WordWrap
                Layout.fillWidth: true
            }

            ListView {
                id: displaySyncTable
                visible: nodeTelemetryCheck.checked && displaySyncModel.count > 0
                clip: true
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(contentHeight, 200)
                Layout.minimumHeight: Math.min(contentHeight, 60)

                model: displaySyncModel

                header: RowLayout {
                    width: displaySyncTable.width
                    spacing: Kirigami.Units.smallSpacing

                    Label { text: qsTr("Computer"); font.bold: true; Layout.preferredWidth: 150 }
                    Label { text: qsTr("GPU"); font.bold: true; Layout.fillWidth: true; Layout.preferredWidth: 2 }
                    Label { text: qsTr("Driver"); font.bold: true; Layout.preferredWidth: 150 }
                    Label { text: qsTr("Displays"); font.bold: true; Layout.fillWidth: true; Layout.preferredWidth: 3 }
                    Label { text: qsTr("Swap lock"); font.bold: true; Layout.preferredWidth: 120 }
                    Label { text: qsTr("Frame"); font.bold: true; Layout.preferredWidth: 70 }
                    Label { text: qsTr("Sync board"); font.bold: true; Layout.fillWidth: true; Layout.preferredWidth: 2 }
                    Label { text: qsTr("Status"); font.bold: true; Layout.preferredWidth: 60 }
                }

                delegate: RowLayout {
                    id: failureRow
                    required property var model
                    width: displaySyncTable.width
                    spacing: Kirigami.Units.smallSpacing

                    TipLabel { text: failureRow.model.rowName; tip: failureRow.model.tipDetails; elide: Text.ElideRight; Layout.preferredWidth: 150 }
                    TipLabel { text: failureRow.model.rowGpu; tip: failureRow.model.tipDetails; elide: Text.ElideRight; Layout.fillWidth: true; Layout.preferredWidth: 2 }
                    TipLabel { text: failureRow.model.rowDriver; tip: failureRow.model.tipDetails; elide: Text.ElideRight; Layout.preferredWidth: 150 }
                    TipLabel { text: failureRow.model.rowDisplays; tip: failureRow.model.tipDetails; elide: Text.ElideRight; Layout.fillWidth: true; Layout.preferredWidth: 3 }
                    TipLabel { text: failureRow.model.rowSwap; tip: failureRow.model.tipDetails; elide: Text.ElideRight; Layout.preferredWidth: 120 }
                    TipLabel {
                        text: failureRow.model.rowFrame
                        tip: qsTr("Frame lock counter (NVIDIA swap group). Nodes held by the swap barrier show the same master frame at the same count.")
                        Layout.preferredWidth: 70
                    }
                    TipLabel { text: failureRow.model.rowBoard; tip: failureRow.model.tipDetails; elide: Text.ElideRight; Layout.fillWidth: true; Layout.preferredWidth: 2 }
                    TipLabel {
                        text: failureRow.model.rowOnline ? root.severityText(failureRow.model.rowSeverity) : qsTr("offline")
                        tip: failureRow.model.tipDetails
                        color: failureRow.model.rowOnline ? root.severityColor(failureRow.model.rowSeverity) : "crimson"
                        Layout.preferredWidth: 60
                    }
                }

                ScrollBar.vertical: ScrollBar {}
            }

            ListView {
                id: displayIssueList
                visible: nodeTelemetryCheck.checked && displayIssueModel.count > 0
                clip: true
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(contentHeight, 120)

                model: displayIssueModel

                delegate: RowLayout {
                    id: detailRow
                    required property var model
                    width: displayIssueList.width
                    spacing: Kirigami.Units.smallSpacing

                    Label {
                        text: detailRow.model.rowNode
                        color: root.severityColor(detailRow.model.rowSeverity)
                        elide: Text.ElideRight
                        Layout.preferredWidth: 150
                    }
                    Label {
                        text: detailRow.model.rowText
                        color: root.severityColor(detailRow.model.rowSeverity)
                        wrapMode: Text.WordWrap
                        Layout.fillWidth: true
                    }
                }

                ScrollBar.vertical: ScrollBar {}
            }

            RowLayout {
                visible: nodeTelemetryCheck.checked
                Layout.fillWidth: true
                Layout.topMargin: Kirigami.Units.largeSpacing
                spacing: Kirigami.Units.largeSpacing

                Label {
                    text: qsTr("Measurement over time")
                    font.pointSize: 12
                    font.bold: true
                }
                Label {
                    text: root.measurementStatusText()
                    color: root.measurementRunning ? "crimson" : Kirigami.Theme.textColor
                    opacity: root.measurementRunning ? 1.0 : 0.7
                }
                Item {
                    Layout.fillWidth: true
                }
                CheckBox {
                    text: qsTr("Start/stop with playback")
                    checked: CPlay.player.nodeMeasurementFollowsPlayback
                    onToggled: CPlay.player.nodeMeasurementFollowsPlayback = checked
                    ToolTip.visible: hovered
                    ToolTip.text: qsTr("Play starts a new measurement; pause, stop/rewind or the end of the file stops it.")
                }
                Button {
                    icon.name: root.measurementRunning ? "media-playback-stop" : "media-record"
                    text: root.measurementRunning ? qsTr("Stop") : qsTr("Start")
                    onClicked: {
                        exportResultLabel.text = "";
                        if (root.measurementRunning)
                            CPlay.player.stopNodeMeasurement();
                        else
                            CPlay.player.startNodeMeasurement();
                    }
                    ToolTip.visible: hovered
                    ToolTip.text: root.measurementRunning ? qsTr("Stop recording and keep the results.")
                                                          : qsTr("Start a new measurement (clears the previous results).")
                }
                Button {
                    icon.name: "document-export"
                    text: qsTr("Export CSV")
                    enabled: (root.measurement.sampleCount || 0) > 0
                    onClicked: {
                        const path = CPlay.player.exportNodeMeasurementCsv();
                        exportResultLabel.isError = path === "";
                        exportResultLabel.text = path !== "" ? qsTr("Saved %1").arg(path) : CPlay.player.nodeMeasurementError();
                    }
                    ToolTip.visible: hovered
                    ToolTip.text: qsTr("Write every recorded report (one row per node and report) to data/log/node_measurement_<date>_<time>.csv.")
                }
            }
            Label {
                visible: nodeTelemetryCheck.checked
                text: qsTr("Averages and peaks of the reports above, per node, from Start to Stop. FPS shows average / lowest while a video was playing; drops are totals; sync offset is the largest seen.")
                font.italic: true
                opacity: 0.7
                wrapMode: Text.WordWrap
                Layout.fillWidth: true
            }
            Label {
                id: exportResultLabel
                property bool isError: false
                visible: nodeTelemetryCheck.checked && text.length > 0
                color: isError ? "crimson" : Kirigami.Theme.textColor
                elide: Text.ElideMiddle
                Layout.fillWidth: true
            }

            TabBar {
                id: measurementTabs
                visible: nodeTelemetryCheck.checked && root.measurementHasData
                Layout.fillWidth: true
                TabButton { text: qsTr("Summary"); width: implicitWidth }
                TabButton { text: qsTr("Timeline"); width: implicitWidth }
                onCurrentIndexChanged: {
                    if (currentIndex === 1)
                        root.refreshTimeline();
                }
            }

            StackLayout {
                visible: nodeTelemetryCheck.checked && root.measurementHasData
                currentIndex: measurementTabs.currentIndex
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumHeight: measurementTabs.currentIndex === 1 ? 300 : 100
                Layout.preferredHeight: measurementTabs.currentIndex === 1
                                        ? 420 : Math.max(100, Math.min(measurementTable.contentHeight, 320))

            ListView {
                id: measurementTable
                clip: true

                model: measurementModel

                header: RowLayout {
                    width: measurementTable.width
                    spacing: Kirigami.Units.smallSpacing

                    Label { text: qsTr("Node"); font.bold: true; Layout.fillWidth: true }
                    Label { text: qsTr("Reports"); font.bold: true; Layout.preferredWidth: 60 }
                    Label { text: qsTr("FPS avg/min"); font.bold: true; Layout.preferredWidth: 90 }
                    Label { text: qsTr("GPU avg/peak"); font.bold: true; Layout.preferredWidth: 96 }
                    Label { text: qsTr("Decode avg/peak"); font.bold: true; Layout.preferredWidth: 110 }
                    Label { text: qsTr("VO drops"); font.bold: true; Layout.preferredWidth: 70 }
                    Label { text: qsTr("Dec drops"); font.bold: true; Layout.preferredWidth: 70 }
                    Label { text: qsTr("Max offset"); font.bold: true; Layout.preferredWidth: 80 }
                    Label { text: qsTr("Input avg/peak"); font.bold: true; Layout.preferredWidth: 120 }
                    Label { text: qsTr("Disk avg/peak"); font.bold: true; Layout.preferredWidth: 120 }
                    Label { text: qsTr("Decoder"); font.bold: true; Layout.preferredWidth: 170 }
                }

                delegate: RowLayout {
                    id: syncRow
                    required property var model
                    width: measurementTable.width
                    spacing: Kirigami.Units.smallSpacing

                    TipLabel { text: syncRow.model.rowName; tip: syncRow.model.tipName; elide: Text.ElideRight; Layout.fillWidth: true }
                    TipLabel { text: syncRow.model.rowSamples; tip: syncRow.model.tipName; Layout.preferredWidth: 60 }
                    TipLabel { text: syncRow.model.rowFps; tip: syncRow.model.tipFps; Layout.preferredWidth: 90 }
                    TipLabel { text: syncRow.model.rowGpu; tip: syncRow.model.tipGpu; Layout.preferredWidth: 96 }
                    TipLabel { text: syncRow.model.rowGpuDec; tip: syncRow.model.tipGpuDec; Layout.preferredWidth: 110 }
                    TipLabel {
                        text: syncRow.model.rowVoDrops
                        tip: qsTr("Frames dropped because they were late for display, total over the measurement.")
                        Layout.preferredWidth: 70
                        color: Number(syncRow.model.rowVoDrops) > 0 ? "orange" : Kirigami.Theme.textColor
                    }
                    TipLabel {
                        text: syncRow.model.rowDecDrops
                        tip: qsTr("Frames the decoder skipped to keep up, total over the measurement.")
                        Layout.preferredWidth: 70
                        color: Number(syncRow.model.rowDecDrops) > 0 ? "orange" : Kirigami.Theme.textColor
                    }
                    TipLabel {
                        text: syncRow.model.rowOffset
                        tip: qsTr("Largest distance between this node's playback position and the master's.")
                        Layout.preferredWidth: 80
                        color: parseFloat(syncRow.model.rowOffset) > 100 ? "crimson" : Kirigami.Theme.textColor
                    }
                    TipLabel { text: syncRow.model.rowInput; tip: syncRow.model.tipInput; Layout.preferredWidth: 120 }
                    TipLabel { text: syncRow.model.rowDisk; tip: syncRow.model.tipDisk; Layout.preferredWidth: 120 }
                    TipLabel { text: syncRow.model.rowDecoder; tip: syncRow.model.tipDecoder; elide: Text.ElideRight; Layout.preferredWidth: 170 }
                }

                ScrollBar.vertical: ScrollBar {}
            }

            // Timeline: GPU render and decode load per node over the measurement, as two
            // stacked charts sharing the time axis and the crosshair.
            ColumnLayout {
                id: timelinePane
                spacing: Kirigami.Units.smallSpacing

                Flow {
                    Layout.fillWidth: true
                    Layout.leftMargin: 40
                    spacing: Kirigami.Units.largeSpacing

                    Repeater {
                        model: root.timelineLegend
                        delegate: Row {
                            id: legendRow
                            required property var modelData
                            spacing: Kirigami.Units.smallSpacing
                            Rectangle {
                                anchors.verticalCenter: parent.verticalCenter
                                width: 16
                                height: legendRow.modelData.other ? 1 : 2
                                color: legendRow.modelData.color
                            }
                            Label { text: legendRow.modelData.name }
                        }
                    }
                }

                GpuTimelineChart {
                    id: renderChart
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    title: qsTr("Render load (busiest 3D engine)")
                    metric: "render"
                    timeline: root.timeline
                    seriesStyles: root.timelineStyles
                    directLabels: root.timelineDirectLabels
                    crosshairT: root.timelineCrosshair
                    onHoverMoved: t => root.timelineCrosshair = t
                }
                GpuTimelineChart {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    title: qsTr("Video decode load (busiest VideoDecode engine)")
                    metric: "decode"
                    timeline: root.timeline
                    seriesStyles: root.timelineStyles
                    directLabels: root.timelineDirectLabels
                    crosshairT: root.timelineCrosshair
                    onHoverMoved: t => root.timelineCrosshair = t
                }
                Label {
                    text: qsTr("Each point is the average of the reports in its time slot; the Summary tab holds the peaks. GPU load is only available on Windows.")
                    font.italic: true
                    opacity: 0.7
                    wrapMode: Text.WordWrap
                    Layout.fillWidth: true
                }
            }
            }

            Label {
                text: qsTr("Node load failures")
                font.pointSize: 14
                font.bold: true
                Layout.topMargin: Kirigami.Units.largeSpacing
                visible: CPlay.player.nodeLoadFailures.length > 0
            }
            Label {
                visible: CPlay.player.nodeLoadFailures.length > 0
                text: qsTr("Files that a cluster node could not open or decode. Reported automatically (independent of the telemetry toggle); entries disappear when the node loads the file successfully, goes offline, or stays silent for 30 seconds.")
                font.italic: true
                opacity: 0.7
                wrapMode: Text.WordWrap
                Layout.fillWidth: true
            }

            ListView {
                id: loadFailuresTable
                visible: CPlay.player.nodeLoadFailures.length > 0
                clip: true
                Layout.fillWidth: true
                Layout.minimumHeight: 80
                Layout.preferredHeight: Math.max(80, Math.min(contentHeight, 240))
                model: loadFailuresModel

                header: RowLayout {
                    width: loadFailuresTable.width
                    spacing: Kirigami.Units.smallSpacing

                    Label { text: qsTr("Node"); font.bold: true; Layout.preferredWidth: 140 }
                    Label { text: qsTr("File / source"); font.bold: true; Layout.fillWidth: true }
                    Label { text: qsTr("Layer"); font.bold: true; Layout.preferredWidth: 160 }
                    Label { text: qsTr("Error"); font.bold: true; Layout.preferredWidth: 220 }
                }

                delegate: RowLayout {
                    id: statsRow
                    required property var model
                    width: loadFailuresTable.width
                    spacing: Kirigami.Units.smallSpacing

                    Label { text: statsRow.model.rowName; elide: Text.ElideRight; Layout.preferredWidth: 140 }
                    Label { text: statsRow.model.rowPath; elide: Text.ElideMiddle; Layout.fillWidth: true }
                    Label { text: statsRow.model.rowLayer; elide: Text.ElideRight; Layout.preferredWidth: 160 }
                    Label { text: statsRow.model.rowError; elide: Text.ElideRight; Layout.preferredWidth: 220; color: "crimson" }
                }

                ScrollBar.vertical: ScrollBar {}
            }

            Item { Layout.fillHeight: true; visible: !perfMetricsCheck.checked && !nodeTelemetryCheck.checked }
        }
    }
}
