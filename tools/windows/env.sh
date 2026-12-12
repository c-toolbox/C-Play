# Common settings for the tools/windows scripts, which build C-Play and its dependencies with
# MSYS2 UCRT64 (GCC, Qt6/KF6 and mpv from MSYS2) instead of Visual Studio + Craft.
# Sourced by the scripts; also usable by hand in a UCRT64 shell:  source tools/windows/env.sh
#
# Overrides (environment variables):
#   VCPKG_ROOT            vcpkg checkout (default: the Windows VCPKG_ROOT, else ~/vcpkg in MSYS2)
#   CPLAY_VCPKG_TRIPLET   vcpkg triplet for the few SGCT dependencies MSYS2 lacks (x64-mingw-dynamic)
#   BUILD_TYPE            CMake build type (RelWithDebInfo)
#   BUILD_DIR             build tree (<C-Play>/../builds/msys2-ucrt64-<build type>)
#   INSTALL_DIR           install tree (<C-Play>/../builds/msys2-ucrt64-install)

if [[ "${MSYSTEM:-}" != UCRT64 ]]; then
    echo "Run this in an MSYS2 UCRT64 shell (ucrt64.exe), or through tools\\windows\\ucrt64.ps1" >&2
    return 1 2>/dev/null || exit 1
fi

CPLAY_SRC_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
CPLAY_PARENT_DIR="$(dirname "$CPLAY_SRC_DIR")"

# Windows-style paths with forward slashes (C:/vcpkg) work both in this shell and for the native
# Windows programs it starts (cmake, vcpkg), so environment variables are exported in that form.
if [[ -n "${VCPKG_ROOT:-}" ]]; then
    VCPKG_ROOT="$(cygpath -m "$VCPKG_ROOT")"
else
    VCPKG_ROOT="$(cygpath -m "$HOME/vcpkg")"
fi
export VCPKG_ROOT
export CPLAY_VCPKG_TRIPLET="${CPLAY_VCPKG_TRIPLET:-x64-mingw-dynamic}"
# The host tools vcpkg builds (vcpkg-cmake etc.) use MinGW too, so no Visual Studio is needed.
export VCPKG_DEFAULT_TRIPLET="$CPLAY_VCPKG_TRIPLET"
export VCPKG_DEFAULT_HOST_TRIPLET="$CPLAY_VCPKG_TRIPLET"

# The Windows Vulkan SDK (VULKAN_SDK, set by its installer) has MSVC libraries; FindVulkan should
# take the MSYS2 Vulkan loader and headers instead.
unset VULKAN_SDK

# Web views: Vite's bundler (rolldown) has no native binding for MSYS2's Node.js, which is a MinGW
# build, so they are built with the Windows Node.js (nodejs.org) and pnpm when these are installed.
for _dir in "$(cygpath -F 38)/nodejs" "${APPDATA:+$(cygpath -u "$APPDATA")/npm}" \
            "${LOCALAPPDATA:+$(cygpath -u "$LOCALAPPDATA")/pnpm}" "${LOCALAPPDATA:+$(cygpath -u "$LOCALAPPDATA")/pnpm/bin}"; do
    if [[ -n "$_dir" && -d "$_dir" && ":$PATH:" != *":$_dir:"* ]]; then
        PATH="$_dir:$PATH"
    fi
done
unset _dir
export PATH

BUILD_TYPE="${BUILD_TYPE:-RelWithDebInfo}"
BUILD_DIR="${BUILD_DIR:-$CPLAY_PARENT_DIR/builds/msys2-ucrt64-${BUILD_TYPE,,}}"
INSTALL_DIR="${INSTALL_DIR:-$CPLAY_PARENT_DIR/builds/msys2-ucrt64-install}"

# MSYS2 package name prefix of this environment (mingw-w64-ucrt-x86_64).
MINGW_PACKAGE_PREFIX="${MINGW_PACKAGE_PREFIX:-mingw-w64-ucrt-x86_64}"
