#!/usr/bin/env bash
# Configures, builds and installs C-Play with MSYS2 UCRT64 (GCC + Ninja), against Qt6/KF6 and mpv
# from MSYS2. Needs tools/windows/install-deps.sh and tools/windows/setup-vcpkg.sh first.
# Run it in a UCRT64 shell, or from PowerShell:
#
#   tools\windows\ucrt64.ps1 tools/windows/build.sh                configure (first time) + build + install
#   tools\windows\ucrt64.ps1 tools/windows/build.sh --reconfigure
#   BUILD_TYPE=Debug tools/windows/build.sh
#   CPLAY_CMAKE_ARGS="-DBUILD_CPLAY_WITH_POPPLER=ON" tools/windows/build.sh
#
# Build tree: $BUILD_DIR (default <C-Play>/../builds/msys2-ucrt64-relwithdebinfo), installed to
# $INSTALL_DIR (default <C-Play>/../builds/msys2-ucrt64-install). Start it with tools/windows/run.sh.
#
# Off in this build, as MSYS2 does not have them: the C-Play window for the web views and the Web
# layer (Qt WebEngine), Spout (SGCT and C-Play), and SGCT's NDI/Scalable SDKs (MSVC libraries).
set -euo pipefail
# shellcheck source=env.sh
source "$(dirname "${BASH_SOURCE[0]}")/env.sh"

if [[ "${1:-}" == "--reconfigure" ]]; then
    rm -f "$BUILD_DIR/CMakeCache.txt"
fi

if [[ ! -f "$BUILD_DIR/CMakeCache.txt" ]]; then
    # shellcheck disable=SC2086
    cmake -S "$CPLAY_SRC_DIR" -B "$BUILD_DIR" -G Ninja \
        -DCMAKE_BUILD_TYPE="$BUILD_TYPE" \
        -DCMAKE_INSTALL_PREFIX="$(cygpath -m "$INSTALL_DIR")" \
        -DVCPKG_TARGET_TRIPLET="$CPLAY_VCPKG_TRIPLET" \
        -DVCPKG_HOST_TRIPLET="$CPLAY_VCPKG_TRIPLET" \
        -DVCPKG_APPLOCAL_DEPS=OFF \
        -DCPLAY_INSTALL_BUILD_BY_DEFAULT=OFF \
        -DBUILD_CPLAY_WITH_WEBVIEW=OFF \
        -DBUILD_CPLAY_WITH_WEB_LAYER=OFF \
        -DBUILD_CPLAY_WITH_SPOUT=OFF \
        -DSGCT_SPOUT_SUPPORT=OFF \
        -DSGCT_NDI_SUPPORT=OFF \
        -DSGCT_SCALABLE_SUPPORT=OFF \
        -DSGCT_ENABLE_EDIT_CONTINUE=OFF \
        ${CPLAY_CMAKE_ARGS:-}
fi

cmake --build "$BUILD_DIR" --parallel
cmake --install "$BUILD_DIR"
echo "Done. Run it with tools/windows/run.sh (installed in $(cygpath -m "$INSTALL_DIR"))"
