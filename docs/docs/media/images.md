---
title: Image files
sidebar_position: 2
---

# Image files in C-Play

Use **Open file** to show an image in the main player. You can map it to a grid and set its stereoscopic mode just like a [video file](/media/video).

For an image that accompanies other media, choose where it belongs in the [render order](/media/render-order).

* **Background** sits behind Master Back layers and the main video. Use it for a backdrop that appears when you fade the movie out.
* **Video overlay** sits directly over one movie and fades with it. For example, put a static map over an ocean flow field. Match the video's grid and stereoscopic layout and save the overlay in a [`.cplayfile`](/media/cplayfile).
* **Image layer** belongs to a [slide or the Master slide](/media/cplaypres#render-order). Use one for a slide illustration or a logo that stays above every slide.
* **Foreground** sits above all slides and Master Front layers. Use a frame with a transparent center to leave the underlying content visible.

Use the [background and foreground controls](/playback/images) to show or hide those two images independently during playback.
