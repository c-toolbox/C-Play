---
title: Claude (MCP server)
sidebar_position: 4
---

# Claude (MCP server)

With the MCP server in `tools/mcp`, [Claude](https://claude.com) can operate a running C-Play and make show files. You ask for it in your own words, for example:

- *What is on the dome now, and how long does the video still run?*
- *Fade out, load Stars from its second section, and fade in again.*
- *Go through the slides and tell me which ones have no speaker notes.*
- *Make a presentation of the pictures in the folder Mars. One picture on each slide, with its name below it.*

The server is a small program on the computer where Claude runs. It uses the [HTTP Web API](/remote-control/api) and the [web views](/remote-control/web-views) of the C-Play master. Other programs that support the Model Context Protocol (MCP) can use it too.

:::warning
Claude changes the show that is running, also in front of an audience. Claude asks before it uses a tool, unless you allow the tool for good. For a show, allow only the tools that read.
:::

## What you need

- C-Play 2.4.1 or newer, with the web server on (the default) and built with `BUILD_CPLAY_WEB_VIEWS` (the default). Crossfades, Shader layers, slides that go on by themselves, and letters such as å, ä and ö in Text layers need 2.5.
- [uv](https://docs.astral.sh/uv/getting-started/installation/) on the computer where Claude runs. It gets Python and the libraries by itself at the first start.
- The folder `tools/mcp` of the C-Play source code on that computer.

## Claude Desktop

1. Open **Settings → Developer → Edit Config**. This shows the file `claude_desktop_config.json`.
2. Add C-Play to it, with your own paths. In this file, each `\` is written twice.

   ```json
   {
     "mcpServers": {
       "cplay": {
         "command": "C:\\Users\\me\\.local\\bin\\uv.exe",
         "args": [
           "--directory", "C:\\C-Play\\tools\\mcp", "run", "--no-dev", "cplay-mcp",
           "--folder", "D:\\Shows"
         ]
       }
     }
   }
   ```

3. Quit Claude completely, also in the system tray, and start it again.

`where.exe uv` in a terminal shows the path of uv. If the tools do not appear, look into `%APPDATA%\Claude\logs\mcp-server-cplay.log`.

## Claude Code

```powershell
claude mcp add --scope user cplay -- uv --directory C:\C-Play\tools\mcp run --no-dev cplay-mcp --folder D:\Shows
```

## Options

| Option | Meaning |
| --- | --- |
| `--url` | Address of the C-Play master, when it is another computer: `--url http://192.168.1.20:7007`. Default: `http://127.0.0.1:7007`, or the environment variable `CPLAY_URL` |
| `--folder` | A folder with show files and media, which Claude may read and write with everything in it. Can be given several times. Without it, Claude can only control the running show |

The web server of C-Play has no password, so it belongs in a trusted network.

## What Claude can do

| Area | Tools |
| --- | --- |
| See the show | `get_status`, `get_playlist`, `get_presentation`, `get_slide`, `get_slide_picture`, `capture_slide_picture`, `get_video_frame` |
| Main video and sound | `load_video` (cut, fade or crossfade), `set_playback`, `fade` |
| Picture | `set_display` (background, foreground, 2D), `spin`, `reset_orientation`, `run_surface_transition` |
| Presentation | `show_slide`, `step_slides`, `update_slide`, `update_layer`, `save_presentation` |
| Files C-Play knows | `list_recent_files`, `open_recent_file`, `get_cue_lists`, `save_cue_list` |
| Show files (with `--folder`) | `list_show_files`, `view_picture`, `read_show_file`, `create_presentation`, `edit_presentation`, `write_playlist`, `write_cplay_file`, `get_format_help` |

Claude cannot quit or start C-Play, and cannot use its [TCP control](/remote-control/tcp).

## Show files

- **New files** have to be opened once in C-Play itself. C-Play only lets its recent files be opened from outside.
- **Changed files** are not noticed by C-Play. Claude can load a presentation or playlist again when it is one of the recent files.
- **Unsaved changes** in C-Play are not overwritten. Claude has to save or discard them first. C-Play can also count slides that were shown as changes.
- **Backup**: the version of a file from before Claude's changes is kept next to it, with `.bak` at the end of its name.
- **Nodes** need the media at the same place as the master, see [media folders of the nodes](/media/node-media-folders).
- **Text layers** leave out characters that their font lacks. Most fonts have no emoji, arrows or symbols, so use a picture for those.
- Passwords, stream keys and mpv options of layers can only be set in C-Play.
