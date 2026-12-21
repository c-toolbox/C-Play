---
title: Install C-Play
sidebar_position: 2
---

# Installation instructions

Please download the latest release from [GitHub](https://github.com/c-toolbox/C-Play/releases).

From 2.0 and onwards there is an installer and/or zip available for Windows.
Please install that in the exact same paths on all systems, master and clients.

## Open C-Play files from Windows Explorer

Double-click a `.cplayfile`, `.cplaylist`, `.cplaypres` or `.cplaymulti` file to open it in the running C-Play master. If no master is running, C-Play starts in standalone mode. For a cluster show, start the cluster first.

Explorer and C-Play use a blue play button for a file, a green list for a playlist, an orange screen for a presentation and a purple grid for a multi-video composition. Older extensions use the same icon as their current equivalents.

The built-in file browser and the **Open Recent** and **Open Autosaved** menus show these icons even without Windows file registration. Native Windows dialogs use the icons registered with Explorer.

The master can be running from a different installation folder than the Windows default app. If several masters are open, click the one you want to use before switching to Explorer. C-Play remembers which master was active last, even if you minimize it. Render nodes never receive these files.

Both copies need Explorer support and must run on the same Windows desktop with the same permissions. If an older copy is already running, drag the file onto its video area or restart with an updated build.

The Windows installer selects **Register C-Play file types for this user** by default. You can clear it on render nodes.

For a ZIP installation, extract the full package and double-click **`C-Play-File-Associations.exe`** beside `C-Play.exe`. The tool registers the player in that folder without starting it. Run the tool again if you move the folder or want to switch to a different copy.

If another app already opens these files, choose **Yes** when the tool offers to open Windows **Default apps**, then select **C-Play** for the extensions you want. You can also reach this page from **File → Set C-Play as Default App...** in C-Play.

The older extensions `.cplay_file`, `.cplay_list` and `.cplay_playlist` are also supported. Movie view cue lists (`.cplaycue`) open in the [movie view](/remote-control/web-views).

## Start a cluster

To launch the application on master+nodes, we normally use our own application called [C-Troll](https://github.com/c-toolbox/C-Troll).

It's recommended that you first go through the [setup guide](/setup), as well as learn how C-Play [handles and structures media](/media).

When that is done, make sure you understand the application-specific [settings](/settings), for instance, specifying the [locations](/settings/location) for C-Play to save and look for *cplaylists* and *cplayfiles*.

Hopefully the [playback](/playback) features should be clear after this.
