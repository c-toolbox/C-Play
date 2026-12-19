cmake_minimum_required(VERSION 3.25 FATAL_ERROR)
cmake_policy(VERSION 3.25)
if(POLICY CMP0144)
    # find_package honours upper-case <PACKAGENAME>_ROOT (e.g. RGBEASY_ROOT)
    cmake_policy(SET CMP0144 NEW)
endif()
set(CMAKE_POLICY_VERSION_MINIMUM 3.10)
get_filename_component(C_PLAY_SOURCE_PARENT ${CMAKE_SOURCE_DIR} DIRECTORY)
set(CMAKE_INSTALL_PREFIX "${C_PLAY_SOURCE_PARENT}/install" CACHE PATH "")

option(BUILD_WITH_VCPKG_SUPPORT "Global On/Off for Vcpkg usage" ON)
if(BUILD_WITH_VCPKG_SUPPORT)
    if(NOT DEFINED ENV{VCPKG_ROOT} OR "$ENV{VCPKG_ROOT}" STREQUAL "")
        message(FATAL_ERROR "BUILD_WITH_VCPKG_SUPPORT is ON but the VCPKG_ROOT environment variable is not set "
            "(on Linux, run tools/linux/setup-vcpkg.sh and export VCPKG_ROOT=~/vcpkg)")
    endif()
    file(TO_CMAKE_PATH "$ENV{VCPKG_ROOT}" VCPKG_ROOT)
    set(CMAKE_TOOLCHAIN_FILE "${VCPKG_ROOT}/scripts/buildsystems/vcpkg.cmake" CACHE STRING "")
    set(VCPKG_TARGET_ARCHITECTURE x64)
    set(VCPKG_LIBRARY_LINKAGE dynamic)
    set(VCPKG_CRT_LINKAGE dynamic)
    # MinGW builds on Windows (MSYS2, tools/windows) use packages like a Linux distro does.
    if(NOT CMAKE_HOST_WIN32 OR VCPKG_TARGET_TRIPLET MATCHES "mingw")
        set(_cplay_config_less_packages ON)
    endif()
    if(_cplay_config_less_packages)
        # vcpkg.cmake defaults these to "<Config>;Release;None;", which misses the NOCONFIG
        # configuration that config-less distro packages (e.g. Fedora's glfw, tinyxml2) export.
        set(CMAKE_MAP_IMPORTED_CONFIG_RELWITHDEBINFO RelWithDebInfo Release None NoConfig "")
        set(CMAKE_MAP_IMPORTED_CONFIG_MINSIZEREL MinSizeRel Release None NoConfig "")
    endif()
    include(${VCPKG_ROOT}/scripts/buildsystems/vcpkg.cmake)
    if(NOT _cplay_config_less_packages)
        # Linux distro and MSYS2 packages export config-less imported targets (IMPORTED_LOCATION
        # only), which these mappings would hide, so they are only used for MSVC builds on Windows.
        set(CMAKE_MAP_IMPORTED_CONFIG_MINSIZEREL MinSizeRel RelWithDebInfo Release Debug)
        set(CMAKE_MAP_IMPORTED_CONFIG_RELWITHDEBINFO RelWithDebInfo Release MinSizeRel Debug)
        set(CMAKE_MAP_IMPORTED_CONFIG_RELEASE Release RelWithDebInfo MinSizeRel Debug)
    endif()
endif()

project(c-play LANGUAGES CXX)

if(MINGW)
    # C-Play and SGCT pick their Windows code with WIN32, which CMake's default MSVC flags define
    # but GCC only defines in its GNU modes, not with CMAKE_CXX_EXTENSIONS OFF (tools/windows).
    add_compile_definitions(WIN32)
    # SGCT's Windows code includes the MSVC-only <CodeAnalysis/warnings.h>.
    include_directories(SYSTEM ${CMAKE_CURRENT_SOURCE_DIR}/cmake/mingw)
    # ... and silences MSVC warnings with "#pragma warning", which GCC does not know.
    add_compile_options($<$<COMPILE_LANGUAGE:CXX>:-Wno-unknown-pragmas>)
endif()

set(CMAKE_INCLUDE_CURRENT_DIR ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set_property(GLOBAL PROPERTY USE_FOLDERS ON)
set(AUTO_TARGET_NAME "Generated Targets")
set(AUTO_SOURCE_NAME "Generated Files")
set_property(GLOBAL PROPERTY AUTOMOC_TARGETS_FOLDER ${AUTO_TARGET_NAME})
set_property(GLOBAL PROPERTY AUTORCC_TARGETS_FOLDER ${AUTO_TARGET_NAME})
set_property(GLOBAL PROPERTY AUTOGEN_TARGETS_FOLDER ${AUTO_TARGET_NAME})
set_property(GLOBAL PROPERTY AUTOGEN_SOURCE_GROUP ${AUTO_SOURCE_NAME})
set_property(GLOBAL PROPERTY AUTOMOC_SOURCE_GROUP ${AUTO_SOURCE_NAME})

# vcpkg upgrades can rename libraries (zlib went from zlib.lib/zlibd.lib to z.lib/zd.lib), which
# leaves FindZLIB's cached paths pointing at files that no longer exist. Drop those so they are found again.
foreach(_cached_lib ZLIB_LIBRARY_RELEASE ZLIB_LIBRARY_DEBUG)
    if(DEFINED CACHE{${_cached_lib}} AND NOT EXISTS "${${_cached_lib}}")
        message(STATUS "Dropping stale ${_cached_lib}: ${${_cached_lib}}")
        unset(${_cached_lib} CACHE)
        unset(ZLIB_LIBRARY CACHE)
    endif()
endforeach()

set(QT_MIN_VERSION 6.6.0)
set(KF6_MIN_VERSION 6.0.0)

include(FeatureSummary)

find_package(ECM ${KF6_MIN_VERSION} NO_MODULE)
set_package_properties(ECM PROPERTIES TYPE REQUIRED
    URL "https://api.kde.org/ecm/"
    DESCRIPTION "extra cmake modules")
set(CMAKE_MODULE_PATH ${ECM_MODULE_PATH} ${ECM_KDE_MODULE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/cmake)

# Also pulls in SGCT's common-compile-settings.cmake and the per-compiler platform settings.
include(${PROJECT_SOURCE_DIR}/src/sgct/support/cmake/set_compile_options.cmake)

find_package(Qt6Core ${QT_MIN_VERSION})
set_package_properties(Qt6Core PROPERTIES TYPE REQUIRED)

find_package(Qt6Gui ${QT_MIN_VERSION})
set_package_properties(Qt6Gui PROPERTIES TYPE REQUIRED)

find_package(Qt6Qml ${QT_MIN_VERSION})
set_package_properties(Qt6Qml PROPERTIES TYPE REQUIRED)

find_package(Qt6Quick ${QT_MIN_VERSION})
set_package_properties(Qt6Quick PROPERTIES TYPE REQUIRED)

find_package(Qt6Quick3D ${QT_MIN_VERSION})
set_package_properties(Qt6Quick3D PROPERTIES TYPE REQUIRED)

find_package(Qt6QuickControls2 ${QT_MIN_VERSION})
set_package_properties(Qt6QuickControls2 PROPERTIES TYPE REQUIRED)

find_package(Qt6WebSockets ${QT_MIN_VERSION})
set_package_properties(Qt6WebSockets PROPERTIES TYPE REQUIRED)

find_package(Qt6Network ${QT_MIN_VERSION})
set_package_properties(Qt6Network PROPERTIES TYPE REQUIRED)

find_package(Breeze)
set_package_properties(Breeze PROPERTIES TYPE RECOMMENDED
    URL "https://api.kde.org/frameworks/breeze-icons/html/index.html")

find_package(KF6ColorScheme ${KF6_MIN_VERSION})
set_package_properties(KF6ColorScheme PROPERTIES TYPE REQUIRED
    URL "https://invent.kde.org/frameworks/kcolorscheme")

find_package(KF6Config ${KF6_MIN_VERSION})
set_package_properties(KF6Config PROPERTIES TYPE REQUIRED
    URL "https://api.kde.org/frameworks/kconfig/html/index.html")

find_package(KF6CoreAddons ${KF6_MIN_VERSION})
set_package_properties(KF6CoreAddons PROPERTIES TYPE REQUIRED
    URL "https://api.kde.org/frameworks/kcoreaddons/html/index.html")

find_package(KF6DocTools ${KF6_MIN_VERSION})
set_package_properties(KF6DocTools PROPERTIES
    DESCRIPTION "https://api.kde.org/frameworks/kdoctools/html/index.html")

find_package(KF6FileMetaData ${KF6_MIN_VERSION})
set_package_properties(KF6FileMetaData PROPERTIES TYPE REQUIRED
    URL "https://api.kde.org/frameworks/kfilemetadata/html/index.html")

find_package(KF6I18n ${KF6_MIN_VERSION})
set_package_properties(KF6I18n PROPERTIES TYPE REQUIRED
    URL "https://api.kde.org/frameworks/ki18n/html/index.html")

find_package(KF6IconThemes ${KF6_MIN_VERSION})
set_package_properties(KF6IconThemes PROPERTIES TYPE REQUIRED
    URL "https://api.kde.org/frameworks/kiconthemes/html/index.html")

find_package(KF6KIO ${KF6_MIN_VERSION})
set_package_properties(KF6KIO PROPERTIES TYPE REQUIRED
    URL "https://api.kde.org/frameworks/kio/html/index.html")

find_package(KF6Kirigami ${KF6_MIN_VERSION})
set_package_properties(KF6Kirigami PROPERTIES TYPE REQUIRED
    URL "https://api.kde.org/frameworks/kirigami/html/index.html")

find_package(KF6WindowSystem ${KF6_MIN_VERSION})
set_package_properties(KF6WindowSystem PROPERTIES TYPE REQUIRED
    URL "https://api.kde.org/frameworks/kwindowsystem/html/index.html")
    
find_package(KF6XmlGui ${KF6_MIN_VERSION})
set_package_properties(KF6XmlGui PROPERTIES TYPE REQUIRED
    URL "https://api.kde.org/frameworks/kxmlgui/html/index.html")

include(KDEInstallDirs)
include(ECMInstallIcons)
include(ECMAddAppIcon)
include(KDECMakeSettings)
include(KDECompilerSettings NO_POLICY_SCOPE)
if(NOT MSVC)
    # KDECompilerSettings builds GCC/Clang code with -fno-exceptions; SGCT and C-Play use exceptions.
    kde_enable_exceptions()
endif()
include(ECMFindQmlModule)
include(ECMQmlModule)

find_package(Libmpv)
set_package_properties(Libmpv PROPERTIES TYPE REQUIRED
    URL "https://mpv.io")

# Optional: yt-dlp executable used by mpv's ytdl_hook for YouTube streams. When found it is
# copied to bin/plugins/yt-dlp during INSTALL (see src/CMakeLists.txt).
find_package(YtDlp)
set_package_properties(YtDlp PROPERTIES TYPE OPTIONAL
    URL "https://github.com/yt-dlp/yt-dlp" DESCRIPTION "yt-dlp executable for YouTube stream support")
if(NOT YtDlp_FOUND)
    message(STATUS "yt-dlp not found: get it from https://github.com/yt-dlp/yt-dlp and set CMAKE_PREFIX_PATH or YTDLP_ROOT to the folder containing yt-dlp.exe (a PyInstaller onedir build with _internal/ works too), or install it on PATH")
endif()

option(BUILD_CPLAY_WITH_JACK "Global On/Off for JACK support" ON)
if(BUILD_CPLAY_WITH_JACK)
    find_package(Jack2 REQUIRED)

    if(NOT JACK2_FOUND)
        message(STATUS "Remember to install Jack2 from jackaudio.org")
    endif()
    set_package_properties(Jack2 PROPERTIES TYPE REQUIRED
        URL "https://jackaudio.org/" DESCRIPTION "Jack2 Audio Connection Kit")
endif()

option(BUILD_CPLAY_WITH_MDK "Global On/Off for MDK support" OFF)
if(BUILD_CPLAY_WITH_MDK)
    find_path(MDK_CMAKE_MODULE NAMES FindMDK.cmake PATHS $ENV{MDK_SDK_ROOT}/lib/cmake)
    list(APPEND CMAKE_MODULE_PATH "${MDK_CMAKE_MODULE}")

    find_package(mdk REQUIRED)
    set_package_properties(mdk PROPERTIES TYPE REQUIRED
        URL "https://github.com/wang-bin/mdk-sdk/" DESCRIPTION "multimedia development kit")

    set_target_properties(mdk PROPERTIES
        IMPORTED_LOCATION "${MDK_RUNTIME}"
        IMPORTED_LOCATION_RELEASE "${MDK_RUNTIME}"
        IMPORTED_IMPLIB "${MDK_LIBRARY}"
        IMPORTED_IMPLIB_RELEASE "${MDK_LIBRARY}"
        INTERFACE_INCLUDE_DIRECTORIES "${MDK_INCLUDE_DIRS}"
    )
endif()

option(BUILD_CPLAY_WITH_NDI "Global On/Off for NDI support" OFF)
if(BUILD_CPLAY_WITH_NDI)
    find_package(NDI)
    set_package_properties(NDI PROPERTIES TYPE REQUIRED
        URL "https://ndi.video/for-developers/ndi-sdk/download/" DESCRIPTION "video and audio over network")

    find_package(PortAudio REQUIRED)
    set_package_properties(PortAudio PROPERTIES TYPE REQUIRED 
        URL "https://www.portaudio.com/" DESCRIPTION "for NDI audio output support.")

    option(BUILD_CPLAY_WITH_ZXING "Global On/Off for Barcode support" OFF)
    if(BUILD_CPLAY_WITH_ZXING)
        find_package(ZXing CONFIG REQUIRED)
        set_package_properties(ZXing PROPERTIES TYPE REQUIRED 
            URL "https://github.com/zxing-cpp/zxing-cpp" DESCRIPTION "for Barcode scanning support.")
    endif()
endif()

option(BUILD_CPLAY_WITH_SPOUT "Global On/Off for SPOUT support" ${WIN32})
if(NOT WIN32 AND BUILD_CPLAY_WITH_SPOUT)
    message(STATUS "Spout is only available on Windows - disabling")
    set(BUILD_CPLAY_WITH_SPOUT OFF)
endif()
if(BUILD_CPLAY_WITH_SPOUT)
    find_package(Spout2)
    # Install portaudio with vcpkg
    if(NOT Spout2_FOUND)
        message(STATUS "Remember to run: vcpkg install spout2")
    endif()
    set_package_properties(Spout2 PROPERTIES TYPE REQUIRED
        URL "https://spout.zeal.co/" DESCRIPTION "video sharing on windows")
endif()

option(BUILD_CPLAY_WITH_DIRECTSHOW "Global On/Off for DirectShow layer support" ON)
if(NOT WIN32 AND BUILD_CPLAY_WITH_DIRECTSHOW)
    message(STATUS "DirectShow is only available on Windows - disabling")
    set(BUILD_CPLAY_WITH_DIRECTSHOW OFF)
endif()

if(BUILD_CPLAY_WITH_DIRECTSHOW)
    if(NOT TARGET PortAudio::PortAudio)
        find_package(PortAudio REQUIRED)
        set_package_properties(PortAudio PROPERTIES TYPE REQUIRED
            URL "https://www.portaudio.com/" DESCRIPTION "for DirectShow audio output support.")
    endif()

    # Optional header-only Datapath DirectShow SDK: "no signal" detection for Datapath Vision filters.
    set(DATAPATH_DSHOW_ROOT "$ENV{DATAPATH_DSHOW_ROOT}" CACHE PATH "Datapath DirectShow SDK folder (containing INCLUDE/DGC133ST.h), e.g. D:/Datapath/STREAMING/DIRECTSHOW")
    find_path(DATAPATH_DSHOW_INCLUDE_DIR
        NAMES DGC133ST.h
        PATHS
            ${DATAPATH_DSHOW_ROOT}/INCLUDE
            ${DATAPATH_DSHOW_ROOT}
            ${RGBEASY_ROOT}/../STREAMING/DIRECTSHOW/INCLUDE
            $ENV{RGBEASY_ROOT}/../STREAMING/DIRECTSHOW/INCLUDE
        NO_DEFAULT_PATH
    )
    mark_as_advanced(DATAPATH_DSHOW_INCLUDE_DIR)
    if(DATAPATH_DSHOW_INCLUDE_DIR)
        message(STATUS "Datapath DirectShow SDK: ${DATAPATH_DSHOW_INCLUDE_DIR}")
    endif()
endif()

option(BUILD_CPLAY_WITH_OMT "Global On/Off for OMT support" OFF)
if(BUILD_CPLAY_WITH_OMT)
    find_package(OMT REQUIRED)
    set_package_properties(OMT PROPERTIES TYPE REQUIRED
        URL "https://github.com/openmediatransport" DESCRIPTION "open media transport over network")

    if(NOT TARGET PortAudio::PortAudio)
        find_package(PortAudio REQUIRED)
        set_package_properties(PortAudio PROPERTIES TYPE REQUIRED
            URL "https://www.portaudio.com/" DESCRIPTION "for OMT audio output support.")
    endif()
endif()

# Capture layer: reads frames directly from capture card SDKs (bypassing DirectShow). Optional,
# and only built when at least one enabled card SDK is found.
option(BUILD_CPLAY_WITH_CAPTURE "Global On/Off for capture card SDK layer support" OFF)
if(BUILD_CPLAY_WITH_CAPTURE AND NOT WIN32)
    message(STATUS "Capture layer SDKs are only available on Windows - disabling")
    set(BUILD_CPLAY_WITH_CAPTURE OFF)
endif()
if(BUILD_CPLAY_WITH_CAPTURE)
    set(CPLAY_CAPTURE_BACKENDS "")

    option(BUILD_CPLAY_WITH_CAPTURE_DATAPATH "Capture layer backend for Datapath cards (RGBEasy SDK)" ON)
    if(BUILD_CPLAY_WITH_CAPTURE_DATAPATH)
        set(RGBEASY_ROOT "$ENV{RGBEASY_ROOT}" CACHE PATH "Datapath RGBEasy SDK folder (containing C/INCLUDE and C/LIB)")
        find_package(RGBEasy)
        set_package_properties(RGBEasy PROPERTIES TYPE OPTIONAL
            URL "https://www.datapath.co.uk/" DESCRIPTION "Datapath RGBEasy SDK for the Capture layer")
        if(RGBEasy_FOUND)
            list(APPEND CPLAY_CAPTURE_BACKENDS Datapath)
            if(NOT TARGET PortAudio::PortAudio)
                find_package(PortAudio REQUIRED)
                set_package_properties(PortAudio PROPERTIES TYPE REQUIRED
                    URL "https://www.portaudio.com/" DESCRIPTION "for Capture layer audio output support.")
            endif()
        else()
            message(WARNING "BUILD_CPLAY_WITH_CAPTURE_DATAPATH is ON but the RGBEasy SDK was not found (set RGBEASY_ROOT)")
            set(BUILD_CPLAY_WITH_CAPTURE_DATAPATH OFF)
        endif()
    endif()

    option(BUILD_CPLAY_WITH_CAPTURE_BLACKMAGIC "Capture layer backend for Blackmagic cards (DeckLink SDK)" ON)
    if(BUILD_CPLAY_WITH_CAPTURE_BLACKMAGIC)
        set(DECKLINK_SDK_ROOT "$ENV{DECKLINK_SDK_ROOT}" CACHE PATH "Blackmagic DeckLink SDK folder (containing Win/include/DeckLinkAPI.idl)")
        find_package(DeckLink)
        set_package_properties(DeckLink PROPERTIES TYPE OPTIONAL
            URL "https://www.blackmagicdesign.com/developer/" DESCRIPTION "Blackmagic DeckLink SDK for the Capture layer")
        if(DeckLink_FOUND)
            list(APPEND CPLAY_CAPTURE_BACKENDS Blackmagic)
            option(BUILD_CPLAY_WITH_CAPTURE_BLACKMAGIC_GPUDIRECT "Blackmagic capture: NVIDIA GPUDirect for Video (dvp.dll from the DeckLink SDK samples)" ON)
            if(BUILD_CPLAY_WITH_CAPTURE_BLACKMAGIC_GPUDIRECT AND NOT DeckLink_DVP_FOUND)
                message(WARNING "BUILD_CPLAY_WITH_CAPTURE_BLACKMAGIC_GPUDIRECT is ON but Win/Samples/NVIDIA_GPUDirect was not found in the DeckLink SDK")
                set(BUILD_CPLAY_WITH_CAPTURE_BLACKMAGIC_GPUDIRECT OFF)
            endif()
            if(NOT TARGET PortAudio::PortAudio)
                find_package(PortAudio REQUIRED)
                set_package_properties(PortAudio PROPERTIES TYPE REQUIRED
                    URL "https://www.portaudio.com/" DESCRIPTION "for Capture layer audio output support.")
            endif()
        else()
            message(WARNING "BUILD_CPLAY_WITH_CAPTURE_BLACKMAGIC is ON but the DeckLink SDK was not found (set DECKLINK_SDK_ROOT)")
            set(BUILD_CPLAY_WITH_CAPTURE_BLACKMAGIC OFF)
        endif()
    endif()

    if(CPLAY_CAPTURE_BACKENDS)
        message(STATUS "Capture layer backends: ${CPLAY_CAPTURE_BACKENDS}")
    else()
        message(WARNING "BUILD_CPLAY_WITH_CAPTURE is ON but no capture SDK was found/enabled - disabling the Capture layer")
        set(BUILD_CPLAY_WITH_CAPTURE OFF)
    endif()
endif()

option(BUILD_CPLAY_WITH_WEBRTC "Global On/Off for WebRTC/WHEP support" OFF)
if(BUILD_CPLAY_WITH_WEBRTC)
    find_package(LibDataChannel CONFIG REQUIRED)
    set_package_properties(LibDataChannel PROPERTIES TYPE REQUIRED
        URL "https://github.com/paullouisageneau/libdatachannel" DESCRIPTION "WebRTC data channels for the WHEP client")

    find_package(Qt6Network ${QT_MIN_VERSION})
    set_package_properties(Qt6Network PROPERTIES TYPE REQUIRED)

    # Decode with the same FFmpeg tree that mpv was built against (derived from Libmpv).
    find_package(FFmpegPinned COMPONENTS AVCODEC AVUTIL SWSCALE REQUIRED)
    set_package_properties(FFmpegPinned PROPERTIES TYPE REQUIRED
        URL "https://ffmpeg.org/" DESCRIPTION "FFmpeg decode pipeline (NVDEC when available) for the WebRTC layer")

    if(NOT TARGET PortAudio::PortAudio)
        find_package(PortAudio REQUIRED)
        set_package_properties(PortAudio PROPERTIES TYPE REQUIRED
            URL "https://www.portaudio.com/" DESCRIPTION "for WebRTC audio output support.")
    endif()
endif()

# Secondary playback engine for video layers: Vulkan compute decoding + libplacebo, built as
# cplay_vkengine.dll against its own FFmpeg tree (CPLAY_VULKAN_FFMPEG_ROOT, Vulkan as the only
# hwaccel). Files with the codecs listed in data/vulkan-engine-conf.json (ProRes, ProRes RAW,
# APV) play on it; everything else stays on mpv, which is not changed by this option.
option(BUILD_CPLAY_WITH_VULKAN_ENGINE "Global On/Off for the Vulkan/libplacebo playback engine (ProRes, ProRes RAW, APV) next to mpv" OFF)
if(BUILD_CPLAY_WITH_VULKAN_ENGINE AND NOT WIN32)
    message(WARNING "BUILD_CPLAY_WITH_VULKAN_ENGINE is only supported on Windows - disabling it")
    set(BUILD_CPLAY_WITH_VULKAN_ENGINE OFF)
endif()

# GPU block-compressed (BC1/BC3/BC7) layer textures sent from master to nodes over UDP multicast.
# Uses raw sockets and OpenGL compute shaders; LZ4 is vendored in src/nodestream/lz4.
option(BUILD_CPLAY_WITH_NODE_STREAM "Global On/Off for layer streaming to nodes over UDP multicast" ON)
if(BUILD_CPLAY_WITH_NODE_STREAM)
    enable_language(C)
    if(NOT TARGET PortAudio::PortAudio)
        find_package(PortAudio REQUIRED)
    endif()
endif()

# C-Lux support talks to a C-Lux light server over its REST API + SSE frame stream using Qt
# WebSockets/Network, which are already required; no extra dependencies.
option(BUILD_CPLAY_WITH_CLUX "Global On/Off for C-Lux light server support" ON)

# The web views served by the HTTP server: the presenter view of presentations (web/presentation_mode),
# with slide notes and thumbnails, and the movie view of the playlist and sections (web/movie_mode).
# The web apps are built with pnpm when pnpm is found, otherwise run pnpm install && pnpm build in
# their folders by hand.
option(BUILD_CPLAY_WEB_VIEWS "Global On/Off for the web views (presenter view of presentations, movie view of playlists)" ON)
# With Qt WebView the presenter view opens in a C-Play window, without it in a browser app window.
option(BUILD_CPLAY_WITH_WEBVIEW "Global On/Off for the presenter view in a C-Play window (Qt WebView)" ON)
if(NOT BUILD_CPLAY_WEB_VIEWS)
    set(BUILD_CPLAY_WITH_WEBVIEW OFF)
endif()
if(BUILD_CPLAY_WITH_WEBVIEW)
    find_package(Qt6WebView ${QT_MIN_VERSION} QUIET HINTS "${Qt6_DIR}/..")
    if(NOT Qt6WebView_FOUND)
        message(STATUS "Qt WebView not found, the presenter view opens in a browser app window")
        set(BUILD_CPLAY_WITH_WEBVIEW OFF)
    endif()
endif()

# Web layer: shows a web page (e.g. a WebGL dome application) as a layer. Rendered offscreen with
# Qt WebEngine on the master only; the nodes receive it through Node stream (UDP or NDI).
option(BUILD_CPLAY_WITH_WEB_LAYER "Global On/Off for the Web layer (Qt WebEngine, master only)" ON)
if(BUILD_CPLAY_WITH_WEB_LAYER)
    # Look next to the Qt that was found (<qt>/lib/cmake), so the Web layer does not depend on
    # CMAKE_PREFIX_PATH or a Qt6WebEngineQuick_DIR set by hand when the tree was configured.
    find_package(Qt6WebEngineQuick ${QT_MIN_VERSION} QUIET HINTS "${Qt6_DIR}/..")
    find_package(Qt6GuiPrivate ${QT_MIN_VERSION} QUIET HINTS "${Qt6_DIR}/..")
    if(NOT TARGET Qt6::WebEngineQuick OR NOT TARGET Qt6::GuiPrivate)
        message(WARNING "Qt WebEngine (Quick) not found, building without the Web layer "
                        "(set Qt6WebEngineQuick_DIR, or BUILD_CPLAY_WITH_WEB_LAYER=OFF to silence this)")
        set(BUILD_CPLAY_WITH_WEB_LAYER OFF)
    endif()
endif()

# MediaMTX support talks to a MediaMTX server over its HTTP control API, so it works on every
# platform; it is enabled by default only on Windows.
if(WIN32)
    option(BUILD_CPLAY_WITH_MEDIA_MTX "Global On/Off for MediaMTX stream server support" ON)
else()
    option(BUILD_CPLAY_WITH_MEDIA_MTX "Global On/Off for MediaMTX stream server support" OFF)
endif()

option(BUILD_CPLAY_WITH_POPPLER "Global On/Off for PDF support via Poppler library" OFF)
if(BUILD_CPLAY_WITH_POPPLER)
    find_package(Poppler COMPONENTS Cpp Core REQUIRED)
    if(NOT Poppler_FOUND)
        message(STATUS "Remember to run: vcpkg install poppler")
    endif()
    set_package_properties(Poppler PROPERTIES TYPE REQUIRED 
        URL "https://poppler.freedesktop.org/" DESCRIPTION "Support for PDF page rendering.")

    list(GET Poppler_LIBRARIES 0 Poppler_Core_Lib)
    list(GET Poppler_LIBRARIES 1 Poppler_Cpp_Lib)
    set_target_properties(Poppler::Core PROPERTIES
        IMPORTED_LOCATION "${Poppler_Core_Lib}"
        IMPORTED_LOCATION_RELEASE "${Poppler_Core_Lib}"
        IMPORTED_IMPLIB "${Poppler_Core_Lib}"
        IMPORTED_IMPLIB_RELEASE "${Poppler_Core_Lib}"
        INTERFACE_INCLUDE_DIRECTORIES "${Poppler_INCLUDE_DIRS}"
    )
    set_target_properties(Poppler::Cpp PROPERTIES
        IMPORTED_LOCATION "${Poppler_Cpp_Lib}"
        IMPORTED_LOCATION_RELEASE "${Poppler_Cpp_Lib}"
        IMPORTED_IMPLIB "${Poppler_Cpp_Lib}"
        IMPORTED_IMPLIB_RELEASE "${Poppler_Cpp_Lib}"
        INTERFACE_INCLUDE_DIRECTORIES "${Poppler_INCLUDE_DIRS}"
    )
endif()

option(BUILD_CPLAY_WITH_SAIL "Global On/Off for SAIL image decoding support" OFF)
if(BUILD_CPLAY_WITH_SAIL)
    find_package(SailC++ CONFIG REQUIRED)
    if(NOT Sail_FOUND)
        message(STATUS "Remember to run: vcpkg install sail")
    endif()
    set_package_properties(SailC++ PROPERTIES TYPE REQUIRED
        URL "https://github.com/HappySeaFox/sail" DESCRIPTION "Support for additional image formats.")
endif()

option(BUILD_CPLAY_WITH_WUFFS "Global On/Off for Wuffs image decoding support" OFF)
set(CPLAY_WUFFS_ROOT "D:/Google/wuffs" CACHE PATH "Path to the Wuffs source checkout used by C-Play ImageLayer")
set(CPLAY_WUFFS_RELEASE_DIR "${CPLAY_WUFFS_ROOT}/release/c")
if(BUILD_CPLAY_WITH_WUFFS AND NOT EXISTS "${CPLAY_WUFFS_RELEASE_DIR}/wuffs-unsupported-snapshot.c")
    message(FATAL_ERROR "C-Play ImageLayer Wuffs support requires CPLAY_WUFFS_ROOT; expected ${CPLAY_WUFFS_RELEASE_DIR}/wuffs-unsupported-snapshot.c")
endif()

option(BUILD_CPLAY_WITH_OPENSSL "Global On/Off for OpenSSL support (HTTPS)" OFF)
if(BUILD_CPLAY_WITH_OPENSSL)
    find_package(OpenSSL REQUIRED)
    if(NOT OpenSSL_FOUND)
        message(STATUS "Remember to run: vcpkg install openssl")
    endif()
    set_package_properties(OpenSSL PROPERTIES TYPE REQUIRED
        URL "https://www.openssl.org/" DESCRIPTION "Support for HTTPS in HTTP client and server.")
endif()

if(BUILD_WITH_VCPKG_SUPPORT)
    message(STATUS "Using vcpkg toolchain from: ${CMAKE_TOOLCHAIN_FILE} to build C-Play")
    if(NOT WIN32)
        message(STATUS "SGCT's dependencies on Linux: system packages (tools/linux/install-deps.sh) plus vcpkg (tools/linux/setup-vcpkg.sh)")
    else()
        message(STATUS "Remember to run/install SGCT's dependencies: vcpkg install freetype glfw3 glm json-schema-validator libpng minizip nlohmann-json openxr-loader scnlib stbimage tinyxml2 zlib glad[extensions,loader,wgl] spout2 vulkan --overlay-ports=${PROJECT_SOURCE_DIR}/src/sgct/support/vcpkg/ports\n")
    endif()
endif()

feature_summary(WHAT ALL FATAL_ON_MISSING_REQUIRED_PACKAGES)

option(CPLAY_INSTALL_DEPENDENCIES "Global On/Off for all CPLAY_INSTALL_* dependencies" OFF)

option(CPLAY_INSTALL_BUILD_BY_DEFAULT "Include INSTALL during default build" ON)
if(CPLAY_INSTALL_BUILD_BY_DEFAULT)
    set(CMAKE_VS_INCLUDE_INSTALL_TO_DEFAULT_BUILD 1)
else()
    set(CMAKE_VS_INCLUDE_INSTALL_TO_DEFAULT_BUILD 0)
endif()

add_subdirectory(data)
add_subdirectory(help)
include(CTest)
add_subdirectory(src)
if(BUILD_CPLAY_WEB_VIEWS)
    add_subdirectory(web)
endif()
