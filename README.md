# C-Play : Cluster Media Player

C-Play is an open source cluster media player, useful for video playback and presentations in immersive environments, such as domes and powerwalls.

![C-Play v2.4 demo](docs/static/assets/Cplay-v2-4-demo.gif)

# Documentation

https://c-toolbox.github.io/C-Play/

For 2.5.0 Beta 29, see the [cluster upgrade and rehearsal guide](docs/docs/versions/v_2_5.md). Frame sync defaults to the 8K preset. Install one build across the cluster and [verify the video copies](tools/sync-test/README.md#checking-video-copies-before-a-show) before the show.

For preparing videos and image sequences, including per-window outputs for an SGCT installation, use [C-Slice](https://c-toolbox.github.io/C-Slice/). See the [C-Play video preparation guide](https://c-toolbox.github.io/C-Play/media/video/#prepare-videos-with-c-slice) for the playback workflow.

# Content features
These are just some features that set C-Play apart from other media and video players:

C-Play supports media that is:

- Stereoscopic (Side-by-side or Top-Bottom) and Monoscopic

- 180 fulldome / fisheye

- 360 equirectangular or equiangular cubemap (common on YouTube)

- Any "flat" media with arbitrary aspect ratio

Primary media, such as video and images, is easily opened and configured through playfiles and added to playlists for a standard media player setup.
An additional powerful feature in C-Play is the presentation tool, where you can add an arbitrary number of layers within slides using numerous inputs, such as:

- *Images* (PNG, JPG, TIFF, WEBP etc)

- *PDF* (Common export format from PPT)

- *Videos* (H264, HEVC/H265, AV1, H.266/VVC, VP9 etc)

- *MultiVideo* (Multiple synchronized videos with per-node files and separate mappings, including left/right eye views)

- *Audio* (WAV, AAC, MP3 etc)

- *NDI* or *OMT* (Live video/audio over the network)

- *Spout* (GPU video shared by another local Windows application)

- *DirectShow* (Windows cameras, capture devices, or media played through system decoders)

- *Capture* (Capture card inputs through supported vendor SDKs: Datapath and Blackmagic)

- *Streams* (Live streaming over SRT (UDP) or RTSP, and other MPV-compatible live inputs)

- *YouTube* (Single video URLs played with full player controls, resolved by yt-dlp)

- *WebRTC* (Low-latency streaming from anywhere, e.g. remote guests through VDO.Ninja)

- *Web* (Web pages, such as WebGL dome applications, HTML overlays or information pages)

- *Text* (With custom fonts, also used for subtitles)

- *Shader* (Moving graphics drawn by the graphics card of every machine, from ISF or GLSL files)

- *Control* (Automate C-Play playback, loading, fades, and orientation)

- *REST* (Send HTTP or WebSocket commands to external applications and systems)

- *TCP* (Trigger saved commands through persistent device connections)

With the layer types above, you can make it almost as easy as using PowerPoint to create an immersive presentation.

# Technical features

- Runs a Qt/QML UI application on the master computer and a small non-UI GLFW/SGCT application on the nodes/clients.

- Sync playback, loading and other properties between master and clients.

- Playing audio is usually performed on master *(Support for node audio is added in 2.2)*. Change of audio output is supported, and C-Play is pre-built with "JACK", which opens for multi-channel low-latency output to for instance ASIO devices.

- Loading external audio files as multiple tracks.

- Editing and saving playlists and playfiles including all necessary parameters.

- Configure "sections" in an editor to create bookmarks for jumping between clips inside a larger movie.

- C-Play nodes can run on top of other applications. On the master, viewing your video or a layer on a secondary monitor is also simple and requires no extra decoding resources.

- HTTP Web API, so you can integrate C-Play control into a custom system.

- REST Commands (HTTP and WebSockets) to control other applications, such as OBS Studio which C-Play then can receive content from.

- Tested and used on Windows 10/11, in domes and other big arenas. C-Play has also been compiled and tested on Linux (Fedora).

## Backend
C-Play is an open source cluster video player, based on these open source projects:

- [SGCT](https://sgct.github.io/) - Our own simple graphics cluster toolkit
- [LibMPV](https://github.com/mpv-player/mpv) - command line video player, using FFmpeg
- [FFmpeg](https://github.com/FFmpeg/FFmpeg) - The one and only video decoder/encoder
- [Haruna](https://github.com/g-fb/haruna) - Qt/QML UI for MPV

Optional libraries in current C-Play builds include:

- [NDI](https://ndi.video/for-developers/ndi-sdk/) - Support frame-synced NDI streams, video and audio
- [OMT](https://openmediatransport.org/) (Open Media Transport) - Support OMT video and audio streams
- [libdatachannel](https://github.com/paullouisageneau/libdatachannel) - WebRTC/WHEP input layer
- [Poppler](https://poppler.freedesktop.org/) - For rendering PDF pages
- [Wuffs](https://github.com/google/wuffs) & [Sail](https://sail.software/) - For more extensive image decoding
# Build on Windows

- Use the [Craft Guide](https://c-toolbox.github.io/C-Play/build/craft/) to install all dependencies for the UI, including Qt and KDE Frameworks libraries.

- Use the [Build FFMPEG and MPV Guide](https://c-toolbox.github.io/C-Play/build/mpv_ffmpeg/) guide to build FFmpeg and MPV with JACK+portaudio support.

- Install optional libraries such as NDI, OMT, and Poppler, for network video/audio and PDF support, either through installers or using vcpkg where available.

- Configure C-Play with CMake.

- It is also good practice to follow the [Deploy Guide](https://c-toolbox.github.io/C-Play/build/deploy/) to copy the build and its dependencies into a single binary folder.

- Build in Visual Studio (we currently use 2026), or whichever IDE you prefer.

## Regression tests

With `BUILD_TESTING=ON` in an existing player build, run
`cmake --build <build-dir> --config RelWithDebInfo --target check-cplay`.
This builds the test executables, runs CTest and writes `cplay-results.xml` in the build directory.

For a [standalone test build](tests/README.md), only CMake, a C++23 compiler, Qt Core, GLM and nlohmann/json are needed.

The optional [local cluster tests](tests/README.md#local-cluster-integration-tests) run one master and two render nodes on the same machine. Use `check-playback` for play, pause, seeks and looping, or `check-cluster` to also test loops with sound, looping sections, videos in slides, frame sync, node restarts, corrupt media, transitions and rapid commands.

On an NVIDIA test machine, run `check-playback-decoders` before release to compare H.264 software decoding with NVDEC. The test verifies the active decoder on each player.
