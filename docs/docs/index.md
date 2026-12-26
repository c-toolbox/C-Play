---
title: Home
sidebar_position: 1
---

import DemoVideo from '@site/src/components/DemoVideo';
import Link from '@docusaurus/Link';

# C-Play : Cluster Media Player

C-Play is a video/media player developed for cluster environments where you need multiple computers and/or displays to run your content on. The displays could be flat or curved in any setup that is supported by our underlying toolkit [SGCT](https://sgct.github.io/) (see [cluster configuration](/setup/sgct)) and any media format supported by [MPV](https://mpv.io/).

## Latest Version: [2.4](/versions/v_2_4)

<DemoVideo />

### Content features
These are just some features that set C-Play apart from other media and video players:

C-Play supports media that is (see [mapping modes](/media/mapping)):

- [Stereoscopic](/media/mapping#stereoscopic-mode) (Side-by-side or Top-Bottom) and Monoscopic

- [180 fulldome / fisheye](/media/mapping#grid-mode)

- [360 equirectangular or equiangular cubemap](/media/mapping#grid-mode) (common on [YouTube](/media/mapping#youtube-360-3d-videos))

- Any "flat" media with arbitrary aspect ratio

Primary media, such as [video](/media/video), [images](/media/images) and [audio](/media/audio), is easily opened and configured through [playfiles](/media/cplayfile) and added to [playlists](/media/cplaylist) for a standard media player setup. See [media file structure](/media) for an overview.

For video preparation and pre-splitting to match your display setup, use [C-Slice](https://c-toolbox.github.io/C-Slice/). See [video preparation](/media/video#prepare-videos-with-c-slice) for how its outputs are used in C-Play.

An additional powerful feature in C-Play is the [presentation tool](/playback/presentation), where you can add an arbitrary number of [layers](/media/layers) within [slides](/media/cplaypres) using numerous inputs, such as:

- [*Images*](/media/layers#image) (PNG, JPG, TIFF, WEBP etc)

- [*PDF*](/media/layers#pdf) (Common export format from PPT)

- [*Videos*](/media/layers#video) (H264, HEVC/H265, AV1, H.266/VVC, VP9 etc)

- [*MultiVideo*](/media/layers#multivideo) (Multiple synchronized videos with per-node files and separate mappings, including left/right eye views, saved as [*.cplaymulti](/media/cplaymulti) *(Added in 2.4)*)

- [*Audio*](/media/layers#audio) (WAV, AAC, MP3 etc)

- [*NDI*](/media/layers#ndi) or [*OMT*](/media/layers#omt) (Live video/audio over the network)

- [*Spout*](/media/layers#spout) (GPU video shared by another local Windows application)

- [*DirectShow*](/media/layers#directshow) (Windows cameras, capture devices, or media played through system decoders *(Added in 2.4)*)

- [*Capture*](/media/layers#capture) (Capture card inputs through supported vendor SDKs: Datapath and Blackmagic *(Added in 2.4)*)

- [*Streams*](/media/layers#stream) (Live streaming over SRT (UDP) or RTSP — camera feeds, capture cards, encoders, and other MPV-compatible live inputs)

- [*YouTube*](/media/layers#youtube) (Single video URLs played as VOD layers with full player controls, resolved by yt-dlp *(Added in 2.4)*)

- [*WebRTC*](/media/layers#webrtc) (Low-latency streaming from anywhere. *Pair with [VDO.Ninja](/system-integration/vdo-ninja) for remote guests to share their devices.* *(Added in 2.4)*)

- [*Web*](/media/layers#web) (Web pages, such as WebGL dome applications, HTML overlays or information pages, shown on the whole cluster *(Added in 2.4.1)*)

- [*Text*](/media/layers#text) (With custom fonts, also used for [subtitles](/settings/subtitles))

- [*Shader*](/media/layers#shader) (Moving graphics drawn by the graphics card of every machine, from ISF or GLSL files, also as an effect on other layers and in time with the sound *(Added in 2.5)*)

- [*Control*](/media/layers#control) (Automate C-Play playback, loading, fades, and orientation)

- [*REST*](/media/layers#rest) (Send HTTP or WebSocket commands to external applications and systems, see [REST + C-Troll + OBS](/system-integration/rest-troll-obs))

- [*TCP*](/media/layers#tcp) (Trigger saved commands through persistent device connections, see [TCP control](/remote-control/tcp) *(Added in 2.4)*)

With these [layer types](/media/layers), you can build immersive presentations combining media, live sources, and show-control actions. Available types depend on the platform and features enabled in your build.

Each slide can have a [timeline](/media/cplaypres#-timeline-c-play-v23-and-newer) with keyframes to animate layer opacity, position, rotation, and scale. The [effects pane](/media/cplaypres#animations-c-play-v24-and-newer) adds entrance and exit effects such as fades, wipes, fly-ins, and zooms, with easing and click-triggered steps; these effects also work on slides without a timeline. Its [post process effects](/media/layer-operations#post-process-effects), such as chroma key and color correction, are always applied to a layer's image.

Shows can also be run from two web interfaces served by C-Play, on a screen of the master or on a tablet or phone *(Added in 2.4)*: the [presenter view](/remote-control/web-views#presenter-view) steps through a presentation with slide thumbnails, speaker notes and a timer, and the [movie view](/remote-control/web-views#movie-view) runs a playlist and its sections, with cues that can be prepared before they go live, transitions and a cue list.

<div style={{display: 'flex', flexWrap: 'wrap', gap: '1rem', alignItems: 'flex-start'}}>
  <Link to="/remote-control/web-views#presenter-view" style={{flex: '1 1 300px'}}><img src={require('@site/static/assets/ui/presenter_view.png').default} alt="Presenter view" style={{width: '100%'}} /></Link>
  <Link to="/remote-control/web-views#movie-view" style={{flex: '1 1 300px'}}><img src={require('@site/static/assets/ui/movie_view_live.png').default} alt="Movie view" style={{width: '100%'}} /></Link>
</div>

### Technical features

- Runs a Qt/QML UI application on the master computer and a small non-UI GLFW/SGCT application on the nodes/clients (see [Setup C-Play](/setup)).

- [Sync](/playback/sync) playback, loading and other properties between master and clients.

- Audio is output either on the **master** or on the **nodes**, depending on the [audio settings](/settings/audio). Master output is the default; output on nodes is enabled with *Enable audio on nodes* *(added in 2.2)*.

- Change of audio output device is supported, and C-Play is pre-built with ["JACK"](/setup/audio#jack-low-latency-up-to-64-or-128-channels), which opens for multi-channel low-latency output to for instance ASIO devices. Audio output through JACK supports at least 64 output channels.

- Loading [external audio files](/media/audio) as multiple tracks (see [naming of external files](/setup/audio#naming-of-external-files)).

- Editing and saving [playlists](/media/cplaylist) and [playfiles](/media/cplayfile) including all necessary parameters.

- Configure ["sections"](/media/cplayfile#sections) in an editor to create bookmarks for jumping between clips inside a larger movie.

- C-Play nodes can run [on top of other applications](/system-integration/on-top). On the master, viewing your video or a layer on a [secondary monitor](/playback/views) is also simple and requires no extra decoding resources.

- [HTTP Web API](/remote-control/api), so you can integrate control of C-Play into a custom system.

- [REST Commands](/system-integration/rest-troll-obs) (HTTP and WebSockets) to control other applications, such as OBS Studio which C-Play then can [receive content from](/system-integration/obs-ndi).

- [NDI output](/system-integration/ndi-output) of the main video and individual presentation layers, so other applications (e.g. OBS Studio) can receive C-Play content over the network *(Added in 2.4)*.

- [Stream presentation layers](/playback/node-streaming) from the master to all nodes over UDP multicast or NDI, so each layer is rendered once on the master and displayed on every node without decoding it again (frame-locked synchronization is available with UDP multicast) *(Added in 2.4)*.

- Optional [MediaMTX](https://github.com/bluenviron/mediamtx) [integration](/system-integration/mediamtx) to fetch available live streams from a server and add them as Stream or WebRTC layers *(Added in 2.4)*.

- Tested and used on Windows 10/11, in domes and other big arenas. C-Play has also been compiled and tested on Linux (Fedora).

## Guides
1. [Install C-Play](/install)
1. [Setup C-Play](/setup)
1. [Media structure](/media)
1. [Settings](/settings)
1. [Playback features](/playback)
1. [Remote control](/remote-control)
1. [System integration](/system-integration)
1. [Build from code](/build)
1. [Versions](/versions)

## Launcher
To launch the application on master+nodes, we use our own application called [C-Troll](https://github.com/c-toolbox/C-Troll). See [REST + C-Troll + OBS](/system-integration/rest-troll-obs#launch-obs-portable-through-c-troll) for an example.

## Backend
C-Play is an open source cluster video player, based on these open source projects:

- [SGCT](https://sgct.github.io/) - Our own simple graphics cluster toolkit
- [LibMPV](https://github.com/mpv-player/mpv) - command line video player, using FFmpeg
- [FFmpeg](https://github.com/FFmpeg/FFmpeg) - The one and only video decoder/encoder
- [Haruna](https://github.com/g-fb/haruna) - Qt/QML UI for MPV

Optional libraries in current C-Play builds include:

- [NDI](https://ndi.video/for-developers/ndi-sdk/) - Support frame-synced NDI streams, video and audio
- [OMT](https://openmediatransport.org/) (Open Media Transport) - Support frame-synced OMT video and audio streams
- [libdatachannel](https://github.com/paullouisageneau/libdatachannel) - WebRTC data channels for pulling WHEP live streams *(Added in 2.4)*
- [Poppler](https://poppler.freedesktop.org/) - For rendering PDF pages
- [SAIL](https://sail.software/) - For more extensive image decoding

# License
C-Play is licensed under the [GNU General Public License v3.0](https://choosealicense.com/licenses/gpl-3.0/)

# Contact
For any questions or further information about the C-Play project, [erik.sunden@liu.se](mailto:erik.sunden@liu.se).
