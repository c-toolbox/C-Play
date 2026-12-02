#!/usr/bin/env bash
# Installs vcpkg (default ~/vcpkg, on the Linux filesystem for speed) and the SGCT dependencies
# that Ubuntu does not package with CMake configs. Everything else (Qt, KF6, mpv, glfw, freetype,
# png, ...) comes from the system, see tools/linux/install-deps.sh.
set -euo pipefail

VCPKG_ROOT="${VCPKG_ROOT:-$HOME/vcpkg}"
SRC_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"

if [[ ! -x "$VCPKG_ROOT/vcpkg" ]]; then
    [[ -d "$VCPKG_ROOT/.git" ]] || git clone https://github.com/microsoft/vcpkg.git "$VCPKG_ROOT"
    "$VCPKG_ROOT/bootstrap-vcpkg.sh" -disableMetrics
fi

"$VCPKG_ROOT/vcpkg" install --triplet x64-linux \
    --overlay-ports="$SRC_DIR/src/sgct/support/vcpkg/ports" \
    "glad[extensions,loader]" scnlib json-schema-validator stbimage minizip

echo "Done. export VCPKG_ROOT=$VCPKG_ROOT"
