---
title: Custom web app as a presentation
sidebar_position: 8
---

# Custom web app as a presentation (C-Play v2.4.1 and newer)

A [Web layer](/media/layers#web) can show more than a static page. A browser app that draws a fisheye dome master, for example a three.js or WebGL scene, can be one slide of a C-Play presentation. The app keeps its own interactive steps, and the presenter moves through it with the same clicker, keys and remote as the rest of the slides. When the app reaches its last step, it hands over to C-Play's next slide.

This guide uses an open example, **The Four Elements** ([C-Play-DomePres-Web on GitHub](https://github.com/c-toolbox/C-Play-DomePres-Web)). It is a three.js fulldome presentation: a hub over an alpine lake with four element orbs, and a scene for each element (Water, Earth, Fire and Air). Choosing an element glides the camera into its orb until the orb fills the dome, then fades into that element's scene.

| Hub | Fire |
|-----|------|
| ![The Four Elements hub: four orbs above an alpine lake, rendered as a fisheye dome master](/assets/integration/web-pres-hub.jpg) | ![The Fire scene: an erupting volcano at dusk with an info panel](/assets/integration/web-pres-fire.jpg) |

The rest of this guide covers:

* running the example app,
* adding it to a presentation as a Web layer,
* moving between the app's steps and C-Play's slides,
* running it on a cluster, with or without Node stream,
* writing your own app with the `window.cplay` API.

---

## 1. Run the example app

The app is a [Vite](https://vite.dev) project. It needs [Node.js](https://nodejs.org).

```powershell
git clone https://github.com/c-toolbox/C-Play-DomePres-Web.git
cd C-Play-DomePres-Web
npm install
npm run dev        # serves the app on http://localhost:5180
```

Open `http://localhost:5180/` in a normal browser to check that it runs. By default the app renders a 180° fisheye dome master inscribed in the window. Press **D** to switch to a flat preview.

For a show, build a static copy and serve it with any web server:

```powershell
npm run build                   # writes the app to dist/
npm run preview -- --host       # serves dist/ on port 4173, reachable from other machines
```

The build uses relative paths, so `dist/` can go into any folder of an existing web server. Serve it over HTTP rather than opening `dist/index.html` as a file, because browsers can refuse to load JavaScript modules from `file://` pages.

### URL options

The app reads its settings from the URL. They are useful in the layer's URL in C-Play:

| Parameter | Example | Meaning |
|-----------|---------|---------|
| `cube` | `?cube=2048` | Cube map face size. `1024` suits a 2048 × 2048 page; use `2048` for a 4096 × 4096 dome master (needs a desktop GPU) |
| `fov` | `?fov=210` | Fisheye coverage in degrees (default 180) |
| `tilt` | `?tilt=-30` | Pitch of the dome centre, for tilted domes |
| `bloom` | `?bloom=0` | Bloom strength; `0` turns it off |
| `start` | `?start=fire` | Start in an element scene instead of the hub |
| `tour` | `?tour` | Unattended loop through hub and elements, for example before a show |

---

## 2. Add the app to a presentation

1. Build a presentation as described in [Presentation (Slides & Layers)](/media/cplaypres). The web app can sit between other slides, for example a title slide before it and a closing slide after it.
2. Select the slide for the app and add a layer. Choose **Web**.
3. Enter the URL, for example `http://localhost:5180/?cube=1024`.
4. Set **Page size** to **2048 × 2048**. The page size is the layer's texture size, and a dome master is square.
5. Choose **Dome/Fisheye** as the grid mode, because the app draws a fisheye dome master.
6. Keep *Nodes read from original source* unchecked for now. The master then renders the page and streams it to the nodes ([Node stream](/playback/node-streaming)). See [Run it on a cluster](#4-run-it-on-a-cluster) for the other option.
7. Add the layer and save the presentation.

![Add Web layer](/assets/ui/layer_add_web.png)

The app's small control bar sits in the bottom-left corner of the page, outside the dome circle, so the fisheye mapping does not show it in the dome. It also fades out when the mouse is idle.

---

## 3. Step through the app with C-Play's slide keys

Select the layer in Inspect view. The Web layer toolbar has the controls you need:

![Inspect view toolbar of a Web layer with Interact, Reload, Slide keys and Sync timing](/assets/ui/layer_view_web_toolbar.png)

* **Slide keys** — Set it to **PgUp PgDn** (or **← →**). Presentation clickers usually send Page Up and Page Down. When you step to the next or previous slide with a key, the clicker, the presenter view or the [remote](/remote-control), C-Play first sends that key to the page. The slide only changes when the page does not use the key.
* **Interact** — Use the page with the mouse and keyboard in the preview, for example to try the app's own keys. Press Esc to stop.
* **Reload** — Reloads the page, on the nodes too.

With **Slide keys** on, a presentation with the example app runs like this:

| You press Next on… | What happens |
|--------------------|--------------|
| the slide before the app | C-Play moves to the app's slide. The app shows the hub |
| the hub | The app uses the key and zooms into **Water**. C-Play stays on the slide |
| Water, Earth, Fire | The app moves to the next element |
| Air, the last element | The app calls `cplay.next()`, and C-Play moves to the next slide |

Previous works the other way: each key goes back one element, and on the hub the app calls `cplay.previous()`, so C-Play goes back to the slide before it. In a normal browser the app wraps around instead (Air → hub, hub → Air). Inside C-Play it does not, except in the auto tour, which keeps looping.

Alt+Right and Alt+Left step C-Play's slide without sending the key to the page. Use them to leave the app at any time.

The app's other keys work in **Interact** mode or from a keyboard on the master:

| Key | Action |
|-----|--------|
| 1–4, 0 / Esc / Home | Jump to an element, back to the hub |
| Space | Pause motion and sound |
| I | Hide or recall the info panels |
| G | Dome alignment grid |
| [ ] and - = | Dome tilt ±5°, field of view ±10° |
| M | Ambient sound on or off (starts muted) |
| T | Auto tour on or off |

---

## 4. Run it on a cluster

A Web layer can reach the nodes in two ways. The example app works with both.

| | Node stream (default) | Nodes render the page themselves |
|--|--|--|
| **Setting** | *Nodes read from original source* unchecked, or **Nodes** on in Inspect view | *Nodes read from original source* checked, or **Nodes** off in Inspect view |
| **Who runs the app** | Only the master | The master and every node |
| **Image on the nodes** | Compressed frames from the master, a little delayed | Full quality, rendered locally |
| **URL** | Only the master needs to reach it (`localhost` works) | Every node must reach it, for example `http://<master-ip>:5180/?cube=2048` |
| **GPU load** | On the master | On every node |
| **Sound** | Played by the master | Played by the master; the nodes' copies are muted |

### With Node stream

The master renders the page once and sends each frame to the nodes. Every node shows the same frame, so the app needs nothing else to stay in step. This is the simplest setup, and the right one when the nodes have little GPU power. The frames are compressed, so fine detail is softer than when the nodes render the page themselves. See [Streaming layers from master to nodes](/playback/node-streaming) for the compression and frame rate options.

### Nodes render the page themselves

Every node runs its own copy of the app. Use this for the sharpest image, for example a 4096 × 4096 dome master with `?cube=2048` on nodes with desktop GPUs.

1. Serve the app so the nodes can reach it. Start the dev server with `npm run dev -- --host`, or use `npm run preview -- --host` or another web server for the built copy.
2. Use the server's network address in the layer URL instead of `localhost`.
3. Turn **Nodes** off for the layer in Inspect view.

The copies on the nodes stay in step through the `window.cplay` API:

* The master's copy shares the navigation with `cplay.sync()`: the current step, when the move to it started, and pauses. Every copy follows it in `cplay.onSync()`, the master's included. Keys pressed on a node do not move that node's copy by itself.
* Animation time follows C-Play's shared clock, `cplay.now()`, instead of each machine's own clock.
* Particle effects use fixed random seeds, so every copy has the same particles.
* A copy that loads late or reloads gets the newest shared state and catches up to the same moment within a few frames.

The **Sync timing** option in the toolbar keeps the copies of pages that were not written for C-Play in step. It runs the page's clocks on C-Play's shared clock and gives every node the same random numbers. Because the example app uses `window.cplay`, it stays in step whether **Sync timing** is on or off.

---

## 5. Write your own app

Any web page can be shown in a Web layer. To make a page work like the example, as one slide with its own steps, use the `window.cplay` object that C-Play adds to every page. In a normal browser, `window.cplay` is undefined, so the same page still works on its own.

| | |
| --- | --- |
| `cplay.isMaster` | `true` on the master (and outside a cluster), `false` on the nodes |
| `cplay.ready` | A promise, resolved once the shared clock is known (at most 2 s) |
| `cplay.now()` | The presentation time in milliseconds, the same on every machine |
| `cplay.next()`, `cplay.previous()` | Step C-Play's slide (master only, while the layer is shown on the current slide) |
| `cplay.sync(state)` | On the master: shares a JSON value with every machine's copy of the page |
| `cplay.onSync(fn)` | Calls `fn(state)` on every machine, the master included, for each shared state, and right away with the newest one (also after a reload) |

A minimal page with steps follows this pattern (in a module script, `<script type="module">`):

```js
const cplay = window.cplay;      // undefined in a normal browser
const LAST = 4;                  // the page's steps are 0..LAST
let step = 0;

function show(s, startedAt) {
  // Draw step s. Animate with (now() - startedAt) so every copy shows the same moment.
  step = s;
}
const now = () => (cplay ? cplay.now() : performance.now());

// Every copy, the master's included, follows the master's state.
cplay?.onSync((state) => show(state.step, state.at));

function goTo(s) {
  if (!cplay) return show(s, now());                    // plain browser
  if (cplay.isMaster) cplay.sync({ step: s, at: now() }); // nodes ignore their own keys
}

window.addEventListener('keydown', (e) => {
  if (e.key === 'PageDown' || e.key === 'ArrowRight') {
    if (cplay && step === LAST) cplay.next();  // hand over to C-Play's next slide
    else goTo(step + 1);
  } else if (e.key === 'PageUp' || e.key === 'ArrowLeft') {
    if (cplay && step === 0) cplay.previous(); // back to C-Play's previous slide
    else goTo(step - 1);
  } else {
    return;                                    // unused: C-Play may step the slide
  }
  e.preventDefault();                          // used: C-Play's slide stays
});

if (cplay) {
  await cplay.ready;
  if (cplay.isMaster) cplay.sync({ step, at: now() }); // start the shared timeline
}
```

Tips for your own app:

* **Call `preventDefault()` on the keys the page uses.** With **Slide keys** on, C-Play only keeps the slide when the page used the key.
* **Draw what the dome needs.** For a dome, render a square fisheye dome master, or a 2:1 equirectangular image with the Sphere EQR grid mode. Set the layer's page size to match.
* **Use `cplay.now()` for every animation** when the nodes render the page themselves. Avoid `performance.now()`, `Date.now()` and unseeded `Math.random()` for anything that has to look the same on every node.
* **Let late copies catch up.** Store when a step started (as `at` above), not only which step is shown, so a copy that reloads can continue from the same moment.
* **Keep assets local.** Bundle fonts, textures and libraries with the app, so it also runs on a show network without internet access.

See the example's [`src/main.js`](https://github.com/c-toolbox/C-Play-DomePres-Web/blob/main/src/main.js) (the `C-Play` section) for a complete version with pauses, queued steps while loading and an unattended tour.
