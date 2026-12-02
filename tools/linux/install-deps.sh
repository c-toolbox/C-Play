#!/usr/bin/env bash
# Installs the system packages needed to build and run C-Play on Ubuntu 26.04 (also in WSL2).
# SGCT dependencies that Ubuntu does not package with CMake configs (glad, scnlib,
# json-schema-validator, stbimage, minizip) come from vcpkg, see tools/linux/setup-vcpkg.sh.
set -euo pipefail

sudo apt-get update
sudo apt-get install -y \
    build-essential ninja-build pkg-config git curl zip unzip tar python3-venv \
    autoconf autoconf-archive automake libtool bison flex \
    extra-cmake-modules gettext \
    qt6-base-dev qt6-base-private-dev qt6-declarative-dev qt6-declarative-private-dev \
    qt6-quick3d-dev qt6-websockets-dev qt6-webview-dev qt6-tools-dev qt6-shadertools-dev \
    qml6-module-qtquick-controls qml6-module-qtquick-layouts qml6-module-qtquick-dialogs \
    qml6-module-qtquick-window qml6-module-qtquick-templates qml6-module-qtqml-workerscript \
    qml6-module-qtquick3d qml6-module-qtwebsockets qml6-module-qt-labs-platform \
    qml6-module-qtcore qml6-module-qtquick-shapes qml6-module-qtquick-effects \
    qml6-module-qt5compat-graphicaleffects \
    libkf6colorscheme-dev libkf6config-dev libkf6coreaddons-dev libkf6doctools-dev \
    libkf6filemetadata-dev libkf6i18n-dev libkf6iconthemes-dev libkf6kio-dev \
    libkf6windowsystem-dev libkf6xmlgui-dev libkirigami-dev qml6-module-org-kde-kirigami \
    kf6-breeze-icon-theme libkf6breezeicons-dev qml6-module-org-kde-desktop \
    libmpv-dev libjack-jackd2-dev portaudio19-dev libasound2-plugins \
    libfreetype-dev libpng-dev zlib1g-dev libglfw3-dev libglm-dev nlohmann-json3-dev \
    libtinyxml2-dev libopenxr-dev \
    libgl-dev libegl-dev mesa-utils libgl1-mesa-dri \
    libx11-dev libxrandr-dev libxinerama-dev libxi-dev libxxf86vm-dev libxcursor-dev \
    libxkbcommon-dev libwayland-dev \
    nodejs npm

# Native pnpm for the web views (WSL otherwise finds the Windows pnpm through PATH).
if ! command -v pnpm >/dev/null || [[ "$(command -v pnpm)" == /mnt/* ]]; then
    sudo npm install -g pnpm
fi

echo "Done. Check OpenGL with: glxinfo -B   (C-Play needs a 4.6 core profile)"
