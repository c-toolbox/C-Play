# Source this before running C-Play on Linux:  source tools/linux/env.sh
export VCPKG_ROOT="${VCPKG_ROOT:-$HOME/vcpkg}"

if grep -qi microsoft /proc/version 2>/dev/null; then
    # WSL2: Mesa otherwise falls back to llvmpipe (software, OpenGL 4.5). The d3d12 driver gives
    # OpenGL 4.6 core on the Windows GPU. Pick the adapter by (part of) its name; override with
    # e.g. CPLAY_WSL_GPU=AMD when another GPU should be used, or CPLAY_WSL_GPU=llvmpipe for
    # software rendering (slow, but useful to tell d3d12 driver bugs from C-Play bugs).
    if [[ "${CPLAY_WSL_GPU:-}" == llvmpipe ]]; then
        unset GALLIUM_DRIVER MESA_D3D12_DEFAULT_ADAPTER_NAME
    else
        export GALLIUM_DRIVER=d3d12
        export MESA_D3D12_DEFAULT_ADAPTER_NAME="${CPLAY_WSL_GPU:-NVIDIA}"
    fi
fi

# X11 (XWayland under WSLg) for both the Qt master UI and the GLFW/SGCT node windows.
export QT_QPA_PLATFORM="${QT_QPA_PLATFORM:-xcb}"
