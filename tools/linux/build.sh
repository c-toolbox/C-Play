#!/usr/bin/env bash
# Configures and builds C-Play on Linux. The build and install trees live on the Linux
# filesystem (default ~/build), which is much faster than /mnt/<drive> in WSL.
#
#   tools/linux/build.sh              configure (first time) + build + install
#   tools/linux/build.sh --reconfigure
#   BUILD_TYPE=Debug tools/linux/build.sh
#   CPLAY_CMAKE_ARGS="-DBUILD_CPLAY_WITH_POPPLER=ON" tools/linux/build.sh
set -euo pipefail

SRC_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
BUILD_TYPE="${BUILD_TYPE:-RelWithDebInfo}"
BUILD_DIR="${BUILD_DIR:-$HOME/build/c-play-linux-${BUILD_TYPE,,}}"
INSTALL_DIR="${INSTALL_DIR:-$HOME/build/c-play-linux-install}"
export VCPKG_ROOT="${VCPKG_ROOT:-$HOME/vcpkg}"

if [[ "${1:-}" == "--reconfigure" ]]; then
    rm -f "$BUILD_DIR/CMakeCache.txt"
fi

if [[ ! -f "$BUILD_DIR/CMakeCache.txt" ]]; then
    # shellcheck disable=SC2086
    cmake -S "$SRC_DIR" -B "$BUILD_DIR" -G Ninja \
        -DCMAKE_BUILD_TYPE="$BUILD_TYPE" \
        -DCMAKE_INSTALL_PREFIX="$INSTALL_DIR" \
        -DVCPKG_TARGET_TRIPLET=x64-linux \
        -DCPLAY_INSTALL_BUILD_BY_DEFAULT=OFF \
        -DBUILD_CPLAY_WITH_WEBVIEW=OFF \
        ${CPLAY_CMAKE_ARGS:-}
fi

cmake --build "$BUILD_DIR" --parallel
cmake --install "$BUILD_DIR"
