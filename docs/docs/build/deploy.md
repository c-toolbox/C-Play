---
title: Deploy C-Play with all dependencies
sidebar_position: 3
---

# Deploy C-Play and build an installer

After building C-Play, install it into a separate staging directory with the Qt/KF, mpv, plugin, QML, and optional-library dependencies it needs. Use a staging directory separate from your source, dependency installations, and existing show installation.

## Configure installation

Set `CMAKE_INSTALL_PREFIX` to the staging directory and enable `CPLAY_INSTALL_DEPENDENCIES`. Reconfigure CMake to expose the dependency-copy options:

| Option | What it copies |
| --- | --- |
| `CPLAY_INSTALL_ITEMS_TO_DATA` | Selected application data, including configuration files, fonts, and media-related resources. |
| `CPLAY_INSTALL_PLUGINS_FROM_CRAFT` | Qt/KDE plugin DLLs from the Craft installation. |
| `CPLAY_INSTALL_QML_FROM_CRAFT` | QML modules and their runtime files from Craft. |
| `CPLAY_INSTALL_GET_RUNTIME_DEPENDENCIES` | DLLs found through CMake's runtime dependency scanner. |
| `CPLAY_INSTALL_DLLS_FROM_PATHS` | DLLs from the directories in `CPLAY_INSTALL_DLLS_FROM_PATH_LIST`, processed in list order. |

The current build does not provide `CPLAY_INSTALL_ITEMS_FROM_DATA` or `CPLAY_INSTALL_PREDEFINED_DLL_LIST`; use the options above.

The source recommends copying DLLs from configured paths on Windows 11, where runtime dependency scanning has caused conflicts. Review `CPLAY_INSTALL_DLLS_FROM_PATH_LIST` for your dependency locations, especially when optional backends are enabled. Avoid mixing DLLs from incompatible versions or build configurations.

When available beside the detected mpv library, `mpv.exe` and `ffmpeg.exe` are copied automatically. A detected yt-dlp executable and its optional `_internal` directory are installed under `bin/plugins/yt-dlp`.

The [shaders that come with C-Play](/media/shaders#shaders-that-come-with-c-play) and their pictures are always installed to `bin/data/shaders`, also without `CPLAY_INSTALL_DEPENDENCIES`. They replace files with the same names.

With the [web views](/build/web-views), the built web apps are installed to `bin/data/web`. With Qt WebView, the Qt WebEngine helper process, resources and locales are copied as well. Test the presenter and movie views on the staged application, both in the C-Play window and from another device.

## Install and verify the staged application

Run the **INSTALL** target in Visual Studio, or use the matching configuration from the command line:

```powershell
cmake --build build --config Release
cmake --install build --config Release
```

Replace `build` with your CMake build directory. The staged executable and runtime files are placed under `CMAKE_INSTALL_PREFIX/bin`.

Launch from that `bin` directory so relative `data/` paths resolve correctly. Test startup, file playback, audio, QML dialogs, and each optional input used in your show. Also test on a machine without the development environment's dependency directories on `PATH`.

Windows keeping a DLL locked while C-Play runs is not a complete dependency check: delayed plugins and codecs may only load when their features are used. If reducing package size, work on a copy of the staging directory and retest every required feature after removing files.

## Build an installer

1. Install NSIS on the packaging machine.
2. Run **INSTALL** to populate the staging directory. It also copies the generated `CPlay_Pack_Installer.nsi` and `CPlay_Pack_Zip.bat` scripts to its root.
3. Compile `CPlay_Pack_Installer.nsi` with NSIS from the staging directory, where `bin/` and `LICENSE.txt` are available. The script packages the staged `bin/` tree.
4. Test the installer on a separate machine before distributing it to the cluster.

For MSVC deployments, place `VC_redist.x64.exe` in `bin/` before packaging if the target machines need the Visual C++ runtime. NSIS runs the bundled redistributable before registering file types and removes the redistributable installer afterwards. ZIP users can run it directly.

For a ZIP distribution, use the generated `CPlay_Pack_Zip.bat` script and verify the extracted application in the same way.

## Windows file associations

The Windows build places `file-associations.exe` beside `C-Play.exe` in both packages. Keep it with the player and its Qt Core runtime. NSIS selects **Register C-Play file types for this user** by default. The helper stays installed even if that option is cleared.

Double-click the helper to choose the file types for the adjacent player and optionally open Windows Default apps. For a scripted deployment, use the same silent commands as the installer and uninstaller.

```powershell
# Register this folder for the current Windows user.
.\file-associations.exe --register-file-types

# Also register these video files.
.\file-associations.exe --register-file-types mp4 mkv mov

# Before removing a portable copy, remove only registrations still pointing to it.
.\file-associations.exe --unregister-file-types
```

`--register-file-types` always registers C-Play's own files and keeps the video files chosen earlier, also when they were registered for another folder. Without video extensions, both commands also work with `C-Play.exe`. Windows preserves existing user choices for other apps.

The video formats are listed in `src/utils/documenttypes.h`. A format added there appears in the helper and is accepted when Explorer opens it.

Explorer reads the document icons from `C-Play.exe`. After replacing a portable build, run the helper again to refresh the icons. To change the artwork, edit and run `tools/windows/generate-file-icons.ps1` on Windows, then rebuild the player with the updated icons in `data/images/filetypes/`. Keep the resource IDs in `ids.h` stable across releases.

To check the registration, [choose C-Play in Default apps](/install#open-c-play-files-from-windows-explorer) and double-click a presentation in Explorer. Then open a playlist from Explorer and check that it appears in the same master window. To test a portable or cluster build, launch that master from a different folder, switch to Explorer and repeat the check without changing the registered copy. Cluster launch commands with explicit options continue to start their own processes.
