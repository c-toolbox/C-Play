---
title: Control/select media features
sidebar_position: 1
---

# Control/select media features

These are the runtime controls to use when a file has been loaded from either *"Open File"* or from the playlist.

Start by selecting an audio track in **Audio → Audio Track** in the menu bar. The same menu has mute, volume up/down, volume fades with their shortcuts, and *Check JACK server*. You can switch the audio track even when the video is loaded and playing *(though it is recommended to pause first, to preserve good sync between audio and image.)*

![Audio](/assets/ui/header_taskbar/audio.png)

*"Note: In the Audio Settings, you can enable loading all external audio tracks alongside the video file. Embedded tracks are always loaded."*

### Crossfade between playlist videos

1. While the current video plays, hover over or select the next playlist item. Click the **Prepare** icon beside the title to load that video paused and silent.
2. The **Prepare** picture-in-picture appears in the upper right of the master's main view. If the video has sections, choose one above the timeline to preview its first frame. Choose **No section** to return to the start of the playlist item.
3. The timeline spans the full video and shades the selected section. Drag the playhead or enter seconds or `hh:mm:ss.sss` in **Start at**. Moving outside the selected section picks the section at the new time, or **No section** in a gap. Playlist start and end limits still apply. The live video keeps playing. The preview and its controls stay off the program output.
4. Check the paused picture. With playback sync enabled, C-Play waits for the connected nodes to confirm the new start position before enabling **Fade**. Changing the section or start invalidates any previous Take for that cue, including one prepared in the movie web view.
5. Click **Fade** in the preview. Picture and sound blend over the playback fade duration. Transport controls now follow the incoming video, and the selected section's end action applies.

Use the cancel button to discard a preparation, or select another row and prepare it. If loading fails or times out after 30 seconds, the current video stays on air. Double-clicking a row still loads it directly.

For a specific audio track or paused arrival, use **Prepare** in the [movie view](../remote-control/web-views.md). Crossfades use two decoders simultaneously. Test the intended resolutions and audio output together before a show. With JACK, the two players are the clients `cplay-main` and `cplay-main-b`, see [the main video's two JACK clients](/setup/audio#the-main-videos-two-jack-clients). Use matching video layouts for a consistent projection. Separate overlays and subtitles switch when the new item goes live. Multi-video compositions (`*.cplaymulti`) use direct loading.

Install the same build on the master and all nodes. The playback sync data now includes the standby player and the fade progress.

### Video/image mapping

If the video or image is not correctly mapped, the correct media mapping most likely has not been set for that particular media.

First make sure to select what type of *stereoscopic mode* your content uses, and then specify which type of *grid* your content should be mapped onto.

These are the grid mappings for specific content:
1. *None* : For pre-split movies, meaning content is prepared in advance to look correct on every client. Every client normally has different video content, but still the same file names.
1. *Plane* : For regular flat media, to map it onto a plane in 3D space.
1. *Dome* : For fulldome/fisheye video/image content (1:1 aspect ratio).
1. *Sphere EQR* : 360 equi-rectangular content (2:1 aspect ratio).
1. *Sphere EAC* : 360 equi-angular cubemap (preferred by Google/YouTube).

The grid mapping button ![](/assets/icons/kstars_hgrid.svg) and stereoscopic mode button ![](/assets/icons/redeyes.svg) (2D) / ![](/assets/icons/visibility.svg) (3D) are shown in the header taskbar.

![Stereoscopic Mode Control](/assets/ui/header_taskbar/stereo_mode.png) &nbsp;&nbsp;&nbsp; ![Stereoscopic Mode Force 2D](/assets/ui/header_taskbar/stereo_mode_force_2d.png) &nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp; ![Grid Mode Control](/assets/ui/header_taskbar/grid_mode.png)

*Note: You can force 3D content to be displayed as 2D by selecting the setting below in the stereoscopic mode drop-down menu.*

### Seek preview and Fade to here (C-Play v2.4.1 and newer)

Hover over the progress bar in the footer to see a picture of the video at that time, with the time below it. The master makes the picture with ffmpeg from the keyframe at or before that time and keeps it for the next hover; the nodes are not involved. The timelines of the [movie view](/remote-control/web-views) show the same pictures. Turn the preview off with **Show a seek preview picture when hovering over the progress bar** in the [Window & UI settings](/settings/window_and_ui#master-view-hints-and-seek-preview).

![Seek preview with Fade to here](/assets/ui/seek_preview.png)

Click **Fade to here** in the preview to jump to that time without showing the jump:

1. The media fades to black, and the volume fades with it.
2. The master and all nodes seek to the new time. C-Play waits until each of them shows the new time, at most for the *longest seek wait*.
3. Playback continues, playing or paused as before, and the media fades up again.

The fade time, the longest seek wait and whether the volume fades too are set in the [Playback settings](/settings/playback#visibility-and-fading).

### Control what happens at "End of file" 

When your video/audio has finished playing, you can set what happens at the "end of file".
The different modes are:

1. ![](/assets/icons/media-playback-pause.svg) *EOF - Pause* : Pause when the media has reached its end.
1. ![](/assets/icons/go-next.svg) *EOF - Next* : Go to next file in the playlist automatically.
1. ![](/assets/icons/media-playlist-repeat.svg) *EOF - Loop* : Loop the media file (infinite).

![End of File Mode Control](/assets/ui/header_taskbar/end_of_file_mode.png) &nbsp;&nbsp;&nbsp; ![Stop instead of Pause](/assets/ui/header_taskbar/end_of_file_mode_stop.png)

*Note: As seen above, you can choose to replace all end-of-file "Pause" triggers with "Stop" instead. Then your video will stop and rewind to the start instead of pausing at the end. In the settings, you can also trigger a "media visibility fade down" when a Stop/Rewind occurs.*
