#!/usr/bin/env bash
# Runs an installed C-Play (see tools/linux/build.sh) on Linux / WSL2.
#
#   tools/linux/run.sh                       master and one local node (master_and_node_simple.json)
#   tools/linux/run.sh fisheye               master_and_node_fisheye.json (also: wide, auto_2D3D)
#   tools/linux/run.sh path/to/config.json   any SGCT config with the master as node 0, a node as node 1
#   tools/linux/run.sh --master-only [cfg]   only the master UI
#
# Logs go to bin/data/log/master.txt and node.txt. CPLAY_NODE_GDB=1 runs the node under gdb and
# writes a backtrace of all threads to bin/data/log/node-gdb.txt when it crashes.
#
# Same as the help/sgct/C-Play-master-and-node-*.bat launchers on Windows.
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
# shellcheck source=env.sh
source "$SCRIPT_DIR/env.sh"
INSTALL_DIR="${INSTALL_DIR:-$HOME/build/c-play-linux-install}"
BIN_DIR="$INSTALL_DIR/bin"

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
CONFIG="$(realpath "$CONFIG")"

cd "$BIN_DIR"
NODE_PID=""
if [[ $MASTER_ONLY -eq 0 ]]; then
    NODE_ARGS=(--config "$CONFIG" --local 1 --client --loglevel info --logfile node.txt)
    if [[ "${CPLAY_NODE_GDB:-0}" == 1 ]]; then
        gdb -q -batch -iex "set debuginfod enabled on" -ex run -ex "info sharedlibrary" -ex "thread apply all bt 40" --args ./C-Play "${NODE_ARGS[@]}" \
            > data/log/node-gdb.txt 2>&1 &
    else
        ./C-Play "${NODE_ARGS[@]}" &
    fi
    NODE_PID=$!
    trap '[[ -n "$NODE_PID" ]] && kill "$NODE_PID" 2>/dev/null || true' EXIT
fi
./C-Play --config "$CONFIG" --local 0 --loglevel info --logfile master.txt
