---
title: CMake presets
sidebar_position: 2.5
---

# Configure with CMake presets

`CMakePresets.json` in the C-Play root holds the settings shared by all builds. The paths that differ between machines (Craft, mpv/FFmpeg, SDKs) go in your own `CMakeUserPresets.json` next to it, which git ignores. Visual Studio, Qt Creator and VS Code list the presets from both files when you open the C-Play folder, and on the command line:

```sh
cmake --list-presets
cmake --preset <name>
cmake --build --preset <name>
cmake --install <build folder> --config Release
```

## Shared presets

| Preset | Use |
| --- | --- |
| `windows-base` (hidden) | Visual Studio 2026, x64, vcpkg triplet `x64-windows`. Options keep their defaults. |
| `windows-full` (hidden) | `windows-base` with the optional backends of a release build: NDI, ZXing, OMT, capture cards, WebRTC, Poppler, SAIL, Wuffs and OpenSSL. |
| `linux` | Ninja, RelWithDebInfo, triplet `x64-linux`, in `~/build`. Used by `tools/linux/build.sh`. Needs `VCPKG_ROOT`: run `source tools/linux/env.sh` first. |

The Windows presets build in `<parent of the checkout>/builds/<checkout folder>-<preset>` and install to `<parent>/install/<checkout folder>-<preset>`, so several checkouts next to each other do not share build folders.

## Your presets (Windows)

Create `CMakeUserPresets.json` with a hidden preset for what is the same on your machine, and one small preset per Qt / FFmpeg / mpv combination:

```json
{
  "version": 6,
  "configurePresets": [
    {
      "name": "local",
      "hidden": true,
      "inherits": "windows-full",
      "environment": {
        "NDI_SDK_DIR": "C:/Program Files/NDI/NDI 6 SDK",
        "PATH": "$env{CPLAY_CRAFT_ROOT}/bin;$env{CPLAY_MPV_ROOT}/bin-video;$penv{PATH}"
      },
      "cacheVariables": {
        "CMAKE_PREFIX_PATH": "$env{CPLAY_CRAFT_ROOT}",
        "Libmpv_INCLUDE_DIRS": "$env{CPLAY_MPV_ROOT}/include/mpv",
        "Libmpv_LIBRARIES": "$env{CPLAY_MPV_ROOT}/bin-video/mpv.lib",
        "OMT_ROOT": "D:/OMT/OpenMediaTransport.Binaries.Release.v1.0.0.14",
        "DECKLINK_SDK_ROOT": "D:/Blackmagic/Blackmagic DeckLink SDK 16.0",
        "RGBEASY_ROOT": "D:/Datapath/RGBEASY",
        "CPLAY_WUFFS_ROOT": "D:/Google/wuffs"
      }
    },
    {
      "name": "qt6-ffmpeg5-mpv36",
      "displayName": "Qt 6 (Craft), FFmpeg 5.1, mpv 0.36",
      "inherits": "local",
      "environment": {
        "CPLAY_CRAFT_ROOT": "D:/Craft/VS2026_qt6",
        "CPLAY_MPV_ROOT": "D:/FFmpeg/mas2026_ff51_mpv36/local64"
      }
    }
  ],
  "buildPresets": [
    { "name": "qt6-ffmpeg5-mpv36", "configurePreset": "qt6-ffmpeg5-mpv36", "configuration": "Release" }
  ]
}
```

- `CPLAY_CRAFT_ROOT` is the Craft installation from the [Craft Guide](/build/craft), `CPLAY_MPV_ROOT` the `local64` folder of the media-autobuild_suite from the [Build MPV and FFMPEG Guide](/build/mpv_ffmpeg). The FFmpeg tree for WebRTC is derived from the mpv library.
- The `PATH` entry puts that Craft and mpv first while configuring and building with the preset, so other Craft or FFmpeg installations on your `PATH` are not picked up. It does not apply when you build from a generated `.sln` outside of CMake.
- Inherit from `windows-base` instead of `windows-full` to build without the optional SDKs, and set single options in `cacheVariables`, for example `"BUILD_CPLAY_WITH_CAPTURE": "OFF"` or `"CPLAY_FAST_QML_BUILD": "ON"` for faster development builds.
- With Visual Studio 2022, add `"generator": "Visual Studio 17 2022"` to `local`.
- Set `installDir` in a preset to install somewhere else. For a deployable folder, see the [Deploy Guide](/build/deploy).
