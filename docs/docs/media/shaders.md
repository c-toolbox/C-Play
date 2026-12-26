---
title: Shaders
sidebar_position: 9.5
---

# Shader layers

*C-Play v2.5 and newer.*

A Shader layer draws a picture with a small program that runs on the graphics card, instead of playing a file. Use it for moving backgrounds, skies, test patterns and other graphics that should be sharp at any size, run without end and change with a few settings during the show.

Every machine draws the picture itself, from the same time and settings, so all nodes show the same thing without any video being streamed. The nodes do not need the shader file: the master sends it.

## Add a shader

1. Click **Add new layer** and choose **Shader**. You can also drag a shader file into the layers list.
2. Select the shader file. The file dialog starts in `data/shaders`, with the [shaders that come with C-Play](#shaders-that-come-with-c-play).
3. Choose the mapping. A shader made for domes fills a **Dome** or **Sphere** correctly in every direction. On a **Plane** it shows the view straight ahead.

## Shaders that come with C-Play

These are in `data/shaders`. All of them are made for domes and have no seams on a dome, a sphere or a plane. The pictures show the whole dome with the front at the bottom.

### Space

| Picture | File | What it shows |
| --- | --- | --- |
| <img src={require('@site/static/assets/shaders/starfield.webp').default} alt="starfield" width="150" style={{maxWidth: 'none'}} loading="lazy" /> | `starfield.fs` | Twinkling stars that turn around the celestial pole |
| <img src={require('@site/static/assets/shaders/milky_way.webp').default} alt="milky_way" width="150" style={{maxWidth: 'none'}} loading="lazy" /> | `milky_way.fs` | The Milky Way with dust lanes and stars. Choose where its brightest part is |
| <img src={require('@site/static/assets/shaders/nebula.webp').default} alt="nebula" width="150" style={{maxWidth: 'none'}} loading="lazy" /> | `nebula.fs` | Glowing clouds of gas all around, in two colors |
| <img src={require('@site/static/assets/shaders/star_travel.webp').default} alt="star_travel" width="150" style={{maxWidth: 'none'}} loading="lazy" /> | `star_travel.fs` | A flight through the stars, towards any point of the dome |
| <img src={require('@site/static/assets/shaders/meteor_shower.webp').default} alt="meteor_shower" width="150" style={{maxWidth: 'none'}} loading="lazy" /> | `meteor_shower.fs` | Meteors from one point of the sky, and a large one with the **Fireball** button. *Transparent* |
| <img src={require('@site/static/assets/shaders/black_hole.webp').default} alt="black_hole" width="150" style={{maxWidth: 'none'}} loading="lazy" /> | `black_hole.fs` | A black hole that bends the light of its disk and of the stars |
| <img src={require('@site/static/assets/shaders/gas_giant.webp').default} alt="gas_giant" width="150" style={{maxWidth: 'none'}} loading="lazy" /> | `gas_giant.fs` | A planet with bands of clouds and a ring |

### Sky and nature

| Picture | File | What it shows |
| --- | --- | --- |
| <img src={require('@site/static/assets/shaders/aurora.webp').default} alt="aurora" width="150" style={{maxWidth: 'none'}} loading="lazy" /> | `aurora.fs` | Northern lights. The heaviest of these: lower its **Quality** if the frame rate suffers. *Transparent* |
| <img src={require('@site/static/assets/shaders/sky_gradient.webp').default} alt="sky_gradient" width="150" style={{maxWidth: 'none'}} loading="lazy" /> | `sky_gradient.fs` | A calm sky with a glow in one direction |
| <img src={require('@site/static/assets/shaders/clouds.webp').default} alt="clouds" width="150" style={{maxWidth: 'none'}} loading="lazy" /> | `clouds.fs` | Drifting clouds, from a clear day to a red evening. Use a low brightness where a light dome would disturb |
| <img src={require('@site/static/assets/shaders/underwater.webp').default} alt="underwater" width="150" style={{maxWidth: 'none'}} loading="lazy" /> | `underwater.fs` | Below the surface of the sea, with beams of sunlight |
| <img src={require('@site/static/assets/shaders/snowfall.webp').default} alt="snowfall" width="150" style={{maxWidth: 'none'}} loading="lazy" /> | `snowfall.fs` | Snow all around the audience, with wind. *Transparent* |
| <img src={require('@site/static/assets/shaders/fireworks.webp').default} alt="fireworks" width="150" style={{maxWidth: 'none'}} loading="lazy" /> | `fireworks.fs` | Fireworks over the horizon, and a large one with the **Launch** button. *Transparent* |

### Patterns

| Picture | File | What it shows |
| --- | --- | --- |
| <img src={require('@site/static/assets/shaders/color_flow.webp').default} alt="color_flow" width="150" style={{maxWidth: 'none'}} loading="lazy" /> | `color_flow.fs` | Soft colors that flow into each other, for the time before the show or behind titles |
| <img src={require('@site/static/assets/shaders/kaleidoscope.webp').default} alt="kaleidoscope" width="150" style={{maxWidth: 'none'}} loading="lazy" /> | `kaleidoscope.fs` | A changing pattern around the zenith or another point |
| <img src={require('@site/static/assets/shaders/tunnel.webp').default} alt="tunnel" width="150" style={{maxWidth: 'none'}} loading="lazy" /> | `tunnel.fs` | A flight through a glowing tunnel. Keep the speed low: it can make people dizzy |
| <img src={require('@site/static/assets/shaders/geodesic.webp').default} alt="geodesic" width="150" style={{maxWidth: 'none'}} loading="lazy" /> | `geodesic.fs` | The triangles of a geodesic dome, and a ring of light with the **Pulse** button |
| <img src={require('@site/static/assets/shaders/stained_glass.webp').default} alt="stained_glass" width="150" style={{maxWidth: 'none'}} loading="lazy" /> | `stained_glass.fs` | Pieces of colored glass with light moving behind them |
| <img src={require('@site/static/assets/shaders/ripples.webp').default} alt="ripples" width="150" style={{maxWidth: 'none'}} loading="lazy" /> | `ripples.fs` | Rings that spread from a point, and one more with the **Ripple** button |

### Tools

| Picture | File | What it shows |
| --- | --- | --- |
| <img src={require('@site/static/assets/shaders/cardinal_points.webp').default} alt="cardinal_points" width="150" style={{maxWidth: 'none'}} loading="lazy" /> | `cardinal_points.fs` | The letters of north, east, south and west along the horizon, in English, Swedish or German. *Transparent* |
| <img src={require('@site/static/assets/shaders/direction_grid.webp').default} alt="direction_grid" width="150" style={{maxWidth: 'none'}} loading="lazy" /> | `direction_grid.fs` | Azimuth and elevation lines, for checking where a picture lands |
| <img src={require('@site/static/assets/shaders/color_check.webp').default} alt="color_check" width="150" style={{maxWidth: 'none'}} loading="lazy" /> | `color_check.fs` | Gray steps, colors and even surfaces, for comparing and blending projectors |

### Combine them

The ones marked *Transparent* let the layers below show through. Place them over another shader, a photo or a video: for example `meteor_shower.fs` or `aurora.fs` over `milky_way.fs`, `snowfall.fs` over a panorama, and `cardinal_points.fs` over any sky. Turn off their **Transparent background** parameter, where there is one, to use them alone on black.

Every shader is drawn by every machine, so each layer adds to the work of the graphics card. To make your own version, copy a file to another name and change it there: an update of C-Play replaces the files in `data/shaders`.

## Settings in Inspect view

The panel at the right of the preview belongs to the shader. The **Shader** button in the toolbar hides it.

* **Pause**, **Restart** and **Reload** — Hold the time, start from time 0, or read the file again.
* **Speed** — How fast the time runs. **Restart when shown** starts from time 0 each time the layer is shown; when it is off, the time keeps running while the layer is hidden.
* **Size** — The size of the picture in pixels. It follows the mapping until you change it: 2048 × 2048 for a dome, 4096 × 2048 for a sphere (EQR), 3072 × 2048 for a sphere (EAC) and 1920 × 1080 otherwise. A larger picture is sharper but takes more of the graphics card on every machine.
* **Parameters** — One control for each setting the shader has. The nodes follow while you drag. The button next to the heading sets them back to the values in the file.

The presentation file keeps the size, speed and parameters. Whether the time is paused is not saved.

While a shader is being edited, C-Play reads the file again each time it is saved. If it then has a mistake, the last working version stays on screen and the preview shows what is wrong, with the line number.

:::tip
A heavy shader can take a moment to prepare the first time. Turn on **Pre-load layers** for the presentation so that this happens before the slide is shown, and check the frame rate on the nodes with the real size.
:::

## Which shaders work

C-Play reads [ISF](https://isf.video) files (*Interactive Shader Format*, `.fs` or `.isf`), the format many VJ and media tools use. A plain GLSL fragment shader with a `main()` function works too, without parameters.

| ISF input | Control |
| --- | --- |
| `float` | Slider and number |
| `bool` | Checkbox |
| `long` | List, or a number when it has a range instead of `VALUES` |
| `color` | Color with transparency |
| `point2D` | Two numbers, in pixels when the file gives no range |
| `event` | Button |

ISF shaders are written in an older version of GLSL. C-Play adapts them, but the graphics driver can still reject some; the message tells the line to change.

These are not supported yet:

* Inputs of the types `image`, `audio` and `audioFFT`, and `IMPORTED` images
* Several `PASSES`, and buffers that keep earlier frames
* Files that need their own vertex shader (`.vs`)
* Shaders copied from Shadertoy (`mainImage`), which first have to be converted to ISF
* Stereoscopic pictures: both eyes see the same one

## Write a shader for a dome

Most shaders draw a flat picture, which looks stretched on a dome. A shader that uses **`cplay_direction`** instead of the position in the picture is right everywhere, whichever mapping the layer has:

```glsl
/*{
    "DESCRIPTION": "Horizontal bands that move upwards",
    "INPUTS": [
        { "NAME": "bands", "TYPE": "float", "MIN": 1, "MAX": 40, "DEFAULT": 12 },
        { "NAME": "tint", "TYPE": "color", "DEFAULT": [0.2, 0.6, 1.0, 1.0] }
    ]
}*/
void main() {
    vec3 d = cplay_direction;
    float elevation = asin(clamp(d.y, -1.0, 1.0));
    float light = 0.5 + 0.5 * sin(elevation * bands - TIME);
    gl_FragColor = vec4(tint.rgb * light, tint.a);
}
```

| Name | Value |
| --- | --- |
| `cplay_direction` | `vec3` of length 1, from the center of the dome to the pixel. **y** is up to the zenith, **−z** the front and **x** to the right, before the layer is rotated |
| `cplay_since_NAME` | Seconds since the `event` input *NAME* was triggered, and a very large number before that. Use it for something that goes on after the button was pressed |
| `CPLAY` | Defined in C-Play. Use `#ifdef CPLAY` to keep a shader working in other ISF programs |

The names of ISF work as usual: `TIME`, `TIMEDELTA`, `FRAMEINDEX`, `DATE`, `RENDERSIZE`, `PASSINDEX` and `isf_FragNormCoord`. `TIME` and `DATE` come from the master. `FRAMEINDEX` counts 60 frames per second of `TIME`, so that it is the same on all nodes.

:::note
Use only `TIME`, `DATE` and the parameters for things that move. Random numbers should be calculated from the direction or the pixel, not from anything that differs between machines, or the nodes will not match where they overlap.
:::

## In the presentation file

| Field | Meaning |
| --- | --- |
| `path` | The shader file, relative to the presentation when possible |
| `width`, `height` | Size of the picture |
| `shaderSpeed` | Speed of the time |
| `shaderRestart` | Restart when shown |
| `shaderInputs` | The parameters that differ from the values in the shader file, by name. A color or point is a list of numbers |

C-Play versions before 2.5 skip Shader layers. The master and the nodes need the same version.
