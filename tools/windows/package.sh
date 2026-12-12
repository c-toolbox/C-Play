#!/usr/bin/env bash
# Deploys the MSYS2 UCRT64 build of C-Play with everything it needs to run on a machine without
# MSYS2 (the DLLs it uses, Qt/KF plugins and QML modules, mpv.exe, ffmpeg.exe, data), then builds
# the NSIS installer and the zip from it, as described in docs/docs/build/deploy.md.
# Run it in a UCRT64 shell, or from PowerShell:
#
#   tools\windows\ucrt64.ps1 tools/windows/package.sh D:/C-Play/_installs/c-play-msys2
#   tools/windows/package.sh <folder> --force       deploy into a folder that is not empty
#
# The folder ends up as <folder>/bin (the application), LICENSE.txt, CPlay_Pack_Installer.nsi,
# CPlay_Pack_Zip.bat, and the installer and zip (C-Play_<version>.exe/.zip). It builds in the
# tools/windows/build.sh build tree (configured by it first when needed), which afterwards installs
# to its usual folder again.
#
# yt-dlp: MSYS2's yt-dlp needs MSYS2's Python and is left out. To include a standalone yt-dlp,
# pass it: CPLAY_CMAKE_ARGS="-DYtDlp_EXECUTABLE=<folder>/yt-dlp.exe" (a PyInstaller onedir build
# brings its _internal folder along)
set -euo pipefail
# shellcheck source=env.sh
source "$(dirname "${BASH_SOURCE[0]}")/env.sh"

PACKAGE_DIR=""
FORCE=0
for arg in "$@"; do
    case "$arg" in
        --force) FORCE=1 ;;
        -*) echo "Unknown option $arg" >&2; exit 2 ;;
        *) PACKAGE_DIR="$arg" ;;
    esac
done
if [[ -z "$PACKAGE_DIR" ]]; then
    echo "Usage: $0 <package folder> [--force]" >&2
    exit 2
fi
PACKAGE_DIR="$(cygpath -u "$PACKAGE_DIR")"
if [[ -d "$PACKAGE_DIR" && -n "$(ls -A "$PACKAGE_DIR")" && $FORCE -eq 0 ]]; then
    echo "$PACKAGE_DIR is not empty (use --force to deploy into it anyway)" >&2
    exit 1
fi
mkdir -p "$PACKAGE_DIR"

if [[ ! -f "$BUILD_DIR/CMakeCache.txt" ]]; then
    "$(dirname "${BASH_SOURCE[0]}")/build.sh"
fi

# Point the install at the package folder with the dependency deployment on, and back afterwards.
# Neither changes how C-Play is compiled, so only the install scripts are regenerated.
restore_build_tree() {
    cmake -S "$CPLAY_SRC_DIR" -B "$BUILD_DIR" \
        -DCMAKE_INSTALL_PREFIX="$(cygpath -m "$INSTALL_DIR")" -DCPLAY_INSTALL_DEPENDENCIES=OFF >/dev/null
}
trap restore_build_tree EXIT
# shellcheck disable=SC2086
cmake -S "$CPLAY_SRC_DIR" -B "$BUILD_DIR" \
    -DCMAKE_INSTALL_PREFIX="$(cygpath -m "$PACKAGE_DIR")" -DCPLAY_INSTALL_DEPENDENCIES=ON ${CPLAY_CMAKE_ARGS:-}
cmake --build "$BUILD_DIR" --parallel
# GCC keeps the debug info of RelWithDebInfo in the executable (hundreds of MB): strip it.
cmake --install "$BUILD_DIR" --strip

cd "$PACKAGE_DIR"
PACK_NAME="$(sed -n 's/^outFile "\(.*\)\.exe"/\1/p' CPlay_Pack_Installer.nsi | tr -d '\r')"
if [[ -z "$PACK_NAME" ]]; then
    echo "No outFile in $PACKAGE_DIR/CPlay_Pack_Installer.nsi" >&2
    exit 1
fi

MAKENSIS="$(command -v makensis || true)"
if [[ -z "$MAKENSIS" ]]; then
    for candidate in "$(cygpath -u "${PROGRAMFILES:-C:/Program Files}")/NSIS/makensis.exe" \
                     "$(cygpath -u "${PROGRAMFILES:-C:/Program Files} (x86)")/NSIS/makensis.exe"; do
        [[ -x "$candidate" ]] && MAKENSIS="$candidate" && break
    done
fi
if [[ -n "$MAKENSIS" ]]; then
    echo "Building $PACK_NAME.exe with $MAKENSIS"
    "$MAKENSIS" -V2 CPlay_Pack_Installer.nsi
else
    echo "makensis not found (pacman -S $MINGW_PACKAGE_PREFIX-nsis): skipping the installer" >&2
fi

# Same layout as CPlay_Pack_Zip.bat: the contents of bin at the top, plus LICENSE.txt.
echo "Building $PACK_NAME.zip"
rm -f "$PACK_NAME.zip"
(cd bin && zip -qr -9 "../$PACK_NAME.zip" .)
zip -q -9 "$PACK_NAME.zip" LICENSE.txt

echo "Done: $(cygpath -m "$PACKAGE_DIR")"
ls -l "$PACK_NAME".*
