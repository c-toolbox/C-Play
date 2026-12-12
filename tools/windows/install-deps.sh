#!/usr/bin/env bash
# Installs the MSYS2 UCRT64 packages needed to build and run C-Play with MinGW (GCC): the
# toolchain, CMake/Ninja, Qt6 and KDE Frameworks 6 (instead of Craft), mpv/FFmpeg, JACK2,
# PortAudio and most of SGCT's dependencies. Run it in a UCRT64 shell, or from PowerShell:
#
#   tools\windows\ucrt64.ps1 tools/windows/install-deps.sh
#
# SGCT dependencies that MSYS2 does not package (glad, json-schema-validator, stbimage, minizip
# with CMake config) come from vcpkg, see tools/windows/setup-vcpkg.sh. The stock mpv/FFmpeg are
# installed here; tools/windows/build-mpv.sh replaces them with builds that have JACK and NVDEC.
#
# Not available in MSYS2, so not part of a MinGW build: Qt WebEngine (C-Play window for the web
# views and the Web layer), Spout2, and the MSVC-only NDI/Scalable SDK libraries in SGCT.
set -euo pipefail
# shellcheck source=env.sh
source "$(dirname "${BASH_SOURCE[0]}")/env.sh"

P="$MINGW_PACKAGE_PREFIX"
PACKAGES=(
    base-devel git patch unzip zip
    "$P-toolchain" "$P-cmake" "$P-ninja" "$P-pkgconf"

    # Qt6 / KF6 (what Craft builds for the Visual Studio setup)
    "$P-qt6-base" "$P-qt6-declarative" "$P-qt6-quick3d" "$P-qt6-5compat" "$P-qt6-websockets"
    "$P-qt6-shadertools" "$P-qt6-svg" "$P-qt6-imageformats" "$P-qt6-tools" "$P-qt6-translations"
    "$P-extra-cmake-modules" "$P-kcolorscheme" "$P-kconfig" "$P-kcoreaddons" "$P-kdoctools"
    "$P-kfilemetadata" "$P-ki18n" "$P-kiconthemes" "$P-kio" "$P-kirigami" "$P-kwindowsystem"
    "$P-kxmlgui" "$P-breeze" "$P-breeze-icons" "$P-qqc2-desktop-style"

    # Playback and audio
    "$P-mpv" "$P-ffmpeg" "$P-jack2" "$P-portaudio" "$P-yt-dlp"

    # SGCT
    "$P-freetype" "$P-glfw" "$P-glm" "$P-libpng" "$P-nlohmann-json" "$P-openxr-sdk"
    "$P-scnlib" "$P-tinyxml2" "$P-zlib" "$P-vulkan-headers" "$P-vulkan-loader"

    # Optional features (BUILD_CPLAY_WITH_ZXING / _POPPLER / _OPENSSL)
    "$P-zxing-cpp" "$P-poppler" "$P-openssl"

    # Installer for tools/windows/package.sh
    "$P-nsis"
)

# FFmpeg/mpv built by tools/windows/build-mpv.sh (or by hand with makepkg-mingw) have no packager.
# Keep them through the upgrade; rebuild them afterwards so they match the upgraded libraries.
IGNORE=()
for pkg in "$P-ffmpeg" "$P-mpv"; do
    if pacman -Qi "$pkg" 2>/dev/null | grep -q '^Packager *: Unknown Packager'; then
        IGNORE+=(--ignore "$pkg")
        echo "Keeping locally built $pkg (rebuild it with tools/windows/build-mpv.sh after upgrades)"
        kept=()
        for p in "${PACKAGES[@]}"; do [[ "$p" == "$pkg" ]] || kept+=("$p"); done
        PACKAGES=("${kept[@]}")
    fi
done

# MSYS2 does not support partial upgrades, so upgrade everything before installing. When this
# updates the MSYS2 core (msys2-runtime, pacman) it stops early: just run this script again.
pacman -Syu --noconfirm "${IGNORE[@]}"
pacman -S --needed --noconfirm "${PACKAGES[@]}"

# The web views are built with the Windows Node.js and pnpm (see env.sh), not MSYS2's.
if ! command -v node >/dev/null || ! command -v pnpm >/dev/null; then
    echo "Note: install Node.js (https://nodejs.org) and pnpm on Windows to build the web views;" \
         "without them, build web/<view> by hand (pnpm install && pnpm build)."
fi

echo "Done. Next: tools/windows/setup-vcpkg.sh, then (optional) tools/windows/build-mpv.sh, then tools/windows/build.sh"
