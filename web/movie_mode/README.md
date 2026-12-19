# C-Play movie view

Web app for running a C-Play playlist (`*.cplaylist`) and the sections of its files. It shows the
playlist, what is on air (item, section, position, time left in the section) with a timeline of
the sections, and the transport (play/pause, ±10 s, previous/next section, stop).
The on air panel also controls volume (0–100%, with fade out and in buttons) and selects an audio track or external audio file
already loaded with the movie. Both controls follow C-Play and act immediately in Live and Prepare.

It has two modes:

- **Live**: the view follows C-Play, and every action goes to C-Play at once: clicking an item
  loads it, clicking a section or the timeline jumps there.
- **Prepare** keeps the current video on air while you select a cue. With **Crossfade** enabled (the default), choosing another playlist video loads it paused and silent on the second main player. Choose the section, time or audio track before taking it. Each change updates the preparation.

Wait for **Ready**, then click **Crossfade → Live** or press **Enter**. Choose **Play** to start the incoming movie as the fade begins, **Pause** to hold its first cued frame, or **As C-Play** to follow Auto Play. The picture and sound blend over C-Play’s fade duration. **Discard** releases the prepared item.

The master and connected playback nodes share one standby selection across all controllers. A replacement, failure or timeout leaves the current video playing. Use **Retry** to prepare again. All nodes need the same build as the master.

Switch off **Crossfade** for a direct take, including when using a multi-video composition. Changes within the current item still use the direct cue controls. The **Transition** button retains its separate fade-through-black sequence.

The mode and the prepared cue are remembered on the device across reloads.

## Transition

The buttons at the top go from what plays to the next thing smoothly:

1. **Fade out** the on air picture (the bar left of it shows how visible it is).
2. **Load cue** in prepare mode, **Load next** (the next playlist item) when live, paused. In prepare
   mode the cue is on air then, so the next one can be prepared from it.
3. **Play & fade in**.

**Transition** runs the three in a row: it waits until the picture is faded out (C-Play's fade time)
and the item is loaded, then plays and fades in. Clicking it again stops it. The sound fades with
the picture when C-Play syncs the image and volume fades, as it does with its own fade buttons.
While it runs, the master slide is skipped and the background is black (color mode) instead of the
background image; both are put back as they were when it ends or is stopped.

## Cue list

Below the playlist, a list of cues fired one after the other, e.g. with a presentation clicker.
Each cue is a playlist item (found by its file name, so reordering the playlist does not break it),
a section and/or time, an audio track, what to do then (as C-Play, play, pause), and how it goes on air: **Cut** (at
once) or **Fade** (the transition above: fade out, load, play & fade in).

- **+ Add cue** inserts the prepared cue after the cue on standby; without a prepared cue (or live)
  **+ Add on air** takes the item, section, time and audio that play. **Update cue N** replaces the standby
  cue with the prepared cue.
- Clicking a cue puts it on standby (and, in prepare mode, makes it the prepared cue, so the cue
  picture shows it). The standby cue can be named, set to Cut/Fade, moved or deleted.
- **GO** (Page Down, G) fires the standby cue and puts the next one on standby; ◀ (Page Up) puts
  the one before on standby without firing it. With cues in the list, Page Up/Down run the cue list
  instead of stepping sections (the arrow keys still step sections).
- **Save** writes `<name>.cplaycue` (JSON) in the cue list location (Settings > Location), else in the folder of the open playlist (else the C-Play
  file location), **Open** lists the ones there. The list is also kept on the device.

## Pictures

When C-Play is built with WebRTC (`BUILD_CPLAY_WITH_WEBRTC`), **Pictures** shows video next to the
controls, received over WebRTC (H.264, never any sound). Without WebRTC in C-Play the button is not
there; a browser without WebRTC says so in place of the pictures. There is no other way to get them.

- **On air**: what the master plays, the video frame as mpv renders it (not the 3D view), at up to
  1280x720 and 25 frames per second.
- **Cue** (prepare mode): the cued item at the cued time, or where the cue timeline is dragged over.
  An independent ffmpeg process opens the file, seeks and sends that
  one frame. **Run picture** plays on from the cue in real time instead, until the cue changes.

C-Play encodes with `ffmpeg.exe` next to `C-Play.exe` (otherwise the one on the PATH), which needs
libx264, in processes below its own priority. A picture is only encoded while a device shows it.
The media goes over UDP ports 8891-8990 of the master (the WebRTC relay range), so those have to be
open in its firewall for the devices that show pictures.

C-Play serves it from `data/web/movie_mode` at `http://<master>:<port>/movie/`, where the port is
set in `data/http-server-conf.json` (default 7007, `"run": "yes"` needed). In C-Play, Views > Movie view
(also under the master view button in the header) opens it fullscreen on a chosen screen (a C-Play window with Qt WebView,
otherwise a browser app window), in the default browser, or copies the address for tablets or phones
on the network. It is built with the presenter view (CMake option `BUILD_CPLAY_WEB_VIEWS`).

## Build

```sh
pnpm install
pnpm build        # -> dist/, installed by CMake to bin/data/web/movie_mode
```

The CMake build runs these steps when pnpm is found (`BUILD_CPLAY_WEB_VIEWS`).

## Develop

```sh
pnpm dev          # proxies the API to a running C-Play (CPLAY_URL, default http://127.0.0.1:7007)
pnpm check        # svelte-check / TypeScript
```

## API used (C-Play HTTP server)

| Method | Path | |
| --- | --- | --- |
| GET | `/events?topics=movie,position,duration,pause,volume,audiotracks,playing_in_audiotracks,visibility,sync_image_volume_fade,main_video_load[&since=&wait=]` | Snapshot, then long polling |
| GET | `/movie_state` | Playlist, sections of each item and of the loaded file, playing item and section. The `standby` object gives id, index, section (-1 for none), position, full video duration and state (`idle`, `loading`, `ready`, `failed` or `fading`) |
| GET | `/position`, `/duration` | Seconds (polled when the event feed does not run) |
| GET, POST | `/volume?level=0..100` | Current volume; POST sets it |
| GET | `/audiotracks`, `/playing_in_audiotracks` | Loaded audio choices and selection (polled when the event feed does not run) |
| POST | `/load_from_audiotracks?index=N` | Selects the loaded audio track/file at zero-based index N |
| GET | `/movie_media?index=N` | `{tracks: [{index, id, text}], duration}`, the audio and seconds of item N, also when not loaded (422 when the file cannot be opened) |
| POST | `/movie_prepare?index=N&section=S&position=T&audio=A` | Preloads playlist video N and returns `{id}`. Section and audio indices are zero-based. Use -1 for no section. An optional position in file seconds must fall within the selected section and playlist range. |
| POST | `/movie_take?id=ID&play=0\|1` | Crossfades only if the matching preparation is ready. Omit play for Auto Play. A stale or unavailable preparation returns HTTP 409. |
| POST | `/movie_discard?id=ID` | Releases the matching standby without changing playback. |
| POST | `/movie_cue?index=N&section=S&position=T&audio=A&play=0\|1` | Loads item N unless loaded, then audio track A (zero-based), section S (-1 for none) and time T (seconds); left out parameters keep what C-Play has |
| POST | `/play`, `/pause`, `/stop`, `/seek?time=±s` | Transport |
| POST | `/fade_volume_down`, `/fade_volume_up` | Fades the sound (the picture follows when C-Play syncs them) |
| POST | `/fade_image_down`, `/fade_image_up` | Fades (the sound follows when C-Play syncs them); GET `/fade_duration` in seconds |
| GET | `/movie_preview` | `available` (built with WebRTC), and the last problem of each picture |
| POST | `/movie_preview/offer?feed=live\|prepare` | Body: SDP offer, ICE gathering complete. Answers `{id, sdp}` |
| POST | `/movie_preview/close?id=` | Ends a picture session |
| POST | `/movie_preview/prepare?index=N&position=T&play=0\|1` | The cue picture: item N (-1 the loaded file) at T seconds, playing on with play=1 |
| GET | `/movie_cuelists` | `{folder, playlist, files: [{name, modified}]}`, the `*.cplaycue` in the cue list folder |
| GET | `/movie_cuelist?name=` | A cue list, `{type: "cplaycue", version, playlist, cues}` |
| POST | `/movie_cuelist?name=` | Body: the cue list as JSON; saves `name.cplaycue` |
| GET | `/movie_recent` | `{playlists: [{path, name}], media: [{path, name}]}`, the recently loaded playlists and media files (Recent ▾), newest first |
| POST | `/movie_open_recent?path=` | Loads one of those files in C-Play (400 for a path that is not in them) |

Keyboard: Space = play/pause, ← → (Page Up/Down without cues in the cue list) = previous/next section (on air when live, of the
cue when preparing), Page Down / G = GO (fire the standby cue), Page Up = standby back, ↑ ↓ = previous/next item of the cue, L = switch Live/Prepare (going live takes
the cue), Enter = take the cue, Esc = discard the cue, P = pictures on/off, R = run or hold the
cue picture, 1 2 3 = the transition steps, T = transition (or stop it), F = fullscreen (browser).
