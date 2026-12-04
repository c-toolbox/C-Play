#!/usr/bin/env bash
# Installs the system packages needed to build and run C-Play on Fedora (tested on Fedora 45).
# Fedora counterpart of install-deps.sh (Ubuntu). SGCT dependencies without usable CMake configs
# (glad, scnlib, json-schema-validator, stbimage, minizip) come from vcpkg, see setup-vcpkg.sh.
set -euo pipefail

sudo dnf install -y \
    gcc-c++ cmake ninja-build pkgconf-pkg-config git curl zip unzip tar perl python3 \
    autoconf autoconf-archive automake libtool bison flex \
    extra-cmake-modules gettext \
    qt6-qtbase-devel qt6-qtbase-private-devel qt6-qtdeclarative-devel \
    qt6-qtquick3d-devel qt6-qtwebsockets-devel qt6-qtwebview-devel qt6-qttools-devel \
    qt6-qtshadertools-devel qt6-qt5compat qt6-qtwebengine-devel \
    kf6-kcolorscheme-devel kf6-kconfig-devel kf6-kcoreaddons-devel kf6-kdoctools-devel \
    kf6-kfilemetadata-devel kf6-ki18n-devel kf6-kiconthemes-devel kf6-kio-devel \
    kf6-kwindowsystem-devel kf6-kxmlgui-devel kf6-kirigami-devel \
    kf6-breeze-icons-devel kf6-qqc2-desktop-style \
    mpv-devel pipewire-jack-audio-connection-kit-devel portaudio-devel \
    freetype-devel libpng-devel zlib-ng-compat-devel glfw-devel glm-devel json-devel \
    tinyxml2-devel openxr-devel \
    mesa-libGL-devel mesa-libEGL-devel glx-utils \
    libX11-devel libXrandr-devel libXinerama-devel libXi-devel libXxf86vm-devel libXcursor-devel \
    libxkbcommon-devel wayland-devel \
    nodejs pnpm

# Fedora's ffmpeg-free (used by libmpv) has no H.265/HEVC decoder and only OpenH264 for H.264,
# so most media will not play (NVDEC needs ffmpeg's own decoders too). Replace it with the full
# ffmpeg from RPM Fusion (https://rpmfusion.org/Configuration must be enabled).
if rpm -q ffmpeg-free >/dev/null 2>&1; then
    sudo dnf swap -y ffmpeg-free ffmpeg --allowerasing
fi

echo "Done. Check OpenGL with: glxinfo -B   (C-Play needs a 4.6 core profile)"
