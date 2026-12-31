---
title: Sync settings
sidebar_position: 5
---

# Sync settings in the UI header

There are multiple settings that allow operations to be synced between each other, or between master and nodes. These are the ones available in the UI header.

### Sync volume and media visibility

For simplicity, you can choose to sync the fading of volume and visibility, so they are both faded down or up when one of them is triggered. You can see from the icon whether syncing is *Off* (left image below) or *On* (right image below).

![Sync Vol+Vis Fading OFF](/assets/ui/header_taskbar/sync_vol_image_off.png) &nbsp;&nbsp;&nbsp; ![Sync Vol+Vis Fading On](/assets/ui/header_taskbar/sync_vol_image_on.png)

*Note: When pressing "Play" in C-Play, media visibility fades up automatically. If syncing is on, the volume will do the same. In the settings, you can choose to fade down on Stop/Rewind, which then fades down media visibility and, if syncing is enabled, the volume as well.*

### Master to client(s) syncing

Leave this switch on for synchronized video playback. For timing adjustments, see the [8K preset and frame sync settings](/settings/playback#continuous-playback-on-8k-nodes).

*In C-Play v2.3 and newer*
![States](/assets/ui/header_taskbar/states.png)

*In C-Play v2.2*
![States](/assets/ui/header_taskbar/states.png)

*In C-Play v2.1 and below*

![Sync On](/assets/ui/header_taskbar/sync_on.png) &nbsp; ![Sync Off](/assets/ui/header_taskbar/sync_off.png)

The button at the far right of the header controls the overall sync between the master and the clients/nodes: ![](/assets/icons/network-connect-lime.svg) (sync on) or ![](/assets/icons/network-disconnect-crimson.svg) (sync off). Normally, this should always be *On*, but if you want to load, seek, and alter many settings at once, it can be useful to set *"Sync Off"* and then turn it back on when everything is ready.

With the default audio routing, audio playback is performed on the master, so if you wanted the media to keep playing on the nodes, while you load new media on the master, this will work with the video/image file, but not with the audio.

Media visibility and the node windows' **Always on Top** setting continue to sync while this switch is off. A node that is [restarted during the show](/setup/sgct#restarting-a-node-during-a-show) stays empty until sync is turned on again.
