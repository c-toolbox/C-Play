---
title: MSYS2 (UCRT64) build
sidebar_position: 6
---

# Build C-Play with MSYS2 UCRT64 instead of Craft

The default Windows build uses Visual Studio, with Qt6/KF6 from [Craft](/build/craft) and mpv built with MSYS2 ([MPV and FFmpeg](/build/mpv_ffmpeg)). As an alternative, everything can come from [MSYS2](https://www.msys2.org/) in its UCRT64 environment: GCC, CMake and Ninja, Qt6 and KDE Frameworks 6 as MSYS2 packages, mpv and FFmpeg, JACK2 and PortAudio. Nothing has to be built with Craft, and no Visual Studio is needed.

Scripts for this are in `tools/windows` in the C-Play source. They are bash scripts that run in a UCRT64 shell; `tools\windows\ucrt64.ps1` runs them from PowerShell. Run them from the C-Play folder:

```powershell
tools\windows\install-msys2.ps1
tools\windows\ucrt64.ps1 tools/windows/install-deps.sh
tools\windows\ucrt64.ps1 tools/windows/setup-vcpkg.sh
tools\windows\ucrt64.ps1 tools/windows/build-mpv.sh
tools\windows\ucrt64.ps1 tools/windows/build.sh
tools\windows\ucrt64.ps1 tools/windows/run.sh
```

| Script | What it does |
| --- | --- |
| `install-msys2.ps1` | Installs MSYS2 (to `C:\msys64`, or `-Msys2Root <folder>`) if it is not there, and updates it. Skip it when MSYS2 is already installed. |
| `ucrt64.ps1` | Runs a command in a UCRT64 shell in the current folder, or opens one when given no command. Uses `MSYS2_ROOT`, or `C:\msys64`. |
| `install-deps.sh` | Installs the toolchain, CMake, Ninja, Qt6, KF6, Breeze, mpv, FFmpeg, JACK2, PortAudio, yt-dlp, and the SGCT dependencies that MSYS2 packages. |
| `setup-vcpkg.sh` | Installs the SGCT dependencies MSYS2 lacks (glad, json-schema-validator, stbimage, minizip) with vcpkg, for the `x64-mingw-dynamic` triplet. Uses `VCPKG_ROOT`, or clones vcpkg to `~/vcpkg`. |
| `build-mpv.sh` | Optional. Builds FFmpeg (with JACK and NVDEC) and mpv (with JACK, shared libmpv) from the MSYS2 recipes, and installs them in place of the stock packages. |
| `build.sh` | Configures, builds and installs C-Play with Ninja. |
| `run.sh` | Starts the installed C-Play as a master and one local node, like the `help/sgct` launchers. |
| `package.sh` | Deploys C-Play with its dependencies to a folder and builds the NSIS installer and zip there (see [Package for other machines](#package-for-other-machines)). |

The scripts can also be run directly in a UCRT64 shell (`ucrt64.exe`), for example `tools/windows/build.sh`.

## Build and install folders

`build.sh` builds in `<C-Play>/../builds/msys2-ucrt64-relwithdebinfo` and installs to `<C-Play>/../builds/msys2-ucrt64-install`. Set these to change it:

- `BUILD_TYPE`: CMake build type, default `RelWithDebInfo`.
- `BUILD_DIR`, `INSTALL_DIR`: build and install folders.
- `CPLAY_CMAKE_ARGS`: more CMake options, for example `-DBUILD_CPLAY_WITH_POPPLER=ON`.

Run `build.sh --reconfigure` to configure again from scratch.

The installed C-Play uses the Qt, KF6 and mpv DLLs in the UCRT64 `bin` folder and the vcpkg DLLs in `<vcpkg>/installed/x64-mingw-dynamic/bin`. `run.sh` starts it with both on `PATH`.

## Package for other machines

`package.sh <folder>` deploys C-Play to `<folder>/bin` so it runs without MSYS2, then builds `C-Play_<version>.exe` (NSIS) and `C-Play_<version>.zip` in that folder:

```powershell
tools\windows\ucrt64.ps1 tools/windows/package.sh D:/C-Play/_installs/c-play-msys2
```

It turns on `CPLAY_INSTALL_DEPENDENCIES` (see [Deploy](/build/deploy)) for the `build.sh` build tree and installs there, then sets the tree back. With MinGW, the install step:

- finds the DLLs of C-Play, `mpv.exe`, `ffmpeg.exe` and the deployed Qt/KF plugins and QML modules with `objdump`, in the UCRT64 `bin` folder and the vcpkg `bin` folder. It does not copy the whole UCRT64 `bin` folder.
- copies the plugins and QML modules from `share/qt6` and writes a `qt.conf` that points Qt at them.
- leaves out MSYS2's `yt-dlp.exe`, which needs MSYS2's Python. To include a standalone yt-dlp, add `CPLAY_CMAKE_ARGS="-DYtDlp_EXECUTABLE=<folder>/yt-dlp.exe"`.

The folder must be new or empty; `--force` deploys over an existing one. `makensis` comes from `install-deps.sh` (the MSYS2 `nsis` package), or from a Windows NSIS install. No Visual C++ runtime is needed: the GCC runtime DLLs are deployed with the rest.

## Web views

The [web views](/build/web-views) are built with the Windows [Node.js](https://nodejs.org) and pnpm, not with MSYS2's Node.js: the bundler (rolldown, used by Vite) has no native module for MSYS2's Node.js, which is a MinGW build. The scripts put the Windows Node.js (`C:\Program Files\nodejs`) and pnpm (`%LOCALAPPDATA%\pnpm`, `%APPDATA%\npm`) on `PATH` when they are installed. Without them, build each `web/<view>` by hand with `pnpm install && pnpm build`.

## mpv and FFmpeg

`install-deps.sh` installs the stock MSYS2 mpv and FFmpeg. `build-mpv.sh` does [Option 1 of the MPV and FFmpeg guide](/build/mpv_ffmpeg#option-1-build-mpv-and-ffmpeg-from-mingw-packages) by script: it clones [MINGW-packages](https://github.com/msys2/MINGW-packages) to `~/MINGW-packages` (or uses `MINGW_PACKAGES_DIR`), copies the `ffmpeg` and `mpv` recipes to `~/cplay-mpv`, adds these options to them, and builds and installs the packages:

- FFmpeg: `--enable-libjack`, `--enable-cuda`, `--enable-cuvid` and `--enable-nvdec`.
- mpv: `-Djack=enabled` and `-Ddefault_library=shared`.

Run `build-mpv.sh ffmpeg` or `build-mpv.sh mpv` to build only one of them, and `build-mpv.sh --update` to pull MINGW-packages first. C-Play links to libmpv directly in a MinGW build, so no import library has to be made as with Visual Studio.

`install-deps.sh` keeps FFmpeg and mpv packages that were built locally when it upgrades MSYS2. Run `build-mpv.sh` again after an upgrade, so that they are built against the upgraded libraries.

## Not in a MinGW build

These need libraries that MSYS2 does not have, and `build.sh` turns them off:

- The [web views](/build/web-views) in a C-Play window and the Web layer (Qt WebEngine is not in MSYS2). The web views still open in a browser app window.
- Spout, in C-Play and SGCT.
- SGCT's NDI and Scalable SDK support.
- The Vulkan engine (`BUILD_CPLAY_WITH_VULKAN_ENGINE`), and NDI, OMT, MDK and the capture card SDKs in C-Play, which are off by default, have only been built with Visual Studio.

Use the Visual Studio build with Craft for these.
