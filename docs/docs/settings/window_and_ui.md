---
title: Window & UI
sidebar_position: 11
---

# Window and UI settings  (C-Play v2.2 and newer)

![User Interface](/assets/ui/settings/user_interface.png)

These settings control the appearance, layout, and behavior of the C-Play user interface.

### On-screen display (OSD)

* **OSD font size** — Font size in points for on-screen information overlays such as chapter skip messages (0–100, default 25).
* **Show OSD on skip chapters** — When enabled (default), a brief message is shown on screen when skipping between chapters.

### Header and footer visibility

* **Show top bar / header** — Toggle visibility of the top header bar containing playback controls and menus (default on).
* **Show bottom bar / footer** — Toggle visibility of the bottom footer bar containing the timeline and media info (default on).

### Full screen at startup

* **Start C-Play in full screen mode at startup** — Launch the main window directly in full-screen mode, hiding the header, footer and menu bar until you toggle it back off with *Toggle Full Screen* (Ctrl+Shift+F) (default off).

### Idle mode

When idle mode is enabled, the UI automatically hides after a period of inactivity, giving a clean full-screen view of the content.

* **Enable idle mode** — Turn idle auto-hide on or off (default off).
* **Idle time** — Seconds of inactivity before the UI hides (1–3600, default 60).

### Master view

These settings decide which master view mode C-Play starts in. The current mode can be changed at any time during playback from the view-mode menu in the header taskbar (or **Views → Master view** in the menu bar); see [Views](/playback/views) for what each mode renders.

* **Master view at startup** — The master view mode C-Play starts in (default *3D view with perspective camera*):
    * *Only the main video* — The flat playback view.
    * *3D view with perspective camera* — All layers rendered in the interactive 3D scene.
    * *3D view with fisheye camera* — The scene rendered through a virtual 180° equidistant fisheye lens centered on the zenith, projecting dome/sphere/plane content onto a flat circular fulldome image. See [Views](/playback/views#fisheye-180-projection-fulldome).
    * *3D view mapped on a sphere* — All content mapped on the outside of a sphere that you rotate with the mouse. See [Views](/playback/views#sphere-view).
* **3D view FOV** — The FOV (field of view) of the 3D view, minimum 30 and maximum 150 degrees. Default 90 degrees. Only applies to the perspective camera mode; it is disabled while the fisheye or sphere view is selected as *Master view at startup*.
* **NDI output resolution for 3D view** — Moved to the [Streaming settings](/settings/streaming#ndi) in C-Play v2.4.
* **3D view camera position** — Starting X/Y/Z position of the 3D view camera (default 0/0/0). Loaded when C-Play starts; orbiting and zooming then move the camera freely until restart.
* **3D view camera rotation** — Starting X/Y/Z rotation of the 3D view camera in degrees (default 0/0/0). Loaded together with the position at startup.
* **Get current position & rotation** — Button that captures the live 3D view camera pose and saves it as the new startup position/rotation, so you can fix the camera where you have framed it. Double-clicking in the 3D view also restores this saved pose.
* **Hide master-only layers in 3D view** — Layers marked to exist on the master only (i.e. not synced to the nodes) are hidden from the 3D visualization when enabled (default on).
* **Hide dome overflow in 3D view** — Mask content that falls outside the dome projection area (default off).
* **Dome overflow opacity** — Opacity of the dome overflow mask, from 0% (transparent) to 100% (fully opaque). Default 70%.

### Node window behavior

Windowed node windows use an opaque framebuffer in the default complete-window mode, so layer fades cannot reveal the desktop. Content-based mode enables framebuffer transparency, allowing transparent areas — for example the corners outside the warp mesh — to show the desktop. Fullscreen node windows are excluded from framebuffer transparency: they run in an exclusive video mode where per-pixel transparency is unavailable.

A windowed node window that exactly covers its monitor, the usual borderless projector setup, never takes the keyboard focus. Graphics drivers stop compositing such a window while it has the focus, which hides both the transparency and the opacity fades. C-Play creates these windows without focus and makes them non-activatable: clicking them does not activate them, and they are not shown in the taskbar or Alt+Tab. Nodes with `swaplock` enabled in the cluster configuration keep the normal focus behaviour, because NVIDIA swap groups depend on the driver showing the window directly.

* **Node windows always on top at startup** — Keep node display windows above all other OS windows when the application starts (default off). Only available when at least one node window in the cluster configuration is windowed: if every node window is fullscreen, the option and the header/menu toggle are disabled, because a fullscreen window already owns its exclusive video mode where Z-ordering has no visible effect.
* **Window fade duration** — Duration in milliseconds for fade-in and fade-out animations on the node window (0–20000, default 2000). Shown in the UI as seconds.
* **Node window opacity mode** — How the [window opacity](/playback/views#opacity-and-fading) is applied to the node windows, chosen with a checkbox for *Content-based (alpha channel)*. Unchecked (*complete window*, default) fades everything uniformly, including rendered content; checked drives the alpha of the unrendered/background areas only, so they fade between opaque black and fully transparent while rendered content keeps its own per-pixel alpha (fullscreen node windows are not faded in this mode). Connected nodes save the master's choice locally. Restart them after changing the mode to recreate their windows with the correct framebuffer. Nodes that were offline must reconnect to receive and save the choice, then restart. Until restart, nodes keep their previous mode; opacity values and layer fades still update normally.
* **Hide node windows instead of fading their transparency** — Fades the node output to black with the [window opacity](/playback/views#opacity-and-fading), hides the node windows when it reaches 0 and shows them again, still black, as soon as it rises (default off). Use it where desktop transparency is unreliable: hiding a window works on every system and graphics driver. While checked it replaces the opacity mode, and changes apply immediately, without restarting nodes. Shown windows do not take the keyboard focus. Fullscreen node windows cannot be hidden; they fade to black and stay black. Opacity values set remotely, for example with `SetNodeWindowsOpacity`, work the same way: 0 hides the windows, values in between dim the output.

### Open file behavior

* **Show mapping mode on open file** — When opening non-`.cplayfile` files, prompt for the grid mapping mode to use (default on). In C-Play v2.4.1 and newer, a media file reopened from the recent list (*File → Open Recent* or the [movie view](/remote-control/web-views#loading-a-recent-playlist-or-media-file)) comes back with the stereo and grid mode it was last shown with, without the prompt. A recent file with no saved modes opens the prompt as before. For a video that is [tagged as 3D](/media/mapping#videos-tagged-as-3d), the prompt says so and has the matching stereo mode selected.
* **Show a notice when a file is loaded** — After a main video file is loaded with *Open File*, drag and drop or the playlist (double-click, next/previous, or a playlist item loaded remotely), a notice at the top of the master view confirms the load (default on). It warns when the media visibility is 0% (with a button to fade it up) and, when the file is synced to cluster nodes, shows how many nodes have loaded it and which nodes failed or did not answer. The notice is not shown in fullscreen.
* **Use native file/folder dialogs when available** — When opening file or folder dialog, the default is to use Windows native dialogs, but they can sometimes fail. C-Play handles this and launches the Qt/QML version if this happens. Clear this checkbox to always use the Qt/QML dialog.

### Master view hints and seek preview

These options are new in C-Play v2.4.1 and are all on by default.

* **Show navigation hints when a plane, dome or sphere video is loaded** — After a main video mapped on a plane, dome or sphere is loaded, a hint at the bottom of the master view shows how to look around in the 3D views and how to move or turn the video. It closes by itself after a few seconds, or with its close button. Not shown for pre-split files. See [Moving the main video in the 3D view](/playback/views#moving-the-main-video-in-the-3d-view).
* **Ctrl/Alt/Shift+drag moves the main video in the 3D master views** — A flat main video moves like a flat layer, with the operations chosen in the [Presentation settings](/settings/presentation); a dome or sphere video turns with the pointer. While the Layers panel is shown with a layer selected, the drag moves that layer instead.
* **Show a seek preview picture when hovering over the progress bar** — Shows a picture of the video at the time under the pointer, with the **Fade to here** button. See [Seek preview and Fade to here](/playback/control_media#seek-preview-and-fade-to-here-c-play-v241-and-newer).

### Theme and appearance

* **Color scheme** — Select the color theme for the application (e.g. *Breeze Dark*, *Breeze Light*, *Breeze High Contrast*). Loaded from the available color scheme files.
* **GUI style** — Select the Qt platform style (e.g. *Breeze*). Available styles depend on your system.
* **Use Breeze icon theme** — Use the Breeze icon set. Changing this requires an application restart.

### Floating window

The floating window is a frameless secondary window for displaying content in a picture-in-picture style. It can show either the main video layer or a custom layer source.

#### Content selection

* **Show main video layer** — When enabled (default), the floating window mirrors the main video. Disable to select a custom layer instead.
* **Show only main video in layer** — When showing the main video, display only the video without additional layer compositing (default on).
* **Custom layer type** — Choose a layer source type: *File*, *NDI*, *OMT*, *Spout*, *Stream*, or *Text*.
* **Custom layer path** — The file path, NDI sender name, OMT sender name, Spout sender, stream URL, or text content for the custom layer.
* **Volume** — Audio volume for the custom layer (0–100%, default 100).

#### Position and size

* **Screen** — Select which display monitor the floating window appears on, from detected screens.
* **Use screen parameters** — Position the window according to the selected screen's coordinates (default on).
* **Width** — Window width in pixels (32–8192, default 640).
* **Height** — Window height in pixels (32–8192, default 360).
* **Position X** — Horizontal position in pixels (-8192 to 8192, default 80).
* **Position Y** — Vertical position in pixels (-8192 to 8192, default 140).

#### Startup

* **Visible at startup** — Automatically show the floating window when C-Play launches (default off).

Click the *"Update"* button after changing floating window settings to apply them. The button turns orange while changes are pending and lime once saved.
