---
title: Video & image mapping modes
sidebar_position: 3
---

# Video & image mapping modes

In C-Play, this aspect is controlled by different "Grid modes", which can be paired with different "Stereo modes" for stereoscopic content.

### Grid mode

This is to indicate that you want to map your video on a physical object, or not.

A "pre-split" movie normally has the grid mode "None", as it is assumed to be already mapped correctly.

[C-Slice](https://c-toolbox.github.io/C-Slice/) can prepare these per-window outputs using the target SGCT configuration. See [video preparation](/media/video#prepare-videos-with-c-slice) for the workflow and the distinction between prepared outputs and unsplit sources.

But "flat" movies are normally mapped onto a plane grid, fulldome/fisheye onto dome grid and 360 on a sphere.

In C-Play there are two different sphere grids, one for equirectangular video (EQR) and one for equi-angular cubemap video (EAC).

Choose the mapping that matches the source:

* None (pre-split / prepared content. no mapping)
* Plane (regular flat content with various aspect ratios)
* Dome (180 fulldome/fisheye projection)
* Sphere EQR (360 equirectangular projection)
* Sphere EAC (360 equi-angular cubemap projection)

This option can be changed for the current video in the master header UI:
![Grid Mode UI](/assets/ui/gridMode.png)

#### Fisheye crop (Dome grid)

A Dome layer can also show a video that is only a rectangle cut from a fisheye image aimed in
any direction, such as one part of a fulldome show split into several files. Its
**fisheye crop** gives the fisheye's field of view, its orientation and the crop rectangle, and
C-Play places the video back where it belongs on the dome. Outside the video the layer is
transparent, so several such layers can together fill the dome.

Set it for a presentation layer in **Configure grid parameters**, in the **Fisheye crop** row
of the Dome properties. For the main video, open **Spin & Move → Fisheye Crop...** in the header
(available with the Dome grid). Both have the same settings:

| Setting | Description |
| --- | --- |
| **Enabled** | Turns the fisheye crop on. While it is on, the layer's or main video's own yaw, pitch and roll are not used. |
| **Field of view** | Field of view of the fisheye image in degrees (equidistant). |
| **Yaw / pitch / roll** | The direction the fisheye is aimed, in degrees. All zero looks at the zenith with the front at the bottom of the image, like a standard fulldome master. A fisheye aimed at the horizon in front has pitch -90, and yaw turns it to the right. |
| **Crop left / right** and **bottom / top** | The fractions of the fisheye image cut off at each side. The video shows what is left. |

These are the parameters of an SGCT `FisheyeProjection` window, so a file rendered by such a
window, for example by C-Slice, plays back with the window's values. **Import from SGCT
config...** reads them from the config file: pick the window when the config has several. Only
orientations given as yaw, pitch and roll are listed.

The crop is saved with the layer in the presentation (`.cplaypres`), and also for each sub-layer
of a divided layer. The main video's crop is saved in its [C-Play file](/media/cplayfile), and a
file without one turns the crop off when it loads. In a
[multi-video composition](/media/cplaymulti#fisheye-crop-parameters) each entry has its own
`fisheyeCrop`, which is how every node plays its own file.

A cropped main video covers only part of the dome, so the background and the **Back** master
layers still show around it, as they do around a plane.

The fisheye's angles are placed on the dome as they are. The [grid settings'](/settings/grid) **Field of view**,
which stretches standard fulldome content, does not stretch them, while the **Dome angle** applies
as for other Dome content. The crop applies before the stereoscopic split, so with a side-by-side or
top-bottom file it describes each eye's image.

### Stereoscopic mode

There are various modes for C-Play to determine how you have mapped your 3D content of your video (or if it is not 3D).

The available stereoscopic modes are:

* 2D (mono)
* 3D (side-by-side)
* 3D (top-bottom)
* 3D (top-bottom+flip)

This option can be changed for the current video in the master header UI:
![Stereo Mode UI](/assets/ui/stereoMode.png)

#### Videos tagged as 3D

A Matroska or WebM file (`.mkv`, `.webm`) can carry a tag that says it is stereoscopic 3D, and how the two eyes are packed. C-Play 2.5 and newer reads this tag, for the main video as well as for video layers, and shows the file with the matching mode:

| Tag in the file | Stereoscopic mode |
|-----------------|-------------------|
| Side by side, left or right eye first | 3D (side-by-side) |
| Top - bottom, left or right eye first | 3D (top-bottom) |

If the file is tagged with the right eye first, the eyes are swapped so that each eye still gets its own image.

A mode you have chosen yourself goes before the tag: one picked in the header or when opening the file, one saved in a `.cplayfile` or playlist, or the one a recent file was last shown with. If a tagged file still opens in 2D, pick the 3D mode once and it is remembered. The next video without a tag or a mode of its own goes back to the mode that was used before the tagged one.

Other packings, such as row interleaved or checkerboard, have no matching mode in C-Play. For files without a tag, and for 3D tags in MP4 files, which mpv 0.36 does not read, choose the mode yourself.

### YouTube 360 3D videos

As an example, Google has a cubemap based format for 360 videos, called equi-angular cubemap, which is often used for 360 3D videos downloaded from YouTube. With such a video, you would need to specify user defined settings in C-Play as:

* Sphere (EAC)
* 3D (Top/Bottom+Flip)
