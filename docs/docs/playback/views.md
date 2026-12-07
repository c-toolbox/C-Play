---
title: Views
sidebar_position: 6
---

# Views

C-Play provides several view-related features for controlling how content is displayed, both on the master application and on networked display nodes.

### Views menu

From C-Play v2.4, the **Views** menu in the menu bar gathers the view controls (previously under **Settings → States**):

![Views menu with the Master view submenu](/assets/ui/views_master_view.png)


* **Master view** — the four [master view](#-master-view) modes, also opened by the view-mode button in the header taskbar.
* **Node windows** — [opacity and fading](#opacity-and-fading), [always on top](#always-on-top), and (in builds with NDI) *Show the master NDI output on all nodes*, see [NDI output](/system-integration/ndi-output).
* **Presenter view (slides, notes)** and **Movie view (playlist, sections, cues)** — the web views served by the HTTP server, opened on a screen, in the default browser, or on other devices. Only in builds with the web views. See [Presenter view and movie view](/remote-control/web-views).

### ![](/assets/icons/map-globe.svg) Master view

The master view is what C-Play's main window displays — either just the main video, all layers rendered in an interactive 3D scene, all layers through a 180° fisheye lens, or all layers mapped on a sphere seen from outside. The layer-rendering modes are useful for previewing how content will look when projected onto domes or spheres.

The view-mode button in the header taskbar opens a menu with the four master view modes. Its icon reflects the current mode:

* **Show only the main video** — the standard flat playback view (crimson flat-map icon).
* **Show 3D view with perspective camera** — the interactive 3D scene described below (lime globe icon).
* **Show 3D view with fisheye camera** — a flat circular fulldome image, see [Fisheye 180° projection](#fisheye-180-projection-fulldome) below (light blue half-circle icon).
* **Show 3D view mapped on a sphere** — all content on the outside of a sphere that you rotate with the mouse, see [Sphere view](#sphere-view) below (orange circle icon).

![Master view menu](/assets/ui/header_taskbar/master_view_menu.png)

The same menu is available as **Views → Master view** in the menu bar, where the entry also shows an icon of the currently selected mode. Choosing a mode only changes the current session; which mode C-Play starts in is decided by the [Window & UI settings](/settings/window_and_ui). The [NDI output](/system-integration/ndi-output) follows this mode as well — while a 3D view is active it publishes the rendered scene instead of the main video.

The 3D view supports an interactive camera with orbit controls, letting you rotate around the scene to inspect your content from different angles.

#### Navigating the 3D view

By default, the camera starts at the centre of the rendered sphere/dome, looking straight forward. A saved startup camera position and rotation override this default. All navigation is done with the mouse directly in the 3D view:

| Input | Action |
|:---|:---|
| **Left- or right-click + drag** | *Orbit* the camera. Dragging right/left turns the view horizontally, dragging up/down tilts it vertically. |
| **Mouse wheel / touchpad scroll** | *Zoom* (dolly) along the view axis. Scrolling up moves the camera forward into the scene, scrolling down moves it back. The camera is kept inside the rendered sphere, so it cannot pass through the content surface. |
| **Ctrl + left-click + drag** | *Manipulate the selected layer* with the operation configured for Ctrl in the [Presentation settings](/settings/presentation) (default: aim at pointer). Spheres rotate with the pointer (horizontal → yaw, vertical → pitch), domes horizontally only. With no layer selected it moves the [main video](#moving-the-main-video-in-the-3d-view) (C-Play v2.4.1 Beta and newer), or orbits like plain dragging when the main video is pre-split or main video dragging is off. |
| **Alt + left-click + drag** | Same as Ctrl+drag, but using the operation configured for Alt in the [Presentation settings](/settings/presentation). |
| **Shift + left-click + drag** | Same as Ctrl+drag, but using the operation configured for Shift in the [Presentation settings](/settings/presentation) (default: resize plane size). |
| **Double-click** | *Reset the camera* back to its saved startup position and orientation (by default, the centre of the scene with no rotation). Zoom level and orbit rotation are both restored. |

A press only becomes a drag after the pointer has moved a few pixels, so a double-click never accidentally rotates the view or moves a layer.

#### Moving layers in the 3D view

Ctrl, Alt and Shift + left-drag all manipulate the **selected layer** — flat (plane), dome or sphere. The [Layers](/playback/presentation) panel is the single source of truth for which layer is moved: select the layer row there first, then drag it in the 3D view with the modifier held down. If a plain 2D layer is selected, the modifier+drag falls back to orbiting the camera instead. With no layer selected, it moves the main video (see below).

Each modifier combo is independently assigned one of these operations in the [Presentation settings](/settings/presentation):

* **Elevation & Azimuth** (default for Ctrl and Alt) — aims a flat layer at the pointer wherever it is, updating *plane azimuth* and *plane elevation*.
* **Elevation** / **Azimuth** — same as above but changes only that one angle.
* **Horizontal & Vertical Move**, **Horizontal Move**, **Vertical Move** — slide a flat layer sideways/up-down (updating its horizontal/vertical offsets) instead of re-aiming it; the content follows the pointer.
* **Resize plane size** (default for Shift) — scales a flat layer's *plane width* and *plane height* proportionally: dragging down grows the plane, dragging up shrinks it.
* **Move plane distance** — moves a flat layer away from / toward the camera.

Sphere layers always rotate with the pointer movement since press regardless of which operation is configured: horizontal dragging controls *yaw*, vertical dragging controls *pitch*. Dome layers rotate in *yaw* only (horizontal dragging); their pitch is left unchanged.

While dragging, the values are updated live and mirrored back to the grid parameters dialog and the Layers list. When you release the mouse, the change is marked for saving with the current slide.

The mouse cursor indicates the current mode: an open hand while orbiting, a closed hand while manipulating a layer.

#### Moving the main video in the 3D view

*C-Play v2.4.1 Beta and newer.*

The same modifier drags also move the **main video** when it is mapped on a plane, dome or sphere and no layer is selected in the Layers panel:

* A **flat (plane) video** moves like a flat layer, with the operations chosen for Ctrl, Alt and Shift in the [Presentation settings](/settings/presentation). The drag changes its azimuth, elevation, horizontal and vertical offsets, size or distance, and the nodes follow.
* A **dome video** turns around the dome (yaw). A **sphere video** turns with the pointer: left/right changes yaw, up/down pitch.

While the Layers panel is shown with a layer selected, the drag moves that layer instead. Turn main video dragging off in the [Window & UI settings](/settings/window_and_ui#master-view-hints-and-seek-preview).

![Main video moved in the 3D view, with the navigation hint and the reset button](/assets/ui/main_video_placement.png)

When a plane, dome or sphere video is loaded, a **navigation hint** at the bottom of the master view lists the mouse actions for that grid mode. In the *Only the main video* mode, it suggests switching to a 3D view first. The hint closes after a few seconds; turn it off in the Window & UI settings.

While the video is placed differently from the startup values in the [Grid settings](/settings/grid#plane-settings), a **Reset video placement** button (**Reset video orientation** for dome and sphere videos, which also stops a spin) appears in the bottom right corner of the master view. Exact plane values are in the Grid settings, and exact orientation values under [Spin & Move](/playback/spin). To keep the new placement with the file, save it with [Save As C-Play File](/media/cplayfile) and **Save Plane Placement** or **Save Orientation**.

#### Field of view

The camera's field of view is set by *"3D View FOV"* in the [Window & UI settings](/settings/window_and_ui) (30–150 degrees, default is a wide-angle view). It is not changed by mouse input — use the wheel to zoom and the setting to change the lens angle.

#### Fisheye 180° projection (fulldome)

Select **"Show 3D view with fisheye camera"** from the view-mode menu in the header taskbar to replace the perspective camera with a virtual **180° equidistant fisheye lens** centered on the zenith (straight up). To start C-Play directly in this mode, select *"3D view with fisheye camera"* as *"Master view at startup"* in the [Window & UI settings](/settings/window_and_ui). The whole scene is then projected onto a flat circular image — exactly what an omnidirectional 180° fulldome camera would capture from inside your dome or sphere.

* Dome-mapped, sphere-mapped (EQR and EAC), and flat/plane layers are all rendered through the lens; plain 2D layers stay flat as usual.
* The image is *equidistant*: distance from the centre equals angle from the zenith. For full-hemisphere content (180° FOV) the disk matches exactly what normal mode shows on the dome, and areas below the horizon are rendered black. Content with a narrower FOV sits in the inner region of the circle.
* The output is locked to the zenith: orbiting or zooming the camera does not change it, and the dome tilt angle is ignored while this mode is active.
* The *"3D View FOV"* setting does not apply in this mode — the lens angle is fixed at 180° — and dome overflow masking is also not applied.

Switching between the modes in the view-mode menu takes effect immediately; no restart is needed. This is useful for previewing how your content looks as a flat fulldome image, for example before stitching or when checking coverage of the full hemisphere.

#### Sphere view

Select **"Show 3D view mapped on a sphere"** from the view-mode menu to see all content mapped on the outside of a sphere, like a globe. Instead of turning the camera inside the scene, you turn the sphere itself. To start C-Play directly in this mode, select *"3D view mapped on a sphere"* as *"Master view at startup"* in the [Window & UI settings](/settings/window_and_ui).

* Every layer is placed on the sphere by its direction from the centre: dome content covers the upper half of the sphere, sphere-mapped content (EQR and EAC) covers all of it, and flat/plane layers appear where they are aimed. Plain 2D layers stay flat as usual.
* The content is shown the right way round: text and left/right read the same as from inside the dome, with the dome front facing you.
* Only the half of the sphere facing you is drawn.
* The dome tilt angle is ignored, the *"3D View FOV"* setting does not apply (the sphere camera has a fixed lens), and dome overflow masking is not applied.

The mouse works differently from the perspective camera in this mode:

| Input | Action |
|:---|:---|
| **Left- or right-click + drag** | *Rotate the sphere*. The sphere surface follows the pointer, whichever way the sphere is turned. |
| **Mouse wheel / touchpad scroll** | *Zoom*: scrolling up moves the camera closer to the sphere, scrolling down moves it away. |
| **Ctrl / Alt / Shift + left-click + drag** | *Manipulate the selected layer*, as described in [Moving layers in the 3D view](#moving-layers-in-the-3d-view). Aiming a flat layer points it at the spot under the pointer on the sphere. |
| **Double-click** | *Reset* to the starting view: the dome front facing you, tipped slightly so the zenith is visible. |

The speakers of the [audio mapping](/settings/audio_mapping) can also be shown and placed on the sphere.

#### Dome overflow masking

When working with dome-mapped content, you can hide the area that falls outside the dome projection. Enable *"Hide dome overflow in 3D view"* in the Window & UI settings. An opacity slider (0–100%) controls how strongly the overflow area is masked, allowing you to see a faint outline of the full content or hide it completely.

In [Window & UI settings](/settings/window_and_ui), you can choose which master view mode C-Play starts in.

### ![](/assets/icons/view-task.svg) Floating window layer

The *floating window layer* feature provides a frameless floating window within your display for showing layer or video content in a secondary view. This is useful for picture-in-picture style monitoring while working with the main interface.

Toggle the floating window on or off using the ![](/assets/icons/view-task-lime.svg) (on) / ![](/assets/icons/view-close-crimson.svg) (off) action in the header taskbar.

#### Configuration

The floating window position, size, and startup visibility can all be configured in the [Window & UI settings](/settings/window_and_ui):

* **Position** — X and Y coordinates for where the floating window appears.
* **Size** — Width and height of the floating window.
* **Visible at startup** — Whether the floating window is shown automatically when C-Play launches.

The floating window can toggle between displaying the main video layer and layer content, making it flexible for different monitoring workflows.

### View states

![Views → Node windows](/assets/ui/views_node_windows.png)

Besides the master view modes explained above, there are a few other view states for the node windows. They are also in **Views → Node windows** in the menu bar.

#### Always on top

Toggle whether the node window stays above all other operating system windows using the *window on-top* action ![](/assets/icons/window-restore-pip-lime.svg) (on) / ![](/assets/icons/window-minimize-pip-crimson.svg) (off) in the header. The icon changes between a raised and lowered pip to indicate the current state.

This can also be set to activate at startup via *"Node windows always on top at startup"* in the [Window & UI settings](/settings/window_and_ui).

#### Opacity and fading

The node window opacity can be faded between fully visible (1.0) and fully hidden (0.0) using the *window opacity* action ![](/assets/icons/view-visible-lime.svg) (visible) / ![](/assets/icons/view-hidden-crimson.svg) (hidden). The fade animation duration is configurable in the Window & UI settings (default 2 seconds). While the window is in a partially transparent state, the action indicates *"TRANSPARENT"* with an ![](/assets/icons/view-visible-orange.svg) orange highlight.

How the opacity is applied can be chosen as **Node window opacity mode** in the [Window & UI settings](/settings/window_and_ui#node-window-behavior): with *Content-based (alpha channel)* unchecked, the entire window fades uniformly, content included; checked, only the unrendered/background areas fade between opaque black and fully transparent, keeping rendered content fully visible. Connected nodes save the master's choice for their next startup. Restart nodes after changing this mode; nodes that were offline must reconnect to receive the choice, then restart. Opacity values continue to update immediately in the active mode.

Both modes rely on Windows desktop transparency, which depends on the graphics driver. When it is unreliable on a system, check **Hide node windows instead of fading their transparency** in the same settings: the node output fades to black, the windows are hidden at 0 and shown again as soon as the opacity rises. This works on every system and applies immediately, without restarting nodes.
