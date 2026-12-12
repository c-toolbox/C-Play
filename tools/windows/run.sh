#!/usr/bin/env bash
# Runs the C-Play that tools/windows/build.sh installed, with the Qt, KF6 and mpv DLLs from MSYS2
# UCRT64 (its bin folder is on PATH in a UCRT64 shell). Run it in a UCRT64 shell, or from PowerShell:
#
#   tools\windows\ucrt64.ps1 tools/windows/run.sh                       master and one local node (master_and_node_simple.json)
#   tools\windows\ucrt64.ps1 tools/windows/run.sh fisheye               master_and_node_fisheye.json (also: wide, auto_2D3D)
#   tools\windows\ucrt64.ps1 tools/windows/run.sh path/to/config.json   any SGCT config with the master as node 0, a node as node 1
#   tools\windows\ucrt64.ps1 tools/windows/run.sh --master-only [cfg]   only the master UI
#
# Logs go to bin/data/log/master.txt and node.txt. Same as the help/sgct/C-Play-master-and-node-*.bat
# launchers of a Visual Studio build.
set -euo pipefail
# shellcheck source=env.sh
source "$(dirname "${BASH_SOURCE[0]}")/env.sh"
BIN_DIR="$INSTALL_DIR/bin"
# DLLs of the SGCT dependencies from vcpkg. After the UCRT64 bin folder, so that DLLs both have
# (zlib) are taken from MSYS2, like Qt's.
PATH="$PATH:$(cygpath -u "$VCPKG_ROOT")/installed/$CPLAY_VCPKG_TRIPLET/bin"

MASTER_ONLY=0
if [[ "${1:-}" == "--master-only" ]]; then
    MASTER_ONLY=1
    shift
fi

CONFIG="${1:-simple}"
if [[ ! -f "$CONFIG" ]]; then
    case "$CONFIG" in
        simple|fisheye|wide) CONFIG="$BIN_DIR/master_and_node_$CONFIG.json" ;;
        auto_2D3D|2D3D)      CONFIG="$BIN_DIR/master_and_auto_2D3D_node.json" ;;
        *) echo "Unknown config: $CONFIG" >&2; exit 1 ;;
    esac
fi
CONFIG="$(cygpath -m "$(realpath "$CONFIG")")"

cd "$BIN_DIR"
NODE_PID=""
if [[ $MASTER_ONLY -eq 0 ]]; then
    ./C-Play.exe --config "$CONFIG" --local 1 --client --loglevel info --logfile node.txt &
    NODE_PID=$!
    trap '[[ -n "$NODE_PID" ]] && kill "$NODE_PID" 2>/dev/null || true' EXIT
fi
./C-Play.exe --config "$CONFIG" --local 0 --loglevel info --logfile master.txt
