---
title: Background and foreground images
sidebar_position: 2
---

# Background and foreground images

The **background** is an image or solid color behind the main video and Master Back layers. The **foreground** is an image above every slide, including Master Front layers. A [video overlay](/media/cplayfile) belongs to one movie and fades with it below the slides.

See the [render order diagram and interactive example](/media/render-order) to try these controls. To change the background or foreground during playback, open [Settings → Configure → Images](/settings/image). Save only if you want to change the defaults for the next launch.

At runtime, you can choose to display or hide both the background and foreground in the UI header using the image visibility buttons: ![](/assets/icons/view-visible-lime.svg) (show) and ![](/assets/icons/view-hidden-crimson.svg) (hide). The combined states are indicated by ![](/assets/icons/layer-top.svg) (foreground visible), ![](/assets/icons/layer-bottom.svg) (background visible), and ![](/assets/icons/layer-visible-off.svg) (both hidden).

![Image control](/assets/ui/header_taskbar/image.png)

The bottom of this user interface has a *"On master"* setting, which indicates what media you want to show in the master compared to the nodes. This setting is useful when you, for instance, want to seek in the media file to a certain position, or load a new background, without showing the changes to the audience until you are ready to fade between background and media.

### Fading between background and media

Show the background, then use ![](/assets/icons/audio-volume-low.svg) **Fade down** in the header to reveal it behind the main video. Use ![](/assets/icons/audio-volume-high.svg) **Fade up** to bring the movie back. By default, Master Back layers fade in as the movie fades out. The foreground, Master Front and slide layers keep their own visibility.

![Visibility fading](/assets/ui/header_taskbar/visibility.png)

*Note: The media visibility is always automatically fading up when you press "Play" on your media.*
