---
title: Media file structure
sidebar_position: 4
---

# How C-Play opens and interprets media files

You can open various formats for video, images and audio directly by using "Open file".

However, while C-Play is this flexible, it has been designed to use combinations of video, images and audio during a show.

For insight into how video is handled, see:
 - [Video file guide](/media/video)

To prepare video or image sequences for your installation, use [C-Slice](https://c-toolbox.github.io/C-Slice/). The [video preparation guide](/media/video#prepare-videos-with-c-slice) explains how its per-window outputs fit into C-Play playback.

And images, either as primary sources, backgrounds or overlays, see:
 - [Image file guide](/media/images)

 Both video and images can be mapped onto physical objects in multiple ways, see:
 - [Video & Image Mapping Modes](/media/mapping)

 Audio can be loaded without video, but is usually combined inside the video or as adjacent files. See:
  - [Audio file guide](/media/audio)


## C-Play file structures

You can save a media bundle, based on the content specified above, to make C-Play load everything correctly from one file. See this guide to learn how to make these:
 - [CPlayfile](/media/cplayfile)

 Several synchronized videos, each with its own per-node files and mapping (for example left/right eye views), can be combined into one composition, see:
 - [CPlayMulti](/media/cplaymulti)

 Also, multiple cplayfiles can be ordered in a playlist, through this guide:
 - [CPlaylist](/media/cplaylist)

## Presentations and layers

- [Render order and layers](/media/render-order) shows how the background, master layers, main video, slides and foreground fit together.
- [Build a presentation](/media/cplaypres) explains how to create slides and save a `.cplaypres` file.
- [Example dome presentation](/media/example-presentation) is ready to download and play.

Choose media, live sources, text, and automation actions with the [Layers and sources guide](/media/layers). Position, crop, apply post process effects, and choose which machines open a layer's source with the [Layer operations guide](/media/layer-operations).
