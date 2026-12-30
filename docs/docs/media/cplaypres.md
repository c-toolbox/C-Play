---
title: Build presentation (*.cplaypres)
sidebar_position: 8
---

# Build and save a presentation (*.cplaypres)

A presentation is a list of **slides**, each with its own list of **layers**. Save both lists in a `.cplaypres` file. See [Render order and layers](/media/render-order) to try a video fade and change the order of two overlapping layers.

To see a finished presentation first, download the [example dome presentation](/media/example-presentation).

These lists are shown or hidden through the buttons on either the left or right side of the *footer* taskbar, depending on your playlist preference.

![Slide and Layers show and hide](/assets/ui/slides_layers_show_hide.png)

When showing the slides and layers lists, the top of these lists includes the primary controls for building slides with layers.

![Slide and Layers building](/assets/ui/slides_layers_top.png)

#### Slides toolbar

The slides panel toolbar (first and second row):

| Icon | Action |
|------|--------|
| ![](/assets/icons/document-open.svg) | Open a saved presentation |
| ![](/assets/icons/document-replace.svg) | New presentation (clear all slides) |
| ![](/assets/icons/system-save-session-lime.svg) / ![](/assets/icons/system-save-session-orange.svg) | [Save the presentation](#save-a-presentation) (lime = saved, orange = unsaved changes). Right-click to save it as a new file |
| ![](/assets/icons/task-complete-lime.svg) / ![](/assets/icons/address-book-new-crimson.svg) | Pre-load layers toggle (lime = on, crimson = off) |
| ![](/assets/icons/checkbox.svg) | [Pre-show check](#pre-show-check): missing files, layers that are not loaded and node problems |
| ![](/assets/icons/table.svg) | Slide visibility table view |
| ![](/assets/icons/chronometer.svg) | [Presentation timeline](#-presentation-timeline-c-play-v242-and-newer): all slides and layers over time (C-Play v2.4.2 and newer) |
| ![](/assets/icons/list-add.svg) | Add a slide after the selected slide (last when *Master* is selected) and select it |
| ![](/assets/icons/list-remove.svg) | Remove selected slide |
| ![](/assets/icons/pan-up-symbolic.svg) | Move selected slide up |
| ![](/assets/icons/pan-down-symbolic.svg) | Move selected slide down |
| ![](/assets/icons/edit-duplicate.svg) | [Duplicate](#duplicate-a-slide) the selected slide |
| ![](/assets/icons/backgroundtool.svg) | Master slide (permanent layers, behind or above all slides) |

#### Save a presentation

The save button writes to the file of the open presentation, without asking. C-Play asks where to save when the presentation has no file yet, and when it was opened from **File → Open Autosaved**. To save it as a new file, right-click the button or choose **File → Save Presentation As...**.

Running the presentation does not count as a change: slides can be faded in and out without having to save, also when a slide fades the volume of another slide.

When the presentation has unsaved changes, C-Play asks whether to save them before it opens another presentation, starts a new one or closes. The question is not asked when C-Play is closed with the `/quit` command or another presentation is opened from the [presenter view](/remote-control/web-views), which asks by itself.

#### Undo

**Ctrl + Z** undoes the latest of these changes, one at a time:

* Slides or layers were removed, or a layer was moved to another slide.
* A layer was moved, resized, rotated or cropped, or got another grid mode. It does not matter whether this was done in the Inspect view, in the grid parameters, by dragging in the 3D view, or from the [Layer view](/remote-control/web-views) or the HTTP server.
* The layers of a slide were reordered.
* Several layers or duplicates were [arranged together](/media/layer-operations#automatic-layer-arrangement). One undo restores all their placements.
* A layer's [source file](/media/layer-operations#source-file) was replaced.
* [Effects were pasted](#copy-and-paste-effects) onto one or more layers. One undo restores all affected layers.
* Something was changed in the presentation timeline.

One drag is one step, and so are changes to the same value within a second of each other. The main video is not a layer, so moving it is not undone. Neither are changes of visibility, volume or other layer settings. The steps are forgotten when another presentation is opened. Change the shortcut in the shortcut editor, as for other actions.

While you type in a number field, **Ctrl + Z** undoes the typing. After you press Enter it undoes the change of the layer.

#### Pre-show check

Click ![](/assets/icons/checkbox.svg) in the slides toolbar, or choose **Views → Pre-show Check**, to see whether everything is ready for the show. The check covers the layers of every slide, the background and foreground images and the files in the playlist, on the master and on each node. It is repeated every other second while the window is open.

| Result | Meaning |
|--------|---------|
| **Ready** | No files are missing and every layer is loaded on all computers |
| **Not everything is loaded** | No problems were found, but some layers have not been loaded yet |
| **Problems** | A file is missing, a layer could not be loaded, or a node is not connected or does not answer |

Below the result, each computer is shown with the number of layers it has loaded. The list has one row for each problem, with the slide, the layer, the file and the computers that have it. Click a row to select its layer.

Layers normally load shortly before their slide is shown, so a large presentation starts with many layers that are not loaded. Missing files are found anyway. To also find files that exist but can not be opened, click **Load All Layers**, which turns on **Pre-load layers**, and wait until every layer is loaded. This uses more graphics memory. An input such as NDI, a stream or a capture device counts as loaded when it shows a picture.

The nodes answer over the [data transfer connection](/setup/sgct), and need the same version of C-Play as the master.

#### Start presentation from a slide

Right-click a slide in the **Slides** panel and choose **Start presentation from here…**. Review the estimated show time and choose **Start live**. This changes the live output on all nodes. A double-click still triggers a slide from the current live state.

C-Play reconstructs the end of the preceding slide, including carried layers, media positions and animation poses. It then runs the chosen slide's entrance and commands with the previous slide's exit. Starting from the current live slide restarts it. Earlier skipped slides are omitted. You can explicitly start on a skipped slide without changing its skip setting. **Next** and automatic advance continue as usual.

The time estimate uses the saved automatic holds and the **Manual hold** and **Wait per click** estimates shared with [Show rehearsal](#show-rehearsal). Earlier one-shot commands are never replayed. A live input cannot be rewound.

* **Restore main player** applies the estimated position, speed and play state to the loaded item. If the required playlist item is different, **Cue playlist item paused** loads it immediately. This cue takes effect even if you later cancel the start.
* **Restore C-Lux scene switches** is available with a live connection to the show's light server. It reconciles the show's scenes and leaves unrelated scenes alone. Newly applied lighting timelines start at zero. The chosen slide still runs its own lighting commands.

#### Default slide transition

Right-click the **destination slide** in the Slides panel or its header in the Presentation timeline. Choose **Default slide transition…** and select **Fade** or one of the seven spatial effects. Set the duration and, where available, the direction and edge feathering. Choose **OK** to save the choice with that slide. **Fade** restores the usual presentation timing.

The incoming and outgoing layers share one transition. A spherical wipe, for example, reveals the incoming panorama as it conceals the outgoing one. A planet with a Zoom entrance still zooms, a title with an explicit Fade still fades, and a logo kept across both slides stays visible. Entrance and exit choices are checked separately. Keyframes take priority. Audio still follows the slide's volume ramp.

An unedited **Automatic fade** created by a timeline can use the slide default. Editing that fade gives it priority. Presentations saved before Beta 27 keep their existing Fade effects because those files do not distinguish generated fades from ones you added. A transition finishes by the first click stop or the end of the intro, whichever comes first.

#### Duplicate a slide

Select a slide and click ![](/assets/icons/edit-duplicate.svg), or right-click the slide and choose **Duplicate slide**. The copy is placed after the slide and selected. It has the same layers, timeline, effects, notes and other slide settings, but starts hidden and unlocked.

A layer that is kept visible for more slides is not copied. It stays visible through the copy instead, so a background video keeps playing and is not shown twice. In the same way, a slide added between two slides that share such a layer shows it too, and the later slides keep it.

#### Import a PDF as slides

**File → Import PDF as Slides...** adds one slide for each page of a PDF document. To bring in a PowerPoint presentation, export it to PDF first. Animations, videos and speaker notes are not part of the PDF.

The new slides are placed after the selected slide, or last when *Master* is selected. They start hidden, and each has one [PDF layer](/media/layers#pdf) named after the file. All pages get the same placement:

* **Grid mode of the pages** uses the standard placement of new layers with that grid mode (see [Grid settings](/settings/grid)).
* **Place the pages like the selected layer** copies the grid mode, position, size, region of interest and post process effects of the selected layer to every page.

To place the pages exactly where you want them, add one page as a PDF layer, position it, keep it selected and import the PDF with the second option. Then remove the slide you used as the example.

As for any PDF layer, the PDF file must also be available on the nodes. Each page that has been shown or preloaded uses graphics memory, about 36 MB for a widescreen PowerPoint slide at the standard 300 DPI. For long documents, lower the [DPI for rendering PDF pages](/settings/presentation#pdf-rendering-requires-poppler-support) and leave **Pre-load layers** off.

#### Layers toolbar

The layers panel toolbar (first and second row):

| Icon | Action |
|------|--------|
| ![](/assets/icons/document-open.svg) | Open presentation |
| ![](/assets/icons/system-save-session-lime.svg) / ![](/assets/icons/system-save-session-orange.svg) | Save the presentation. Right-click to save it as a new file |
| ![](/assets/icons/layer-top.svg) | Move selected layer to top |
| ![](/assets/icons/layer-bottom.svg) | Move selected layer to bottom |
| ![](/assets/icons/trash-empty-crimson.svg) | Clear all layers |
| ![](/assets/icons/configure.svg) | Configure grid parameters |
| Right-click → **Arrange Layers…** | [Arrange marked layers or duplicates](/media/layer-operations#automatic-layer-arrangement) in an arc, circle, grid or focus layout |
| ![](/assets/icons/layer-new.svg) | Add a new layer |
| ![](/assets/icons/layer-delete.svg) | Remove selected layer |
| ![](/assets/icons/layer-raise.svg) | Move selected layer up |
| ![](/assets/icons/layer-lower.svg) | Move selected layer down |
| ![](/assets/icons/rating.svg) | Effects of the selected layer (entrance, exit and post process) |
| ![](/assets/icons/document-edit-decrypt-verify.svg) | Inspect (open the selected layer in the Inspect view) |

### Render order

The **Master** slide is available even in an empty presentation. Use it for layers that persist across slide changes. Choose **Back** for a backdrop behind the main video or **Front** for a logo above every slide.

![Draw order from bottom to top is background, Master Back, main video with its overlay, slide layers, Master Front and foreground.](/assets/diagrams/render-order.svg)

In a regular slide, move a layer **up** to bring it in front of another layer. For example, put a title above its banner. On the Master slide, row order applies separately within Front and Back. [Try changing the order](/media/render-order#try-the-render-order) to see the result.

#### Marking master layers as Front or Back

When the *Master* slide is selected, two buttons, **Front** and **Back**, are shown next to the *Master Layers* title above the layers list. They set the hierarchy of the selected layer, and show which one it currently has. Each master layer also shows a small grey *Front*/*Back* mark in the top right corner of its row; click the mark to toggle it. References cannot be changed. Locking a layer only protects it from deletion; its parameters, position, list order, volume and Front/Back hierarchy remain editable.

New master layers start as Back layers. Presentations saved before this feature load with all master layers as Back, so they render exactly as before. A `"hierarchy": "front"` entry is only saved for Front layers; older C-Play versions ignore it and show those layers as Back layers.

### Add a layer

Select the slide that should contain the layer and click ![](/assets/icons/layer-new.svg) **Add new layer** in the layers toolbar.

![Layer Add New](/assets/ui/layer_add_new.png)

Choose a layer type and source, then open **Inspect** to preview and position it. The [Layers and sources guide](/media/layers) explains every layer type and source setup. [Layer operations](/media/layer-operations) covers positioning, post process effects, per-node inputs, and [master placeholders](/media/layer-operations#master-placeholders-for-node-sources).

Plane layers can also use [circular horizontal mapping](/settings/grid#circular-surface-mapping). Define and enable the shared 360° canvas in Grid Settings; new plane layers then default to **Circular degrees**. Presentation files store `circular`, `centreDegrees` and `widthDegrees` in the layer's `plane` object, including texture-division sublayers. The shared surface calibration stays in GridSettings. Missing circular mode fields inherit the global default; explicitly saved modes are preserved.

### ![](/assets/icons/table.svg) Layer visibility across slides.

In the slides toolbar there is a *Visibility* button ![](/assets/icons/table.svg), which opens the window named *"Slide Visibility Table View"* when clicked. The window lets you control and review how layers behave across slides. This means that you can create layers that are visible across multiple slides, instead of only being shown during one specific slide. The meanings of the different cell colors are:

* A grey cell means layer not yet available.

* A red cell (100 -> 0%) means the layer fades out.

* A green cell labeled (0 -> 100%) means this layer fades in when the slide is triggered. Click this cell to make the next cell red.

* A white cell (100%) means the layer stays visible. Click this cell to make the next cell red.

* A black cell can be changed to a white cell by clicking it.

Remember, the visibility of master Back layers usually fades in and out depending on media visibility. Master Front layers are not affected by media visibility. See [presentation settings](/settings/presentation).

![Slide Visibility Matrix](/assets/ui/slide_visibility_matrix.png)

### ![](/assets/icons/chronometer.svg) Timeline (C-Play v2.3 and newer)

The timeline is a per-slide animation system that lets you animate layer properties over time using keyframes. Each slide can have its own timeline with a configurable duration (default 5 seconds).

![Slide Timeline](/assets/ui/slide_timeline.png)

#### Animatable properties

For each keyframe you can set:

* **Alpha (Opacity)** — from 0.0 (transparent) to 1.0 (fully visible)
* **Rotation** — X, Y, Z angles in degrees
* **Translation** — X, Y, Z positional offset

The system interpolates smoothly between keyframes at 60 FPS during playback.

#### Using the timeline editor

Enable the timeline for a slide via the toolbar toggle. The editor displays one track per layer, with a time ruler across the top.

* **Add a keyframe** — Double-click on a layer track at the desired time.
* **Select and edit** — Click a keyframe to select it, then modify its properties (time, alpha, rotation, translation) in the inspector panel.
* **Delete a keyframe** — Right-click on an existing keyframe.
* **Scrub** — Drag the red playhead line to preview the animation at any point.
* **Zoom** — Use the zoom slider to adjust the time scale.

#### Intro and outro sections

The timeline can be split into an *intro* and *outro* section by dragging the amber divider line. This lets you define separate fade-in and fade-out animations within the same timeline. When the outro finishes, layers fade to zero opacity and the timeline stops.

#### Playback modes

| Mode | Description |
|------|-------------|
| **Forward** | Plays from the start to the outro point (or end). |
| **Reverse** | Plays backward from the end to the start. |
| **Intro only** | Plays only the intro section. |
| **Outro only** | Plays only the outro/fade-out section. |
| **From position** | Resumes playback from a custom scrub position. |

#### Saving

Timeline data, including all keyframes and duration settings, is stored in the *.cplaypres* file alongside the rest of the slide and layer definitions.

### Animations (C-Play v2.4 and newer)

C-Play v2.4 extends the timeline with easing curves, more animatable properties, and a PowerPoint-style *animation pane* for entrance and exit effects. Keyframes need the slide timeline. Entrance and exit effects do not: every layer can have them, also on a slide without a timeline. On a timeline slide, effects and keyframes share the same timeline, so you can use either one or both.

#### Keyframe easing

Each keyframe has an **Easing to next** setting in the timeline inspector. It shapes the movement from that keyframe to the next one. A small curve preview is shown next to the selector.

| Easing | Description |
|--------|-------------|
| **Linear** | Constant speed (the default, and the v2.3 behavior). |
| **In / Out / InOut** — Quad, Cubic, Quart, Quint, Sine, Expo, Circ | Standard acceleration (*In*), deceleration (*Out*) or both (*InOut*), from gentle (Sine, Quad) to strong (Quint, Expo). |
| **In / Out / InOut** — Back, Elastic, Bounce | Overshoot, spring and bounce curves. |
| **Hold** | Keeps the value until the next keyframe, then jumps. |
| **Bezier** | A CSS-style cubic Bézier curve. |

The keyframe marker shows the easing type: a **diamond** for linear, a **circle** for eased, and a **square** for hold. Press **F9** with a keyframe selected to apply *Easy ease* (InOut Cubic), as in After Effects. Press **Delete** to remove the selected keyframe.

#### Extra keyframe properties

In addition to alpha, rotation and translation, a keyframe can include these optional groups. Turn them on with the checkboxes in the inspector:

* **Scale** — Layer size in percent (100 % is the original size).
* **Plane** — Azimuth, elevation and roll (degrees), and distance, horizontal and vertical offset (cm). Used for layers in plane grid mode.

An optional group only interpolates between keyframes that have it turned on. Keyframe values are absolute layer values.

#### Effects pane (entrance, exit and post process effects)

Open the effects pane in one of these ways:

* Click **Effects** in the Inspect view toolbar. The pane then shows only the effects of that layer, and follows the layer selected in the layer list. The button is highlighted when the layer has effects.
* Click the star button left of **Inspect** below the layer list. It opens the same pane for the selected layer.
* Click **Effects** in the timeline toolbar (the timeline does not have to be enabled).
* Double-click an effect bar in the timeline.

The pane has three tabs, **Entrance**, **Exit** and **Post Process** (see [Post process effects](/media/layer-operations#post-process-effects)). To add an effect, pick a layer in the *Layer* list, click **Add effect**, and choose a preset from the gallery. Only layers with visual content can be animated. On the master slide, showing a layer plays its entrance and hiding it plays its exit.

![Effects pane](/assets/ui/effects_entrance.png)

On a slide without a timeline, layers without effects keep the regular slide fade, and the effects play on top of it when the slide is triggered and left. On a timeline slide, the timeline duration grows automatically to fit the effects. Turning the timeline off keeps the effects you added, and removes the default fades that turning it on gave the layers.

| Category | Presets | Description |
|----------|---------|-------------|
| Basic | **Appear**, **Fade** | Shows or hides the layer at once, or fades its opacity. |
| Wipe & mask | **Wipe**, **Iris**, **Clock**, **Dissolve** | Reveals or hides the layer with an animated mask: a directional wipe, a circle from the center, a clock sweep, or a noise dissolve. |
| Motion | **Fly**, **Float** | Slides the layer in from, or out to, a side. *Float* moves a shorter distance and fades at the same time. |
| Zoom & spin | **Zoom**, **Spin** | Scales the layer from, or to, nothing, or spins it around the viewing axis while fading. |
| Move | **Move** | Moves the layer's plane from one pose to another. See [Move effects](#move-effects). |
| Particles | **Particles** | Breaks the image into particles that fly in from all around the view and assemble it, or scatter it until it is gone. See [Particle effects](#particle-effects). |
| Spatial | **Spherical wipe**, **Dome rotation**, **Radial reveal**, **Wave wipe**, **Spherical iris**, **Shader dissolve**, **Vortex** | Reveals or hides content in dome coordinates. The effect lines up across projectors and follows the same timing and triggers as other effects. |

**Radial reveal** spreads from the zenith. **Spherical iris** starts halfway up the dome on the selected side. **Spherical wipe** sweeps from one side to the other, while **Wave wipe** gives its edge a ripple. **Vortex** draws a spiral from the zenith. **Shader dissolve** uses a fixed 3D noise pattern, so scrubbing to the same point gives the same result. **Dome rotation** turns the layer through a quarter turn while fading it. Flat layers use screen coordinates and rotate in the screen plane.

Select an effect in the list to edit its options:

| Option | Description |
|--------|-------------|
| **Effect** | Change the preset. |
| **Start** | *On click*, *With previous* or *After previous*. See [Triggers and click steps](#triggers-and-click-steps). |
| **Duration** | Length of the effect (default 0.5 s). |
| **Delay** | Wait time before the effect starts, counted from its trigger. |
| **Easing** | Any of the [easing curves](#keyframe-easing) (default OutCubic). |
| **Direction** | Fly, Float, Wipe and Spin: Left, Right, Top, Bottom, or one of the four corners. |
| **Softness** | Wipe & mask presets: how soft the mask edge is. |
| **Amount** | Fly, Float, Zoom and Spin: strength of the effect (0.1×–3×). For example, the number of turns for Spin. |
| **Particles** | Particles: number of particles across the image (4–256). |
| **Stagger** | Particles: how much the particles' start times are spread out over the effect. 0 % moves them all together. |
| **Spread** | Particles: how far the particles are scattered (0.1×–3×). |

Each row shows a timing bar, so you can see when every effect plays within its phase. Use the buttons below the list to:

* **Play earlier / Play later** — Change the playback order.
* **Remove** — Delete the effect (or press **Delete**).
* **Convert to keyframes** — Turn a *Fade* or *Zoom* effect into normal timeline keyframes that you can edit further.
* **Play** — Preview the selected effect (or double-click it in the list).
* **Play intro / Play outro** — Preview the whole phase.

In the timeline, effects are shown as green (entrance) and red (exit) bars below each layer track. Drag a bar to change its delay, or drag its right edge to change its duration.

#### Copy and paste effects

1. Right-click a layer in the Layers panel and choose **Copy Effects**. The copy keeps the settings as they were when you copied them, even if you edit the source or switch slides.
2. Right-click a destination layer and choose **Paste Effects…**. To paste onto several layers, mark them with **Ctrl** or **Shift** and right-click one of the marked layers. The dialog lists only layers with visual content.
3. Choose **All effects** or any combination of **Entrance**, **Exit** and **Post process**. Categories with no copied effects are unavailable.
4. Choose **Replace** or **Append** and click **Paste**. Press **Ctrl + Z** to undo the whole paste.

**Replace** changes only the selected categories. **Append** adds animations at the end of the slide's entrance or exit sequence. It keeps existing post effects and uses the copied settings for matching types. Keyframes, media and placement stay unchanged.

Entrance and exit effects belong to the current slide. Post effects follow the layer across all slides, including when you paste onto a reference.

#### Post process effects

The **Post Process** tab holds effects that are always applied to the layer's image, such as chroma key, luma key, color correction, blur and vignette. They belong to the layer rather than the slide, so they apply in every slide that shows it. See [Layer operations → Post process effects](/media/layer-operations#post-process-effects) for every effect, its settings, and how to pick a key color.

#### Triggers and click steps

Entrance effects play in list order, and each one starts according to its trigger:

| Trigger | Starts |
|---------|--------|
| **On click** | At the next *Next slide* command (keyboard, remote, or the `/slide_next` API). Numbered as a step in the list, and marked in the timeline ruler. |
| **With previous** | Together with the previous effect. |
| **After previous** | When the previous effect has finished. |

While a slide has pending click steps, *Next* plays the next step instead of changing slide, and *Previous* steps back. When all steps have played, *Next* moves on to the next slide as usual. If the first effect is *On click*, the regular slide fade runs first.

Exit effects always play automatically when the slide is left, so *On click* acts as *After previous* in the exit phase.

A layer with entrance effects but no exit effects plays its entrance in reverse when it is hidden on its own (double-click in the layer list, the hide button or the visibility slider). The *Exit* tab shows a notice for such layers. When the slide is left, these layers fade out with the slide.

#### Move effects

A **Move** effect animates the layer's plane position (azimuth, elevation, roll, distance, horizontal and vertical) from a start pose to an end pose. Unlike other effects, it does not hide or show the layer.

* By default, **Automatic start** is on, and the move starts from where earlier moves left the layer.
* To set a pose visually, select the layer in the Layers panel and drag it in the 3D view (Ctrl, Alt or Shift drag). Then click **Set from layer** under *Start* or *End*. Dragging a layer that is shown at an animated position only changes that position, not the layer's own saved settings.
* The end pose carries over to later slides where the layer stays visible, so a sequence of slides can move a layer step by step.

#### Particle effects

A **Particles** effect cuts the layer's image into a grid of particles. As an entrance, the particles fly in from all around the view, tumbling and changing size, and settle into place until the image is complete. As an exit, the image breaks up and the particles scatter until they are gone.

The particles move across the image as it is shown, following the layer's grid:

* **None / Plane** — the particles scatter outward across the image area.
* **Dome** — the particles move along the dome around the audience and keep their shape on the dome. Particles that move below the dome's edge leave the view.
* **Sphere (EQR)** — the particles move all around the sphere, also behind the audience.

Sphere (EAC) layers scatter the particles as a flat image, so particles can cross between the cube faces.

The default duration is 1.5 s. *Particles* sets the size of the particles, *Stagger* how much they move one after the other, and *Spread* how far they scatter. Stereoscopic layers use the same particle motion for both eyes. Particle effects animate a copy of the image at the resolution of the layer's texture (up to 8192 pixels), which uses extra graphics memory while the effect plays.

#### Layers kept from earlier slides

A layer kept visible across several slides (see *Layer visibility across slides* above) now appears in the layer list of every slide that shows it, as a *reference*. References are shown in italics with a link marker, and the tooltip names the slide that owns the layer.

* Each slide can order and animate its references independently. Keyframes and effects on a reference only apply while that slide is shown.
* Edits to the layer's own settings change the original layer.
* Removing a reference shortens the layer's visibility, so the layer is no longer shown from that slide on.
* The last slide showing a reference automatically fades it out during its outro. Editing that fade replaces it.

The Slide Visibility Table shows animated cells in cyan, labelled *Timeline Intro*, *Ref. Timeline* or *Timeline Outro*, so you can see which slides animate which layers.

#### Saving animations

Easing, extra keyframe properties, entrance and exit effects, reference animations and the layer order of each slide are saved in the *.cplaypres* file together with the rest of the timeline. Animation values are applied on top of the layer's saved settings during playback, so the layer's settings are not changed.

### ![](/assets/icons/chronometer.svg) Presentation timeline (C-Play v2.4.2 and newer)

The presentation timeline shows the whole presentation in one window: the slides from left to right, and one lane per layer showing when the layer fades in, how long it stays and when it fades out. Use it to see how a show flows, to retime fades and effects without opening each slide, and to rehearse. Open it with the ![](/assets/icons/chronometer.svg) button in the [slides toolbar](#slides-toolbar).

![Presentation timeline of the example dome presentation, with slide 5 live](/assets/ui/presentation_timeline.png)

The picture shows the [example dome presentation](/media/example-presentation) with slide 5 live.

#### Reading the timeline

* **Slides.** Under each slide header, the ruler shows the slide's *intro* (to scale, in seconds) and then its *hold*, a zig-zag break for the time the slide stays on until it is left. The slide's *outro* plays while the next slide's intro starts, so the two overlap.
* **On-click steps** are marked yellow in the ruler. Each step adds a small break in the intro, because the time after it starts at a click.
* **Lanes.** Each layer has a lane, labelled with its type and the slides that show it (*slide 3*, *slides 2–3* or *Master*). The shape is the layer's visibility: it rises where the layer fades in, stays up through every slide the layer is kept visible in, and falls in the outro of the last of them. Master layers are bands over the whole presentation.
* **Colors.** The fades are colored by what drives them, as the legend in the top right corner shows: grey for the regular slide fade, orange for entrance and exit effects, cyan for keyframes and green for *Move* effects. Effects are also shown as labelled bars along the bottom of the lane, and keyframes as dots on the line.
* **Status line.** The line at the bottom of the window explains what is under the pointer, for example a fade, a keyframe or a slide's intro and outro times.

Zoom in and out with the toolbar buttons or Ctrl + mouse wheel, and scroll in time with Shift + mouse wheel. **Fit** shows the whole presentation. With **Follow live slide**, the view scrolls along with the playhead.

#### Editing in the timeline

![Zoomed-in presentation timeline with the scrub marker in the live slide](/assets/ui/presentation_timeline_scrub.png)

* **Fades.** Drag either end of a fade to change when it starts or ends, or drag its middle to move it.
* **Keyframes.** Drag a keyframe dot to move it in time.
* **Visible over more slides.** Drag the grip at the end of a lane's last hold to keep the layer visible over more or fewer slides.
* **Undo.** Edits are made when you release the mouse button. Undo them one at a time with the undo button in the toolbar. **Ctrl + Z** undoes the latest change, also when it was made outside the timeline (see [Undo](#undo)).

Right-click a fade for more:

![Fade context menu with the Start submenu](/assets/ui/presentation_timeline_fade_menu.png)

* **Easing** sets the curve of the fade.
* **Start** sets the trigger: *On click*, *With previous* or *After previous*. See [Triggers and click steps](#triggers-and-click-steps).
* **Reset to slide fade** (for a fade made by an effect) removes the effect, so the layer uses the regular slide fade again.
* **Edit effects of this layer...** opens the [effects pane](#effects-pane-entrance-exit-and-post-process-effects).

Double-click an empty spot in a lane to open that slide's own [slide timeline](#-timeline-c-play-v23-and-newer).

#### Moving layers to another slide

Right-click a lane header and choose **Move to slide** to give the layer to another slide, or drag the grip at the start of the lane. The layer is loaded anew in that slide and stays visible up to the same slide as before (or only in its new slide, when that comes later).

![Lane context menu with Move to slide](/assets/ui/presentation_timeline_lane_menu.png)

You can also drag layers from the layers list onto a slide in the slides list. Drag a layer by its handle (bottom left of the row); the slide under the pointer is highlighted, and the layer moves there when you release it and stays visible for as many slides as before. When the dragged layer is marked, all marked layers move. Layers shown from an earlier slide stay with that slide. Undo the move with Ctrl + Z.

![Dragging the Label layer onto slide 3 in the slides list](/assets/ui/layers_drag_to_slide.png)

#### Media in/out points

For a video layer, right-click its lane header and choose **Media in/out points...** to play only a section of the video. Enter the *In* and *Out* times in seconds, or click **Current position** while the video plays. The dialog shows the length of the video while it plays on this computer. A looping video loops back to the *In* point at *Out*; otherwise it pauses at *Out*. The lane label shows the section, for example *in/out 12.0–72.0 s*.

![Media in/out points dialog](/assets/ui/presentation_timeline_media.png)

#### Advance automatically

A slide can move on to the next slide by itself after its intro. Right-click the slide header, choose **Advance automatically** and pick a time, or *Off (cue by hand)*.

![Slide header context menu with Advance automatically](/assets/ui/presentation_timeline_slide_menu.png)

The hold of such a slide is drawn to scale as a green bar in the ruler, and the header shows the time. Drag the end of the bar to change it. Slides advance on their own only while **Auto-advance** in the toolbar is on; turn it off to rehearse by hand. The hold time is saved in the *.cplaypres* file.

![Slide 1 set to advance after 5 seconds](/assets/ui/presentation_timeline_auto_advance.png)

#### Show rehearsal

Choose **Rehearse…** on the presentation timeline to inspect the selected slide, or right-click the ruler and choose **Rehearse here…** to start at that point. Drag the show-time slider, pick a slide, or type a time in seconds, *mm:ss.sss* or *hh:mm:ss.sss*. You can jump backward and forward without playing earlier slides. The window leaves the live slide, players, nodes and lighting rig alone. It sends no commands.

The rehearsal follows the slides in order, omits skipped slides and overlaps each exit with the next intro. It uses saved automatic hold times. **Manual hold** gives every manually advanced slide an estimated hold of 5 seconds by default. **Click wait** adds a wait before each click step, initially 0 seconds. A click wait freezes the slide animation while media and lighting clocks continue. The last slide has a simulated exit after its hold.

* **Layers** shows opacity after fades, visibility limits and animation, including outgoing layers. **All layers** also lists hidden layers. The master starts with its current visibility. Carried layers keep their playback position across slides.
* **Media position** includes in/out points, looping, pauses at the end and restarts when a layer becomes visible again. For media with no known end the position is an estimate. Main player commands start from a paused player at zero and normal speed. Playlist autoplay, section offsets and changes made manually during the show cannot be inferred.
* **Animation and placement** shows active effects, keyframes and their effect on the layer's scale, rotation, position or reveal.
* **C-Lux** starts with no scenes active and follows scene apply, unapply and replace cues. With the scene library and light count cached locally, the strip estimates the light colors from supported patterns and timeline clips. **Refresh** picks up new local data. External lighting changes, work lights and server transitions are outside this preview. The window flags missing scenes, unsupported patterns and other commands it cannot model.

#### Playing and rehearsing

* Click a slide header to select the slide, and double-click it to trigger it, as in the slides list. The slide's context menu also has **Trigger slide** (or **Fade out slide** for the live slide), **Select slide**, **Open slide timeline...** and **Animation effects...**.
* The red playhead shows where the live slide is. The toolbar shows the live slide, the click steps left and, for a slide that advances on its own, the time until the next slide.
* **Previous** and **Next** in the toolbar step through click steps and slides, like the presenter keys.
* **Scrub.** When the live slide is not playing its intro, drag in the ruler under its header to show the intro at that time. A yellow scrub marker stays where you release it, and **Play from marker** (the play button in the toolbar) plays the intro on from there.

