---
title: System integration
sidebar_position: 8
---

# System integration

C-Play can integrate with external applications and services for launching, routing live media, and controlling local Windows workflows.

Below are guides for the current integration workflows:

 - [OBS Studio + NDI -> C-Play](/system-integration/obs-ndi) - Use OBS as a live-input bridge and send browser, VDO.Ninja, camera, or mixed program output into C-Play through NDI.
 - [C-Play -> NDI output](/system-integration/ndi-output) - Publish the player output — main video, or the 3D view when a 3D master view mode is active — or individual presentation layers as NDI sources so other applications (e.g. OBS Studio) can receive C-Play content over the network. New in 2.4.0.
 - [Launch apps and control things with C-Play](/system-integration/rest-troll-obs) - Trigger HTTP and WebSocket commands, launch OBS through C-Troll, and control OBS through obs-websocket.
 - [VDO.Ninja -> C-Play](/system-integration/vdo-ninja) - Bring remote VDO.Ninja guests into C-Play directly as a WebRTC layer (new in 2.4) by pulling VDO.Ninja's hosted WHEP endpoint, through an OBS/NDI bridge, or via your own MediaMTX server — or manage a whole room of remote callers with **VDO.Ninja Arena Rooms** (new in 2.4), adding all their camera and screen streams as layers in one go.
 - [MediaMTX streams](/system-integration/mediamtx) - Browse a MediaMTX server and add RTSP or SRT Stream layers, or WebRTC layers when supported.
 - [C-Lux lights](/system-integration/clux) - Control a C-Lux light server from C-Play: scenes, patterns, blackout and work light in live or preview mode, with a dome preview, an optional 3D view overlay, NDI capture of C-Play's own output, and scene actions attached to slides. New in 2.4.0.
 - [Custom web app as a presentation](/system-integration/web-presentation) - Show a browser app, such as a three.js fulldome scene, as a slide in a Web layer. The app steps through its own content with C-Play's slide keys, hands over to the next slide at the end, and stays in step on every node through the `window.cplay` API. New in 2.4.1.
 - [C-Play "on-top" of other apps](/system-integration/on-top) - Keep C-Play above local applications, reveal apps behind it with opacity, or bring local GPU output in through Spout.