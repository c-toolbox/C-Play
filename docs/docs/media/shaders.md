---
title: Shaders
sidebar_position: 9.5
---

# Shader layers

*C-Play v2.5 and newer.*

A Shader layer draws a picture with a small program that runs on the graphics card, instead of playing a file. Use it for moving backgrounds, skies, test patterns and other graphics that should be sharp at any size, run without end and change with a few settings during the show.

A Shader layer can also be an [effect on other layers](#use-a-shader-as-an-effect), such as a blur over a video, and it can [follow the sound](#follow-the-sound) that the master plays.

Every machine draws the picture itself, from the same time and settings, so all nodes show the same thing without any video being streamed. The nodes do not need the shader file: the master sends it.

## Add a shader

1. Click **Add new layer** and choose **Shader**. You can also drag a shader file into the layers list.
2. Click **Browse** to [choose a shader by its picture](#choose-a-shader-by-its-picture). The button beside it selects a file instead.
3. Choose the mapping. A shader made for domes fills a **Dome** or **Sphere** correctly in every direction. On a **Plane** it shows the view straight ahead.

### Choose a shader by its picture

<img src={require('@site/static/assets/shaders/browser.webp').default} alt="The Choose a Shader window, with a picture of each shader and a moving preview of the selected one" width="760" loading="lazy" />

The **Choose a Shader** window shows a picture of every shader. The selected one moves at the right, on your computer only: nothing changes on the nodes until you click **Use This Shader**, press Enter or double-click a picture. The arrow keys select another one.

* **Find** a shader by a word in its name or description, or choose a kind, such as **Seamless loops** or **Effects on other layers**.
* **The round pictures** are shaders for a dome, with the front at the bottom. A square one is a flat picture. Effects are shown on an example picture, and those that follow the sound with example music that you do not hear.
* **Shaders of your own:** click **+** to add a folder, with its subfolders. C-Play remembers it. A shader that cannot be used is listed with the reason.

To give a layer another shader later, click **Change Shader** at the top of its panel in Inspect view. The layer keeps its place, mapping and size, and the parameters start from the values of the new shader.

## Shaders that come with C-Play

These are in `data/shaders`. All of them are made for domes and have no seams on a dome, a sphere or a plane. The pictures show the whole dome with the front at the bottom.

### Space

| Picture | File | What it shows |
| --- | --- | --- |
| <img src={require('@site/static/assets/shaders/starfield.webp').default} alt="starfield" width="150" style={{maxWidth: 'none'}} loading="lazy" /> | `starfield.fs` | Twinkling stars that turn around the celestial pole |
| <img src={require('@site/static/assets/shaders/milky_way.webp').default} alt="milky_way" width="150" style={{maxWidth: 'none'}} loading="lazy" /> | `milky_way.fs` | The Milky Way with dust lanes and stars. Choose where its brightest part is |
| <img src={require('@site/static/assets/shaders/nebula.webp').default} alt="nebula" width="150" style={{maxWidth: 'none'}} loading="lazy" /> | `nebula.fs` | Glowing clouds of gas all around, in two colors |
| <img src={require('@site/static/assets/shaders/star_travel.webp').default} alt="star_travel" width="150" style={{maxWidth: 'none'}} loading="lazy" /> | `star_travel.fs` | A flight through the stars, towards any point of the dome |
| <img src={require('@site/static/assets/shaders/meteor_shower.webp').default} alt="meteor_shower" width="150" style={{maxWidth: 'none'}} loading="lazy" /> | `meteor_shower.fs` | Meteors from one point of the sky that flare up, change color and leave a glowing trace, and a very bright one with the **Fireball** button. *Transparent* |
| <img src={require('@site/static/assets/shaders/meteor_night.webp').default} alt="meteor_night" width="150" style={{maxWidth: 'none'}} loading="lazy" /> | `meteor_night.fs` | A clear night by a mountain lake during a meteor shower, with the Milky Way and stars that twinkle. The lake mirrors it all. Press **Fireball** for a very bright meteor that leaves a glowing trace |
| <img src={require('@site/static/assets/shaders/black_hole.webp').default} alt="black_hole" width="150" style={{maxWidth: 'none'}} loading="lazy" /> | `black_hole.fs` | A black hole that bends the light of its disk and of the stars |
| <img src={require('@site/static/assets/shaders/gas_giant.webp').default} alt="gas_giant" width="150" style={{maxWidth: 'none'}} loading="lazy" /> | `gas_giant.fs` | A planet with bands of clouds and a ring |

### Sky and nature

| Picture | File | What it shows |
| --- | --- | --- |
| <img src={require('@site/static/assets/shaders/aurora.webp').default} alt="aurora" width="150" style={{maxWidth: 'none'}} loading="lazy" /> | `aurora.fs` | Northern lights as winding curtains. Lower its **Quality** if the frame rate suffers. *Transparent* |
| <img src={require('@site/static/assets/shaders/aurora_storm.webp').default} alt="aurora_storm" width="150" style={{maxWidth: 'none'}} loading="lazy" /> | `aurora_storm.fs` | A strong aurora seen from right below, with rays that meet overhead. It takes as much of the graphics card as `aurora.fs`, and has the same **Quality**. *Transparent* |
| <img src={require('@site/static/assets/shaders/day_and_night.webp').default} alt="day_and_night" width="150" style={{maxWidth: 'none'}} loading="lazy" /> | `day_and_night.fs` | A whole day in one loop: sunrise, sunset, turning stars and a full moon |
| <img src={require('@site/static/assets/shaders/sky_gradient.webp').default} alt="sky_gradient" width="150" style={{maxWidth: 'none'}} loading="lazy" /> | `sky_gradient.fs` | A calm sky with a glow in one direction |
| <img src={require('@site/static/assets/shaders/clouds.webp').default} alt="clouds" width="150" style={{maxWidth: 'none'}} loading="lazy" /> | `clouds.fs` | Drifting clouds, from a clear day to a red evening. Use a low brightness where a light dome would disturb |
| <img src={require('@site/static/assets/shaders/above_the_clouds.webp').default} alt="above_the_clouds" width="150" style={{maxWidth: 'none'}} loading="lazy" /> | `above_the_clouds.fs` | A flight over a sea of clouds at sunset, past towers in the last light. Move the sun for daylight or dusk, and lower **Clouds** to see the sea through the gaps. Heavy for the graphics card: lower **Quality** if the frame rate suffers |
| <img src={require('@site/static/assets/shaders/snowfall.webp').default} alt="snowfall" width="150" style={{maxWidth: 'none'}} loading="lazy" /> | `snowfall.fs` | Snow all around the audience, with wind. *Transparent* |
| <img src={require('@site/static/assets/shaders/noctilucent_clouds.webp').default} alt="noctilucent_clouds" width="150" style={{maxWidth: 'none'}} loading="lazy" /> | `noctilucent_clouds.fs` | Silver-blue clouds that shine in the summer night, with fine waves in them |
| <img src={require('@site/static/assets/shaders/rainbow.webp').default} alt="rainbow" width="150" style={{maxWidth: 'none'}} loading="lazy" /> | `rainbow.fs` | A double rainbow after rain, with the sun behind the audience |
| <img src={require('@site/static/assets/shaders/sun_halo.webp').default} alt="sun_halo" width="150" style={{maxWidth: 'none'}} loading="lazy" /> | `sun_halo.fs` | The sun with all the rings and arcs that ice crystals make. **Day to moonlit night** turns it into the moon |
| <img src={require('@site/static/assets/shaders/solar_eclipse.webp').default} alt="solar_eclipse" width="150" style={{maxWidth: 'none'}} loading="lazy" /> | `solar_eclipse.fs` | The moon covers the sun: the corona appears, with stars and a red horizon all around |
| <img src={require('@site/static/assets/shaders/thunderstorm.webp').default} alt="thunderstorm" width="150" style={{maxWidth: 'none'}} loading="lazy" /> | `thunderstorm.fs` | Dark clouds with lightning, and a strike in front with the **Lightning** button. See the [warning about flashes](#flashes) |
| <img src={require('@site/static/assets/shaders/fireworks.webp').default} alt="fireworks" width="150" style={{maxWidth: 'none'}} loading="lazy" /> | `fireworks.fs` | Fireworks over the horizon, and a large one with the **Launch** button. *Transparent* |

### Water

| Picture | File | What it shows |
| --- | --- | --- |
| <img src={require('@site/static/assets/shaders/open_sea.webp').default} alt="open_sea" width="150" style={{maxWidth: 'none'}} loading="lazy" /> | `open_sea.fs` | The open sea at sunset, seen from a ship, with a path of glitter below the sun. Move the sun for daylight or dusk |
| <img src={require('@site/static/assets/shaders/under_the_surface.webp').default} alt="under_the_surface" width="150" style={{maxWidth: 'none'}} loading="lazy" /> | `under_the_surface.fs` | A few meters below the surface, looking up. All of the sky fits into a round window, as in real water, and rays of light move around it |
| <img src={require('@site/static/assets/shaders/underwater.webp').default} alt="underwater" width="150" style={{maxWidth: 'none'}} loading="lazy" /> | `underwater.fs` | Below the surface of the sea, with beams of sunlight |
| <img src={require('@site/static/assets/shaders/soap_bubble.webp').default} alt="soap_bubble" width="150" style={{maxWidth: 'none'}} loading="lazy" /> | `soap_bubble.fs` | The dome as a huge soap bubble around the audience, with colors that flow in whirls. **Pop** bursts it, and a new one closes a few seconds later. *Transparent* |
| <img src={require('@site/static/assets/shaders/bubbles.webp').default} alt="bubbles" width="150" style={{maxWidth: 'none'}} loading="lazy" /> | `bubbles.fs` | Soap bubbles that rise around the audience, sway in the wind and burst. Sky, ground and sun mirror in them. *Transparent* |

### Fire

| Picture | File | What it shows |
| --- | --- | --- |
| <img src={require('@site/static/assets/shaders/burning_dome.webp').default} alt="burning_dome" width="150" style={{maxWidth: 'none'}} loading="lazy" /> | `burning_dome.fs` | The dome itself burns: flames climb from the horizon on all sides, over panels with glowing cracks. **Height of the flames** goes from a low ring of fire to the whole dome. **Fire** changes its color |
| <img src={require('@site/static/assets/shaders/embers.webp').default} alt="embers" width="150" style={{maxWidth: 'none'}} loading="lazy" /> | `embers.fs` | Glowing sparks that rise all around the audience. *Transparent* |

### Patterns

| Picture | File | What it shows |
| --- | --- | --- |
| <img src={require('@site/static/assets/shaders/color_flow.webp').default} alt="color_flow" width="150" style={{maxWidth: 'none'}} loading="lazy" /> | `color_flow.fs` | Soft colors that flow into each other, for the time before the show or behind titles |
| <img src={require('@site/static/assets/shaders/kaleidoscope.webp').default} alt="kaleidoscope" width="150" style={{maxWidth: 'none'}} loading="lazy" /> | `kaleidoscope.fs` | A changing pattern around the zenith or another point |
| <img src={require('@site/static/assets/shaders/tunnel.webp').default} alt="tunnel" width="150" style={{maxWidth: 'none'}} loading="lazy" /> | `tunnel.fs` | A flight through a glowing tunnel. Keep the speed low: it can make people dizzy |
| <img src={require('@site/static/assets/shaders/geodesic.webp').default} alt="geodesic" width="150" style={{maxWidth: 'none'}} loading="lazy" /> | `geodesic.fs` | The triangles of a geodesic dome, and a ring of light with the **Pulse** button |
| <img src={require('@site/static/assets/shaders/stained_glass.webp').default} alt="stained_glass" width="150" style={{maxWidth: 'none'}} loading="lazy" /> | `stained_glass.fs` | Pieces of colored glass with light moving behind them |
| <img src={require('@site/static/assets/shaders/ripples.webp').default} alt="ripples" width="150" style={{maxWidth: 'none'}} loading="lazy" /> | `ripples.fs` | Rings that spread from a point, and one more with the **Ripple** button |

### With the sound

These need sound from the master, see [Follow the sound](#follow-the-sound).

| Picture | File | What it shows |
| --- | --- | --- |
| <img src={require('@site/static/assets/shaders/sound_spectrum.webp').default} alt="sound_spectrum" width="150" style={{maxWidth: 'none'}} loading="lazy" /> | `sound_spectrum.fs` | The spectrum as bars that stand on the horizon. *Transparent* |
| <img src={require('@site/static/assets/shaders/sound_waveform.webp').default} alt="sound_waveform" width="150" style={{maxWidth: 'none'}} loading="lazy" /> | `sound_waveform.fs` | The waveform as a glowing line around the dome. *Transparent* |
| <img src={require('@site/static/assets/shaders/sound_lights.webp').default} alt="sound_lights" width="150" style={{maxWidth: 'none'}} loading="lazy" /> | `sound_lights.fs` | Lights that rise from the horizon with the bass, the mid and the treble, and flash on the beat. *Transparent* |

### Effects

These change the picture of other layers, see [Use a shader as an effect](#use-a-shader-as-an-effect). The pictures show them on `stained_glass.fs`, the last three on `above_the_clouds.fs`.

| Picture | File | What it shows |
| --- | --- | --- |
| <img src={require('@site/static/assets/shaders/effect_blur.webp').default} alt="effect_blur" width="150" style={{maxWidth: 'none'}} loading="lazy" /> | `effect_blur.fs` | Softens the picture |
| <img src={require('@site/static/assets/shaders/effect_glow.webp').default} alt="effect_glow" width="150" style={{maxWidth: 'none'}} loading="lazy" /> | `effect_glow.fs` | Lets the bright parts shine |
| <img src={require('@site/static/assets/shaders/effect_color.webp').default} alt="effect_color" width="150" style={{maxWidth: 'none'}} loading="lazy" /> | `effect_color.fs` | Brightness, contrast, saturation, hue and tint, and a darker edge |
| <img src={require('@site/static/assets/shaders/effect_edges.webp').default} alt="effect_edges" width="150" style={{maxWidth: 'none'}} loading="lazy" /> | `effect_edges.fs` | Draws the outlines as glowing lines, alone or over the picture |
| <img src={require('@site/static/assets/shaders/effect_kaleidoscope.webp').default} alt="effect_kaleidoscope" width="150" style={{maxWidth: 'none'}} loading="lazy" /> | `effect_kaleidoscope.fs` | Repeats a slice of the picture around a point, mirrored |
| <img src={require('@site/static/assets/shaders/effect_pixelate.webp').default} alt="effect_pixelate" width="150" style={{maxWidth: 'none'}} loading="lazy" /> | `effect_pixelate.fs` | Shows the picture in large tiles |
| <img src={require('@site/static/assets/shaders/effect_swirl.webp').default} alt="effect_swirl" width="150" style={{maxWidth: 'none'}} loading="lazy" /> | `effect_swirl.fs` | Twists the picture around a point |
| <img src={require('@site/static/assets/shaders/effect_waves.webp').default} alt="effect_waves" width="150" style={{maxWidth: 'none'}} loading="lazy" /> | `effect_waves.fs` | Lets the picture sway as if it were seen through water |
| <img src={require('@site/static/assets/shaders/effect_ripple.webp').default} alt="effect_ripple" width="150" style={{maxWidth: 'none'}} loading="lazy" /> | `effect_ripple.fs` | A wave that runs through the picture with the **Ripple** button, or on each beat |
| <img src={require('@site/static/assets/shaders/effect_glitch.webp').default} alt="effect_glitch" width="150" style={{maxWidth: 'none'}} loading="lazy" /> | `effect_glitch.fs` | Disturbs the picture as on a broken screen |
| <img src={require('@site/static/assets/shaders/effect_pulse.webp').default} alt="effect_pulse" width="150" style={{maxWidth: 'none'}} loading="lazy" /> | `effect_pulse.fs` | The picture zooms with the bass, turns with the mid and lights up on the beat. *Follows the sound* |
| <img src={require('@site/static/assets/shaders/effect_soap_bubble.webp').default} alt="effect_soap_bubble" width="150" style={{maxWidth: 'none'}} loading="lazy" /> | `effect_soap_bubble.fs` | The picture seen from inside a huge soap bubble, which **Pop** bursts |
| <img src={require('@site/static/assets/shaders/effect_bubbles.webp').default} alt="effect_bubbles" width="150" style={{maxWidth: 'none'}} loading="lazy" /> | `effect_bubbles.fs` | Soap bubbles that rise through the picture, which mirrors in each of them |
| <img src={require('@site/static/assets/shaders/effect_rain.webp').default} alt="effect_rain" width="150" style={{maxWidth: 'none'}} loading="lazy" /> | `effect_rain.fs` | Rain on a dome of glass in front of the picture. Each drop shows it upside down, and large ones run down and leave a clear track |

### Tools

| Picture | File | What it shows |
| --- | --- | --- |
| <img src={require('@site/static/assets/shaders/cardinal_points.webp').default} alt="cardinal_points" width="150" style={{maxWidth: 'none'}} loading="lazy" /> | `cardinal_points.fs` | The letters of north, east, south and west along the horizon, in English, Swedish or German. *Transparent* |
| <img src={require('@site/static/assets/shaders/direction_grid.webp').default} alt="direction_grid" width="150" style={{maxWidth: 'none'}} loading="lazy" /> | `direction_grid.fs` | Azimuth and elevation lines, for checking where a picture lands |
| <img src={require('@site/static/assets/shaders/color_check.webp').default} alt="color_check" width="150" style={{maxWidth: 'none'}} loading="lazy" /> | `color_check.fs` | Gray steps, colors and even surfaces, for comparing and blending projectors |

### Combine them

The ones marked *Transparent* let the layers below show through. Place them over another shader, a photo or a video: for example `meteor_shower.fs` or `aurora.fs` over `milky_way.fs`, `snowfall.fs` or `embers.fs` over a panorama, and `cardinal_points.fs` over any sky. Turn off their **Transparent background** parameter, where there is one, to use them alone on black. For soap bubbles in front of a picture, `effect_bubbles.fs` and `effect_soap_bubble.fs` look more real than the transparent ones, because the picture mirrors in them.

Every shader is drawn by every machine, so each layer adds to the work of the graphics card. To make your own version, copy a file to another name and change it there: an update of C-Play replaces the files in `data/shaders`.

### Flashes

:::warning
Flashing light that fills a dome can harm people with photosensitive epilepsy. Tell the audience before a show with lightning or other flashes, and try it at the real brightness first.
:::

The lightning in `thunderstorm.fs` swells and fades, and strikes at least two seconds apart. Even with the most lightning, no place in the picture flashes more than twice in a second at the normal brightness. Pressing **Lightning** again and again adds more. Set **Lightning: amount** to 0 for clouds only.

**Fireball** in the meteor shaders and **Pop** in the soap bubbles change the light of a large part of the dome once. Do not press them many times in a row.

## Loops

The shaders under [Space](#space), [Sky and nature](#sky-and-nature), [Water](#water), [Fire](#fire) and [Patterns](#patterns) always move, and they repeat without a seam: the end leads into the beginning with no jump or pause. You can leave one running for as long as you like.

* **Loop (seconds)** is the time until the picture is the same again. Clouds, snow, light and colors keep about the same speed in a shorter or longer loop. They change a little, so that everything is back in its place at the end.
* **Turns in a loop** is how many whole turns the picture makes in that time, and in which direction. 0 holds it still. A shorter loop makes the same turns faster: one turn in 120 seconds is 3 degrees per second, which already is a lot when it fills a dome.
* The **Speed** of the layer changes the loop too: at half the speed it takes twice as long.

Buttons such as **Launch** work at any time and do not disturb the loop. Effects, shaders that follow the sound and the tools have no loop of their own, as they follow the layers they change or the music. Only the effects with soap bubbles and rain move by themselves, and they loop as well.

## Use a shader as an effect

An effect changes the picture of other layers in the same slide: images, videos, streams, cameras, text and other shaders. The layers keep their place, size, grid, stereo mode and fades. Only what is in the picture changes.

Every layer also has its own [post process effects](/media/layer-operations#post-process-effects), which need no Shader layer. They come after the shaders. Use those for simple changes, and a shader for the rest or to change several layers at once.

1. Add a Shader layer with one of the [effects](#effects), such as `effect_blur.fs`, to the slide with the layers to change.
2. In Inspect view, tick the layers under **Effect on**.
3. Show the Shader layer. Its **visibility is the strength** of the effect: 0 % leaves the pictures as they are, and a fade brings the effect in slowly.

A shader that makes its own picture can be used in the same way: set **Use as** to **Effect on other layers**, and it is drawn over the picture of each layer you tick. Snow then falls only within a photo on a plane, for example.

* **Several effects on one layer** work one after the other, the lowest in the layers list first.
* **Detail** is the size of the picture that the effect makes. **Half the size** or **A quarter of the size** takes less of the graphics card, and is hardly seen on a blur or a glow.
* On a dome or a sphere, the effects that come with C-Play work in degrees around the audience, so they have no seams. On a plane they work on the flat picture.
* The effect and the layers it changes have to be in the same slide, or all in the master slide. The main video is not a layer. To change a video with an effect, add it as a [Video layer](/media/layers).

## Follow the sound

Shaders can move with the sound that the master plays. C-Play listens to everything it sends to its own sound device, from the main video as well as from layers, and sends the result to the nodes, so they all move together. Sound from other programs is not included.

Tick **Follow the sound** below a parameter in Inspect view, and choose:

* **The part of the sound** — **Level** is all of it, **Bass**, **Mid** and **Treble** are the low, middle and high tones, and **Beat** jumps up on each beat and then falls.
* **How far** a loud sound moves the parameter from its own value: to the right up, to the left down. 100 % is the whole range of the parameter.

A button, such as **Ripple** in `effect_ripple.fs`, has **On each beat** instead. While something in the shader follows the sound, the five meters in the panel show what C-Play hears.

The parts of the sound adapt to how loud the music is, so a quiet piece moves the picture as much as a loud one. Beats are found from sudden rises in the sound. Music with a clear drum works best, and calm music may give none.

:::note
Listening needs Windows 10 version 2004 or newer. On Linux it works only when C-Play plays through JACK. If C-Play cannot listen, the panel shows why.
:::

## Settings in Inspect view

The panel at the right of the preview belongs to the shader. The **Shader** button in the toolbar hides it.

* **Change Shader** — [Choose another one by its picture](#choose-a-shader-by-its-picture).
* **Pause**, **Restart** and **Reload** — Hold the time, start from time 0, or read the file again.
* **Use as** — A picture of its own, or an [effect on other layers](#use-a-shader-as-an-effect). Shaders that change a picture can only be effects.
* **Speed** — How fast the time runs. **Restart when shown** starts from time 0 each time the layer is shown; when it is off, the time keeps running while the layer is hidden.
* **Size** — The size of the picture in pixels. It follows the mapping until you change it: 2048 × 2048 for a dome, 4096 × 2048 for a sphere (EQR), 3072 × 2048 for a sphere (EAC) and 1920 × 1080 otherwise. A larger picture is sharper but takes more of the graphics card on every machine.
* **Parameters** — One control for each setting the shader has. The nodes follow while you drag. A parameter can also [follow the sound](#follow-the-sound). The button next to the heading sets them back to the values in the file.

The presentation file keeps the size, speed, parameters, the layers an effect changes, and what follows the sound. Whether the time is paused is not saved.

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
| `image` | None. The shader is an effect, and this is the picture of the layer it changes |
| `audio` | None. The waveform of the sound that the master plays |
| `audioFFT` | None. The spectrum of that sound |

ISF shaders are written in an older version of GLSL. C-Play adapts them, but the graphics driver can still reject some; the message tells the line to change.

These are not supported yet:

* More than one `image` input, and `IMPORTED` images
* Several `PASSES`, and buffers that keep earlier frames
* Files that need their own vertex shader (`.vs`)
* Shaders copied from Shadertoy (`mainImage`), which first have to be converted to ISF
* Stereoscopic pictures of its own: both eyes see the same one. An effect keeps the stereo of the layer it changes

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
| `cplay_directionAt(uv)` | The same for another position in the picture, 0 to 1 |
| `cplay_sound` | `vec4` with the level, bass, mid and treble of the sound that the master plays, 0 to 1 |
| `cplay_beat` | 1 on a beat, then falling to 0 |
| `CPLAY` | Defined in C-Play. Use `#ifdef CPLAY` to keep a shader working in other ISF programs |

The names of ISF work as usual: `TIME`, `TIMEDELTA`, `FRAMEINDEX`, `DATE`, `RENDERSIZE`, `PASSINDEX` and `isf_FragNormCoord`. `TIME` and `DATE` come from the master. `FRAMEINDEX` counts 60 frames per second of `TIME`, so that it is the same on all nodes.

### Make it loop

Give the shader a `float` input with the name **`loopSeconds`**. C-Play then starts `TIME` over after that many seconds, so the motion stays exact however long the show is, and lists the shader under **Seamless loops**. It is up to the shader to end where it began:

```glsl
/*{
    "DESCRIPTION": "Bands that move upwards and turn around the audience",
    "INPUTS": [
        { "NAME": "waves", "LABEL": "Waves in a loop", "TYPE": "long", "MIN": 0, "MAX": 50, "DEFAULT": 8 },
        { "NAME": "turns", "LABEL": "Turns in a loop", "TYPE": "long", "MIN": -5, "MAX": 5, "DEFAULT": 1 },
        { "NAME": "loopSeconds", "LABEL": "Loop (seconds)", "TYPE": "float", "MIN": 10, "MAX": 900, "DEFAULT": 120 }
    ]
}*/
const float TURN = 6.2831853;

void main() {
    vec3 d = cplay_direction;
    float phase = fract(TIME / loopSeconds); // from 0 to 1 in a loop
    float elevation = asin(clamp(d.y, -1.0, 1.0));
    float azimuth = atan(d.x, -d.z) + TURN * float(turns) * phase;
    float light = 0.5 + 0.5 * sin(elevation * 12.0 + sin(azimuth * 3.0) - TURN * float(waves) * phase);
    gl_FragColor = vec4(vec3(0.2, 0.6, 1.0) * light, 1.0);
}
```

* **Turns and waves:** use a whole number of them in a loop.
* **Noise:** move through it in a circle instead of along a line, for example `noise(d * 2.0 + r * vec3(sin(a), cos(a), 0.0))` with `a = TURN * phase`.
* **Things that fall or fly by:** move them by a whole number of cells, and let the same cells come again after that number.

For a picture of your own shader in the **Choose a Shader** window, save a square one as `previews/NAME.jpg` or `.png` beside `NAME.fs`. Without it, C-Play draws one.

### Write an effect

A shader with an `image` input is an effect. Read the picture with the functions of ISF, such as `IMG_THIS_PIXEL(inputImage)` and `IMG_NORM_PIXEL(inputImage, position)`. To move things evenly on a dome, change the direction and ask where it is in the picture:

```glsl
/*{
    "DESCRIPTION": "Turns the picture around the zenith, faster with the bass",
    "INPUTS": [
        { "NAME": "inputImage", "TYPE": "image" },
        { "NAME": "turn", "TYPE": "float", "MIN": -180, "MAX": 180, "DEFAULT": 20 }
    ]
}*/
void main() {
    float a = radians(turn) * (1.0 + cplay_sound.y);
    vec3 d = cplay_direction;
    d.xz = mat2(cos(a), sin(a), -sin(a), cos(a)) * d.xz;
    gl_FragColor = IMG_NORM_PIXEL(inputImage, cplay_uvAt(d));
}
```

| Name | Value |
| --- | --- |
| `cplay_uvAt(direction)` | Where a direction is in the picture, 0 to 1. The opposite of `cplay_directionAt(uv)` |
| `cplay_flat` | `true` when the layer is flat, such as on a plane, and `false` on a dome or a sphere |

The effect is drawn once for each layer it changes, and once for each eye of a stereoscopic picture. `RENDERSIZE` is the size of that picture.

:::note
Use only `TIME`, `DATE`, the sound and the parameters for things that move. Random numbers should be calculated from the direction or the pixel, not from anything that differs between machines, or the nodes will not match where they overlap.
:::

## In the presentation file

| Field | Meaning |
| --- | --- |
| `path` | The shader file, relative to the presentation when possible |
| `width`, `height` | Size of the picture |
| `shaderSpeed` | Speed of the time |
| `shaderRestart` | Restart when shown |
| `shaderEffect` | `true` when a shader that makes its own picture is used as an effect |
| `shaderTargets` | The layers an effect changes, by their `layerId` |
| `shaderReduction` | Detail of an effect: 1, 2 for half and 4 for a quarter of the size |
| `shaderSound` | The parameters that follow the sound, by name, each with a `band` (`level`, `bass`, `mid`, `treble` or `beat`) and an `amount` from -1 to 1 |
| `shaderInputs` | The parameters that differ from the values in the shader file, by name. A color or point is a list of numbers |

C-Play versions before 2.5 skip Shader layers. The master and the nodes need the same version.
