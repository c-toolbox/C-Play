---
title: C-Play "On-Top" + Spout
sidebar_position: 3
---

# C-Play "on-top" of other apps

C-Play nodes can run above other local applications. This is useful when another program should remain open and interactive behind the C-Play output, while C-Play can still reveal, hide, mask, or layer content in front of it.

Common examples are:

* A PowerPoint, browser, game engine, simulation, or control UI running behind the C-Play node window.
* C-Play fading its node window opacity down to reveal the application behind it.
* C-Play staying on top for mapped media, subtitles, masks, or overlays while another application continues to render locally.
* A local Windows application sending frames to C-Play through Spout instead of going through the network.

---

## Always on top

Use windowed SGCT node windows for this workflow. Exclusive fullscreen windows do not support per-pixel desktop transparency, and the always-on-top control is disabled when all node windows are fullscreen.

The **window on-top** action keeps the node display window above other operating-system windows. Toggle it from the C-Play header using the window on-top action described in [Views](/playback/views#always-on-top).

You can also make this active at startup with **Node windows always on top at startup** in [Window & UI settings](/settings/window_and_ui).

When this is enabled, you can keep another application running behind C-Play while C-Play remains the visible projection surface. For example, a browser or PowerPoint can sit behind the node window, and C-Play can show mapped media, foreground images, or presentation layers above it.

### OpenSpace on Windows with NVIDIA

Use this setup to keep C-Play visible above a full-display OpenSpace window while OpenSpace has keyboard focus. A symptom of the NVIDIA presentation issue is that C-Play appears only after opening the Windows Start menu or moving focus away from OpenSpace. [OpenGL borderless overlay behavior](https://github.com/libsdl-org/SDL/issues/12791)

1. In both SGCT configs, set the projector window to `"fullscreen": false` and `"border": false`. Set `pos` to the projector display's origin and `size` to its full desktop dimensions. Use `res` for the fixed render target. For example, a 3840×2160 display can use a 3840×2160 window with a 4096×4096 render target. A native 4096×4096 display uses a 4096×4096 window. Update the copies used by the master and display nodes. [OpenSpace projector window configuration](https://docs.openspaceproject.com/latest/using-openspace/installers/dual-monitor.html)
2. On each NVIDIA display node running both apps, open **NVIDIA Control Panel → Manage 3D settings → Program Settings**. Select the `OpenSpace.exe` used by your launcher, set **Vulkan/OpenGL present method** to **Prefer layered on DXGI Swapchain**, and click **Apply**. Apply this setting only to OpenSpace. Use **Auto** or **Prefer native** for C-Play to preserve window transparency. [NVIDIA program settings](https://www.nvidia.com/content/Control-Panel-Help/vLatest/en-us/mergedProjects/nv3d/to_configure_uniques_3D_settings_for_my_applications_and_gamess.htm) · [OpenGL transparency behavior](https://github.com/libsdl-org/SDL/issues/15751)
3. On the C-Play master, enable **Node windows always on top at startup** in **Window & UI**, or use the **window on-top** action after launch. Restart OpenSpace so it loads the driver profile and SGCT config. If you use C-Troll, select the corresponding OpenSpace and C-Play presets on the same cluster. [Window & UI settings](/settings/window_and_ui#node-window-behavior)
4. Leave OpenSpace focused on the display node with the Start menu closed, then start C-Play. Check that C-Play appears above OpenSpace while OpenSpace keeps focus. Fade C-Play down to reveal OpenSpace, then fade it up again.

---

## Reveal the application behind C-Play

C-Play can fade node window opacity between fully visible and hidden. This makes it possible to reveal the local application behind C-Play without changing focus or closing the C-Play node window.

Use the **window opacity** action in the header, or trigger it from a presentation **Control** layer using `SetNodeWindowsOpacity`. The fade duration is configured in [Window & UI settings](/settings/window_and_ui).

Typical workflow:

1. Start the background application on the node machine.
2. Place the application window on the same display area as the C-Play node window.
3. Start C-Play and enable **window on-top**.
4. Fade C-Play opacity down when the background application should be visible.
5. Fade C-Play opacity back up when C-Play content should take over again.

This is a local-compositing technique. The application behind C-Play is not captured as a C-Play texture; it is simply visible because the C-Play node window is transparent or hidden.

---

Choose **Node window opacity mode** in [Window & UI settings](/settings/window_and_ui#node-window-behavior): **Complete window** fades the content and window together; **Content-based (alpha channel)** fades the background while preserving rendered content's alpha. Use the latter for overlays that must remain visible above another application. Reconnect and restart nodes after changing the mode, as described in the settings guide.

If you only need to switch between C-Play and the application, check **Hide node windows instead of fading their transparency** in the same settings. C-Play then fades its output to black and hides the node windows, which works on every system because it does not depend on desktop transparency. The application appears at once when the fade reaches 0, rather than fading in.

### When the application behind does not show

* **The node window has the keyboard focus.** Graphics drivers show a focused window that covers its monitor directly, outside desktop composition, so transparency and fades stop until another window is activated. C-Play prevents this for windowed node windows that cover their monitor (see [Window & UI settings](/settings/window_and_ui#node-window-behavior)). If another program activates the node window anyway, the node log reports it.
* **The node window is fullscreen.** Use windowed node windows; fullscreen windows have no desktop behind them.
* **NVIDIA presentation settings.** Check the C-Play application profile. Opacity can also be affected when one GPU renders and another drives the display. [NVIDIA profile settings for this setup](#openspace-on-windows-with-nvidia)
* **Locked session or display turned off.** Nothing is composed then; unlock the session and wake the display.

To test a node machine, build and run the transparency probe in the C-Play repository's `tools/transparency-probe` folder. It reports which of these cases apply. If transparency cannot be made reliable on a system, use **Hide node windows instead of fading their transparency**, which does not depend on any of them.

## Use C-Play layers above another app

Presentation layers can be used as overlays while the background application keeps running. For example, a master-slide layer can act as a persistent background or mask, while a normal slide layer can show titles, logos, timers, or mapped media above the live application.

Layer ordering still follows the normal presentation rules described in [Presentation (Slides & Layers)](/media/cplaypres): master Back layers are behind normal media, slide layers are in front of media, master Front layers are above slide layers, and foreground images are on top.

---

## Spout for local app sharing

Spout is a Windows-only way for one application to share live GPU frames with another application on the same machine. When another application can send Spout, C-Play can receive it as a **Spout** layer.

This is different from the on-top/opacity workflow:

| Workflow | Best for | What C-Play receives |
|----------|----------|----------------------|
| On-top + opacity | Revealing a full local app behind the C-Play node window | No texture; the app is visible through the OS window stack |
| Spout layer | Bringing a local app's rendered output into C-Play as content | A live video texture that can be mapped, faded, masked, and layered |

To use Spout:

1. Start the sending application and enable its Spout output.
2. In C-Play, add a **Spout** layer.
3. Select the sender from the Spout sender list.
4. Configure the layer like other live video layers.

Spout is often the cleaner option when the external application should become part of the C-Play composition. On-top/opacity is often simpler when the external application should stay as a separate local program that is only revealed at certain moments.

