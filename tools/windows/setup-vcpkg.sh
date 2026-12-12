#!/usr/bin/env bash
# Installs the SGCT dependencies that MSYS2 does not package (or packages without the CMake config
# SGCT needs) with vcpkg, built by MinGW for the x64-mingw-dynamic triplet. Everything else (Qt,
# KF6, mpv, glfw, freetype, png, ...) comes from MSYS2, see tools/windows/install-deps.sh.
# Run it in a UCRT64 shell, or from PowerShell:
#
#   tools\windows\ucrt64.ps1 tools/windows/setup-vcpkg.sh
#
# Uses the vcpkg in VCPKG_ROOT (the Windows one works; the MinGW triplet is installed next to the
# x64-windows packages of a Visual Studio build), or clones one to ~/vcpkg.
set -euo pipefail
# shellcheck source=env.sh
source "$(dirname "${BASH_SOURCE[0]}")/env.sh"

if [[ ! -x "$VCPKG_ROOT/vcpkg.exe" ]]; then
    [[ -d "$VCPKG_ROOT/.git" ]] || git clone https://github.com/microsoft/vcpkg.git "$VCPKG_ROOT"
    "$VCPKG_ROOT/bootstrap-vcpkg.sh" -disableMetrics
fi

# Classic mode: run outside the C-Play tree, whose src/sgct/vcpkg.json would switch to manifest mode.
cd "$VCPKG_ROOT"
"$VCPKG_ROOT/vcpkg.exe" install \
    --triplet "$CPLAY_VCPKG_TRIPLET" --host-triplet "$CPLAY_VCPKG_TRIPLET" \
    --overlay-ports="$(cygpath -m "$CPLAY_SRC_DIR/src/sgct/support/vcpkg/ports")" \
    "glad[extensions,loader,wgl]" json-schema-validator stbimage minizip

echo "Done. vcpkg: $VCPKG_ROOT (triplet $CPLAY_VCPKG_TRIPLET)"
