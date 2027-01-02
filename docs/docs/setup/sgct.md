---
title: Cluster configuration
sidebar_position: 3
---

# Cluster configuration

The backend that enables management and cluster rendering is handled by a library called SGCT (Simple Graphics Cluster Toolkit). It handles communication between master and nodes in a cluster setup, as well as the setup of windows and viewports based on configuration files.
The documentation can be found here:

 - [SGCT Docs](https://sgct.github.io)

If you are an installer or user of C-Play, you primarily need to be familiar with the configuration file syntax, which can be found here:

- [SGCT Configuration Files](https://sgct.readthedocs.io/en/latest/users/configuration/index.html)

## Example configurations in C-Play

C-Play ships with example cluster configurations, located in the [help/sgct](https://github.com/c-toolbox/C-Play/tree/master/help/sgct) folder of the repository. When C-Play is installed, they are copied to the same folder as *C-Play.exe*. Start from the example closest to your setup rather than from an empty file, as the examples already contain the settings C-Play needs, including the `datatransferport` of each node (see [Communication between master and nodes](#communication-between-master-and-nodes)).

| Configuration | Node window |
|:---|:---|
| `master_and_node_simple.json` | A 16:9 projection plane. |
| `master_and_node_wide.json` | A wide projection plane. |
| `master_and_node_fisheye.json` | A fisheye (fulldome) projection. |
| `master_and_auto_2D3D_node.json` | Separate viewports for 3D and 2D content, see [Auto 2D vs 3D switch](#auto-2d-vs-3d-switch). |

In every example, node 0 is the master, with its window at `127.0.0.1`, and node 1 is a node at `127.0.0.2`. Both run on the same computer, so you can try a cluster setup without a second computer. Each example has a matching batch file, such as `C-Play-master-and-node-simple.bat`, that starts both:

```
start C-Play.exe --config master_and_node_simple.json --local 0
start C-Play.exe --config master_and_node_simple.json --local 1 --client
```

In a real installation, set `serveraddress` and the `address` of every node to the IP addresses of the computers. Each computer then starts C-Play with only `--config <file>`, and SGCT finds out which node it is from its IP address. All computers must use the same configuration file.

Configuration files of version 1, which name the master with `masteraddress`, still work: SGCT converts them when they are loaded. Nodes wait for the vertical sync of their displays unless the node sets `"vsync": false`.

### VSync for a preview master and projection nodes

When the master only shows a preview, start with **VSync off on the master and on for each projection node**. In the shared SGCT file, set `"vsync": false` on the master's entry in `nodes` and `"vsync": true` on each projection node. Put the setting alongside `address` and `windows`. Keep the same file on every computer.

Start with [loose sync](#how-a-node-applies-a-frame). The master can send the next update while a node draws the current frame. With firm sync, a delay on one machine can hold up the whole cluster. If the configuration specifies firm sync, pass `--loose-sync` on all computers to test the difference.

VSync controls when each window swaps buffers. It does not lock separate projector outputs to each other. Check the seams with a moving test pattern. For H.265 on NVIDIA nodes, also check [mpv display timing](/setup/video#time-sync-vs-display-sync).

## Communication between master and nodes

Use the same C-Play build throughout the cluster. [2.5.0 Beta 29](/versions/v_2_5) uses sync format 3. Update all machines together.

Each node uses two ports. When `datatransferport` is omitted, C-Play uses `port` + 1000. Allow both connections between the master and each node.

* **`port`** — The sync connection. The master sends the synchronized state to the node every frame: playback position, layers, visibility and so on. This is what keeps the nodes showing the same content as the master.
* **`datatransferport`** — The data transfer connection, which goes the other way. The nodes report back to the master on what is going on in each of them, so the pilot at the master sees the state of the complete system, not only of the master:
  * **Loading on the nodes** — When a file is loaded, each node reports when it has the file open, or that it could not open it. The load notice in the master view shows the progress (*"Loading on nodes: 1 of 2 ready"*, *"Loaded on all 2 nodes"* or *"Failed to load on 1 of 2 nodes"*), and the master holds playback until all nodes are ready, so that playback starts on all of them at once. See [Starting playback on all nodes](/remote-control/api#starting-playback-on-all-nodes).
  * **Node load failures** — Files that a node could not open or decode are listed in **Settings → Log and Measurements...** on the master. The [pre-show check](/media/cplaypres#pre-show-check) asks each node for the state of all its layers, also those that are not shown yet.
  * **Node telemetry** — When enabled in **Settings → Log and Measurements...**, every node reports its FPS, dropped frames, sync offset, GPU load (render and hardware video decode shown separately, with a per-engine breakdown in the tooltip), read activity (C-Play v2.4.1 and newer), decoder state and latency once per second. **Input** is what the video layers read from their files (mpv's input rate, or the Vulkan engine's file reads). **Disk** is the read rate of the volume the main video (first layer) is on, from the Windows performance counters, with busy % and average read time in the tooltip; it shows orange above 90 % busy. Local volumes, UNC paths and mapped network drives (SMB, DFS namespaces included) are supported. Disk counts every process reading that volume but only physical reads: a file served from the Windows file cache (played before, or small enough to stay in RAM) shows a high Input and a Disk near 0.
    * **Measurement over time** — Below the telemetry table, **Start** and **Stop** record the reports into one summary row per node: average and peak GPU render and decode load, average and lowest FPS while a video plays, total dropped frames, the largest sync offset, and average and peak Input and Disk read rates. With **Start/stop with playback**, play starts a new measurement and pause, stop/rewind or the end of the file stops it, so after playing a video to its end the table shows how hard each node's GPU worked. The **Timeline** tab graphs the render and video decode load of every node over the measurement, with a shared crosshair that reads out all nodes at the time under the pointer. **Export CSV** writes every recorded report to `data/log/node_measurement_<date>_<time>.csv` on the master.
  * **Capture inputs** — The nodes report the capture inputs they have, so a capture layer can be assigned to an input on a specific node.
  * **Shutting down** — When C-Play is closed on the master, it asks the nodes to close over the data transfer connection and waits for each of them to report that it has closed. A notice in the master view shows the progress (*"2 of 3 closed, waiting for: ..."*), and the master closes shortly after the last node. A node that does not answer within 15 seconds does not block the master from closing. A node that closes on its own, or whose connection is lost, is reported in the master view. It can be [started again during the show](#restarting-a-node-during-a-show).
  * **Shared playback speed** — With the default [8K preset](/settings/playback#continuous-playback-on-8k-nodes), video nodes report their timing error about twice a second. The master sends one main video speed to the group over the sync connection.

Without the data transfer connection, the nodes still show the synchronized content. Playback is not held while nodes load, and failures and problems on the nodes are not shown to the pilot. With no timing reports, the 8K preset keeps all nodes at the requested speed.

### How a node applies a frame

The master encodes one update per frame. SGCT queues incoming updates on each node. The node's render thread decodes all queued updates in order before drawing. An update and a displayed frame therefore do not always correspond one to one.

* **Firm sync** (`--firm-sync`) acknowledges the frame after drawing, before swapping buffers.
* **Loose sync** (`--loose-sync`) acknowledges receipt before decoding. The master can advance while the node is still working on the current frame.

C-Play uses the latest continuous values, such as visibility and pause state. An explicit seek stays pending until the player applies it, even if a later position sample arrives first. A newer seek replaces the pending target. Layer changes are applied in order because a later update can omit earlier changes to text or input. A draw with no new updates keeps the current state without repeating commands.

The separate data transfer connection carries timing samples for audio sent to the master. The frame timestamp provides a fallback because it includes any time spent waiting in the receive queue.

### Restarting a node during a show

*C-Play v2.5 and newer.* When a node crashes or is closed while a show runs, start it again with the same arguments as before, for example by relaunching it from [C-Troll](https://github.com/c-toolbox/C-Troll). The master and the other nodes keep playing, and nothing has to be reloaded or restarted on them.

When the node connects, the master sends it the complete state of the show: the main video, background, foreground and overlay images, multi-video composition, the layers and slides, subtitles, a prepared playlist item, and all synchronized settings. The node opens the files and shows a picture as soon as the first one is ready. It then holds the video for about a second, a little ahead of the show, and plays on when the other nodes get there. If the files take longer to open, it tries again with more time.

Several nodes can be restarted at once, and a node can join while another one is still missing. If the pictures still differ once the restarted node has loaded the main video, **pause on the master, wait for the pictures to line up, then press Play**. A stalled process may need to be closed and restarted before this works.

Some things to know:

* **Same version** — The master and all nodes must run the same version of C-Play.
* **Nodes only** — When the master closes, the show ends. It cannot be resumed by restarting the master.
* **Sync off** — While [syncing is off](/playback/sync#master-to-clients-syncing) on the master, a restarted node stays empty. It gets the show when syncing is turned on again.
* **A node that hangs** — A node that has stopped responding, but whose process is still running or whose computer lost power, still counts as connected. The master can end up waiting for it, and the show stands still, until the connection is closed. End the process on that node before starting it again.
* **Timing reference** — The restarted node uses recent positions from its peers over `datatransferport` when available. Otherwise it follows the master clock. Check the seams when the node resumes. A shared speed preserves any remaining offset between nodes.
* **Short loops** — At normal speed, a loop or section shorter than about 1.6 seconds usually leaves too little time to seek ahead. A restarted node then follows the [playback synchronization settings](/settings/playback#time-synchronization). On a longer loop it can try again at the next restart. If even the first available picture is too late, it returns to normal synchronization.
* **Live streams and captures** — They are opened again and show what is live. There is nothing to line up.

The log of the master says *"1 node(s) joined the running show: sending its state"*, and the log of the node *"Joined a running show"*.

### Example: a master and two nodes

An installation has three computers: the master, where the pilot works, at `192.168.1.10`, and two computers that drive projectors at `192.168.1.11` and `192.168.1.12`. The configuration for it looks like this. The `users` and `windows` are left out, since they do not affect the ports:

```json
{
  "version": 2,
  "serveraddress": "192.168.1.10",
  "nodes": [
    {
      "address": "192.168.1.10",
      "port": 20401,
      "datatransferport": 21401,
      "windows": [ ... ]
    },
    {
      "address": "192.168.1.11",
      "port": 20402,
      "datatransferport": 21402,
      "windows": [ ... ]
    },
    {
      "address": "192.168.1.12",
      "port": 20403,
      "datatransferport": 21403,
      "windows": [ ... ]
    }
  ]
}
```

Every node opens two TCP connections to `serveraddress`, one on its own `port` and one on its own `datatransferport`. The master listens on all four ports:

| Computer | Connects to | Connection | Direction of the data |
|:---|:---|:---|:---|
| Node `192.168.1.11` | `192.168.1.10:20402` | Sync | Master → node |
| Node `192.168.1.11` | `192.168.1.10:21402` | Data transfer | Node → master |
| Node `192.168.1.12` | `192.168.1.10:20403` | Sync | Master → node |
| Node `192.168.1.12` | `192.168.1.10:21403` | Data transfer | Node → master |

The master does not connect to itself, so its own `port` and `datatransferport` (`20401` and `21401`) are not used. Set them anyway: `port` is required for every node, and the master entry then looks like the others.

In this example, the firewall on the master has to allow incoming TCP connections on ports `20402`, `20403`, `21402` and `21403`. On Windows, you can add the rule in a PowerShell started as administrator on the master:

```powershell
New-NetFirewallRule -DisplayName "C-Play cluster" -Direction Inbound -Protocol TCP -LocalPort 20402,20403,21402,21403 -Action Allow
```

The nodes only make outgoing connections, so their firewalls normally need no new rule.

To add a third node, give it the next free ports, such as `"port": 20404` and `"datatransferport": 21404`, and open both of them in the firewall on the master.

### Rules for the ports

* Every `port` and `datatransferport` must be unique within the configuration. In particular, the `datatransferport` of one node must not be the `port` of another. In the example above, `"datatransferport": 20403` for node `192.168.1.11` would clash with the sync port of node `192.168.1.12`.
* When a node has no `datatransferport`, C-Play uses its `port` + 1000. That is why the example uses the `20400` range for `port` and the `21400` range for `datatransferport`. Still, set it explicitly for every node so that all ports to open in the firewall can be read from the configuration.
* A node with `"datatransferport": 0` has no data transfer connection.
* If the firewall allows `port` but blocks `datatransferport`, the nodes still show the synchronized content, but the master gets no reports from them, as described above. If loading on nodes or node telemetry never shows anything, check the `datatransferport` first.

## Sync test pattern

*C-Play v2.4.1 and newer.* **Settings → Log and Measurements... → Sync test pattern** makes every node draw a dome test pattern itself, from a frame number the master sends with every frame, without decoding any video. Use it to tell whether stutter or an offset between projectors comes from video decoding or from the display system.

* **Pattern only** draws the pattern on black. **Pattern over the content** draws it on top of the layers and the video, so the pattern and a playing video can be compared directly. The pattern is not faded and is off again after a restart.
* The pattern is placed like dome video (tilted by **Dome angle** in the [Grid settings](/settings/grid)) and continues across the projector seams:
  * Moving lines to follow across the seams: twelve coloured lines that sweep in azimuth by 0.5° per frame, six magenta and cyan lines that sweep the other way, and three white rings that rise by 0.25° per frame. A break in a line at a seam shows an offset between the projectors on each side.
  * Vertical ladders every 10° of azimuth, between 15° and 28° elevation, with one of ten cells lit per frame, from the top (0) to the bottom (9). In sync, neighbouring ladders on both sides of a blend zone have the lit cell at the same height.
  * Patches at 45° that are white on odd frames, for filming in slow motion.
  * Color checks (red, green, blue, cyan, magenta and yellow over a gray scale) at 9° and 56°, to compare the projectors' colors and the blending.
  * The six-digit frame number at 33° elevation, every 30° of azimuth, and at the zenith.
* With a **background image** loaded (*Background* set to *Image* in the [Image settings](/settings/image)), the pattern is laid out for that image instead: it is drawn at the image's size and in its grid mode (None, Plane, Dome or Sphere EQR) and stereoscopic mode, and shown where the image is shown, with its placement (plane position and size, rotation). This works whether the background is visible or not. On a plane or a flat (None) image, elevation runs from 0 at the bottom to 90 at the top, in square units, with the large frame number at the top centre. On a Sphere EQR image the pattern is mirrored below the horizon. A Dome image covers the dome field of view from the Grid settings. A Sphere EAC image falls back to the dome pattern, and an image larger than 8192 pixels is drawn at 8192 pixels with the same aspect ratio.
* The centre of each planar viewport shows the node id, the eye (`L` or `r` in stereo), and the number of **late frames** on that node: frames that took longer than 1.5 display refresh periods, so at least one refresh was missed. The node log lists when they happened, and the total when the pattern is turned off.

If the pattern runs smoothly while a video stutters, the cause is decoding or video timing. If the pattern stutters too, look at the display refresh rate, framelock, swap lock and desktop composition. Late frames on all nodes at the same moment point to one slow node holding back the others, or to the master; late frames on one node only point to that node. The test videos made by `tools/sync-test/make_sync_test.py` in the C-Play repository use the same layout, so the same reading applies to them.

## Auto 2D vs 3D switch

This is based on the assumption that you do not mix 3D viewports with 2D viewports, meaning a window could cover a 3D projector or screen that would show left and right eye, or a 2D projector or screen, but a window would not cover both at the same time.

As such, C-Play will check what kinds of viewports are available, and in the special case where it finds both 3D and 2D viewports, it will enable or disable them based on the content and application settings currently loaded.

Basically, in the configuration below, there are two viewports for 3D content, where the eye is either "left" or "right", and there are two viewports for 2D content only, which have the eye set to "center".

C-Play would make sure that only the FIRST two viewports below, or the LAST two viewports, are enabled, but not all four at once.

This makes it possible to apply different calibrations for 3D and 2D content, which in some scenarios can make a noticeable difference and may be necessary to show both 3D and 2D content correctly.

### JSON: Version 2.2 and newer

The following is a window's `viewports` fragment; include it in a complete SGCT cluster configuration. The example configuration `master_and_auto_2D3D_node.json` contains a complete configuration with these viewports.

```json
{
  "viewports": [
    {
      "eye": "left",
      "pos": {
        "x": 0,
        "y": 0
      },
      "size": {
        "x": 0.5,
        "y": 1
      },
      "projection": {
        "type": "PlanarProjection"
      }
    },
    {
      "eye": "right",
      "pos": {
        "x": 0.5,
        "y": 0
      },
      "size": {
        "x": 0.5,
        "y": 1
      },
      "projection": {
        "type": "PlanarProjection"
      }
    },
    {
      "eye": "center",
      "pos": {
        "x": 0,
        "y": 0
      },
      "size": {
        "x": 0.5,
        "y": 1
      },
      "projection": {
        "type": "PlanarProjection"
      }
    },
    {
      "eye": "center",
      "pos": {
        "x": 0.5,
        "y": 0
      },
      "size": {
        "x": 0.5,
        "y": 1
      },
      "projection": {
        "type": "PlanarProjection"
      }
    }
  ]
}
```

### XML: Version 2.1 and older

This legacy format is not supported in C-Play v2.2 and newer.

```xml
<Viewport eye="left">
    <Pos x="0.0" y="0.0" />
    <Size x="0.5" y="1.0" />
    <!--  Left VP (when 3D) -->
    <PlanarProjection />
</Viewport>
<Viewport eye="right">
    <Pos x="0.5" y="0.0" />
    <Size x="0.5" y="1.0" />
    <!-- Right VP(when 3D) -->
    <PlanarProjection />
</Viewport>
<Viewport eye="center">
    <Pos x="0.0" y="0.0" />
    <Size x="0.5" y="1.0" />
    <!-- Left VP (when 2D) -->
    <PlanarProjection />
</Viewport>
<Viewport eye="center">
    <Pos x="0.5" y="0.0" />
    <Size x="0.5" y="1.0" />
    <!-- Right VP (when 2D) -->
    <PlanarProjection />
</Viewport>
```

Bear in mind that you can also run an "active 3D" configuration, or any configuration where left and right eye have the same viewport parameters. In most cases this works correctly. Then C-Play will show both 3D and 2D correctly without additional viewports, as this is built into C-Play to adapt the rendering based on mono versus stereoscopic material.
