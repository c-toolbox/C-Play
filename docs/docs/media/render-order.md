---
title: Render order and layers
sidebar_position: 8.25
---

import LayerPreview from '@site/src/components/LayerPreview';

# Render order and layers

C-Play draws the **background first** and the **foreground last**. Where two images overlap, the one higher in the diagram covers the one below it. Transparent areas let the lower image show through.

![From bottom to top, C-Play draws the background, Master Back layers, main video and its overlay, slide layers, Master Front layers, then the foreground image.](/assets/diagrams/render-order.svg)

Read the numbers from **1** at the bottom to **6** at the top. The master 3D view and the nodes use this same order. You can leave any group empty.

## Try the render order

1. Move **Main video** to 100% to see the movie cover the sky and constellation. Move it to 0% to reveal them again. The logo, title and frame stay in place.
2. Click **Swap rows** to put the opaque yellow banner above the title. Swap back to make the title readable.
3. Use the checkboxes to hide each part of the scene and see what remains underneath.

<LayerPreview />

## Where should I put my content?

| Position in the diagram | What to put there |
| --- | --- |
| **1 · Background** | Choose a sky image or solid color in [Image settings](/settings/image) for the backdrop of the whole show. |
| **2 · Master Back** | Add the constellation to the Master slide and leave it set to **Back** so it returns when the movie fades out. |
| **3 · Main video** | Use **Open file** or the playlist for a movie that plays independently of slide changes. A [video overlay](/media/cplayfile) sits directly over that movie, follows its fade and stays below the slides. |
| **4 · Slide layers** | For a title and banner, add a Text layer above an Image layer on a regular slide. A Video layer added here also sits above the main video. |
| **5 · Master Front** | Add a logo to the Master slide and choose **Front** to keep it above every slide. |
| **6 · Foreground image** | Choose a frame in [Image settings](/settings/image). It can cover even the logo, so use a transparent center to leave the show visible. |

## Which layer wins when slides overlap?

The **Slides** list sets the playback sequence. The **Layers** list sets the order within a slide. Move a layer up to bring it forward or down to put it behind another layer. The top row draws last.

When you trigger a slide, its layers appear above any layers still fading out from other slides. If you [keep a layer visible across slides](/media/cplaypres#layers-kept-from-earlier-slides), it appears as a reference in the new slide. Move that reference to change its position in this slide's list without changing the original slide's order.

The **Master** slide stays available across slide changes. C-Play separates its layers into **Front** and **Back** before applying row order within each group. Moving a Back layer to the top of the list still leaves it behind the main video. To put it above the slides, [change it to Front](/media/cplaypres#marking-master-layers-as-front-or-back).

## What happens when the main video fades?

By default, Master Back layers fade in as you [fade the main video out](/playback/images#fading-between-background-and-media). At 40% media visibility, each Back layer is set to 60% of its maximum visibility. The video still draws over it. Master Front and regular slide layers keep their own visibility.

At **100% media visibility**, C-Play skips Master Back layers even if you turn off automatic fading in [Presentation settings](/settings/presentation#master-control). It also skips the background unless the main video uses **Plane** mapping. With Plane mapping, the background can still fill the space around the video.

If a layer is missing, check its visibility and make sure its slide is enabled. If it appears in the master preview but is missing on a node, check [Sync and node sources](/media/layer-operations#master-and-node-sources). The **Master slide** controls stacking, while **Sync** controls where a layer appears.
