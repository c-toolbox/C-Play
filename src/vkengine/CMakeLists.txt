#
# Copyright: 2026 Erik Sunden <eriksunden85@gmail.com>
# SPDX-License-Identifier: GPL-3.0-or-later
#
# cplay_vkengine.dll - the secondary (Vulkan + libplacebo) playback engine.
#
# Built ONLY against the Vulkan/libplacebo FFmpeg tree (CPLAY_VULKAN_FFMPEG_ROOT). It must never
# see the include dirs or import libs of the primary FFmpeg tree that libmpv uses, so this target
# links nothing from C-Play and sets its own include path. C-Play loads the DLL at runtime from
# <bin>/vkengine/, next to its own FFmpeg DLLs (see vkengineloader.cpp).
#
# Can also be configured on its own for quick engine tests:
#   cmake -S src/vkengine -B build-vkengine -DCPLAY_VULKAN_FFMPEG_ROOT=D:/FFmpeg/<tree>/local64
#

cmake_minimum_required(VERSION 3.21)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    project(cplay_vkengine LANGUAGES CXX)
    set(CMAKE_CXX_STANDARD 20)
    set(CMAKE_CXX_STANDARD_REQUIRED ON)
endif()

set(CPLAY_VULKAN_FFMPEG_ROOT "" CACHE PATH
    "Root of the Vulkan/libplacebo FFmpeg tree (contains include/ and bin-video/), e.g. D:/FFmpeg/mas2026_ff91_vulkan_libplacebo_only/local64")
set(CPLAY_VULKAN_FFMPEG_LIBDIR_NAME "bin-video" CACHE STRING
    "Directory under CPLAY_VULKAN_FFMPEG_ROOT holding the import libs and DLLs")

if(NOT CPLAY_VULKAN_FFMPEG_ROOT)
    message(FATAL_ERROR "The Vulkan engine needs CPLAY_VULKAN_FFMPEG_ROOT: the root of an FFmpeg tree "
        "built with --enable-vulkan --enable-libplacebo (contains include/ and ${CPLAY_VULKAN_FFMPEG_LIBDIR_NAME}/).")
endif()

file(TO_CMAKE_PATH "${CPLAY_VULKAN_FFMPEG_ROOT}" _cpvk_root)
set(_cpvk_libdir "${_cpvk_root}/${CPLAY_VULKAN_FFMPEG_LIBDIR_NAME}")

if(NOT EXISTS "${_cpvk_root}/include/libavfilter/avfilter.h")
    message(FATAL_ERROR "CPLAY_VULKAN_FFMPEG_ROOT=${_cpvk_root} has no include/libavfilter/avfilter.h")
endif()

set(_cpvk_libs "")
foreach(_lib avformat avcodec avfilter avutil)
    # Not cached: a cached result of the primary FFmpeg tree must never be picked up here.
    unset(_cpvk_found CACHE)
    unset(_cpvk_found)
    find_library(_cpvk_found NAMES ${_lib} PATHS "${_cpvk_libdir}" "${_cpvk_root}/lib" NO_DEFAULT_PATH NO_CACHE)
    if(NOT _cpvk_found)
        message(FATAL_ERROR "Vulkan engine: ${_lib} import library not found in ${_cpvk_libdir}")
    endif()
    list(APPEND _cpvk_libs "${_cpvk_found}")
endforeach()

# Runtime: the FFmpeg DLLs of this tree. Their names (avcodec-63.dll, ...) differ from those of
# the primary tree (avcodec-59.dll, ...), so both runtimes can be loaded in the same process.
file(GLOB CPLAY_VULKAN_FFMPEG_DLLS
    "${_cpvk_libdir}/avcodec-*.dll" "${_cpvk_libdir}/avformat-*.dll" "${_cpvk_libdir}/avfilter-*.dll"
    "${_cpvk_libdir}/avutil-*.dll" "${_cpvk_libdir}/swscale-*.dll" "${_cpvk_libdir}/swresample-*.dll"
    "${_cpvk_libdir}/avdevice-*.dll" "${_cpvk_libdir}/postproc-*.dll")
set(CPLAY_VULKAN_FFMPEG_DLLS ${CPLAY_VULKAN_FFMPEG_DLLS} CACHE INTERNAL "")

file(STRINGS "${_cpvk_root}/include/libavutil/ffversion.h" _cpvk_version REGEX "FFMPEG_VERSION")
message(STATUS "Vulkan engine FFmpeg: ${_cpvk_root} (${_cpvk_version})")

add_library(cplay_vkengine SHARED vkengine.cpp vkinterop.cpp vkinterop.h cplay_vkengine.h)
target_include_directories(cplay_vkengine BEFORE PRIVATE "${_cpvk_root}/include")
target_link_libraries(cplay_vkengine PRIVATE ${_cpvk_libs})
# The sources fail to compile if their FFmpeg headers are not this tree's (ffmpegversioncheck.h).
include("${CMAKE_CURRENT_SOURCE_DIR}/../../cmake/FFmpegHeaderVersions.cmake")
cplay_ffmpeg_header_majors("${_cpvk_root}/include" _cpvk_majors avcodec avformat avfilter avutil)
target_compile_definitions(cplay_vkengine PRIVATE ${_cpvk_majors})
message(STATUS "Vulkan engine FFmpeg headers: ${_cpvk_root}/include (${_cpvk_majors})")
target_compile_features(cplay_vkengine PRIVATE cxx_std_20)
if(MSVC)
    # FFmpeg headers: unchecked conversions and deprecated fields.
    target_compile_options(cplay_vkengine PRIVATE /utf-8 /W3 /wd4244 /wd4267 /wd4996)
endif()
# No Qt in this target (C-Play enables AUTOMOC globally). Built into its own folder, never next
# to C-Play.exe: C-Play gets a copy in <bin>/vkengine/ (see src/CMakeLists.txt).
set(_cpvk_outdir "${CMAKE_CURRENT_BINARY_DIR}/bin")
set_target_properties(cplay_vkengine PROPERTIES FOLDER "VulkanEngine" AUTOMOC OFF AUTOUIC OFF AUTORCC OFF
    RUNTIME_OUTPUT_DIRECTORY "${_cpvk_outdir}" LIBRARY_OUTPUT_DIRECTORY "${_cpvk_outdir}"
    ARCHIVE_OUTPUT_DIRECTORY "${_cpvk_outdir}")

# Small console player for testing the engine without C-Play:
#   cplay_vkengine_test <file> [seconds] [rgba8|rgba16|rgbaf16|rgb10a2] [maxW maxH]
# Environment: CPVK_EXTERNAL=1 caller owned output buffers, CPVK_DUMP=<file.ppm> first frame.
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    set(_cpvk_tests_default ON)
else()
    set(_cpvk_tests_default OFF)
endif()
option(CPLAY_VULKAN_ENGINE_TESTS "Build the cplay_vkengine_test console player" ${_cpvk_tests_default})
if(CPLAY_VULKAN_ENGINE_TESTS)
    add_executable(cplay_vkengine_test vkengine_test.cpp cplay_vkengine.h)
    target_link_libraries(cplay_vkengine_test PRIVATE cplay_vkengine)
    if(WIN32)
        target_link_libraries(cplay_vkengine_test PRIVATE opengl32 user32 gdi32) # CPVK_GLTEST=1
    endif()
    target_compile_features(cplay_vkengine_test PRIVATE cxx_std_20)
    set_target_properties(cplay_vkengine_test PROPERTIES FOLDER "VulkanEngine" AUTOMOC OFF AUTOUIC OFF AUTORCC OFF
        WIN32_EXECUTABLE OFF RUNTIME_OUTPUT_DIRECTORY "${_cpvk_outdir}")
    if(MSVC)
        # C-Play's build links GUI executables by default.
        target_link_options(cplay_vkengine_test PRIVATE /SUBSYSTEM:CONSOLE)
    endif()
    add_custom_command(TARGET cplay_vkengine_test POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${CPLAY_VULKAN_FFMPEG_DLLS} "$<TARGET_FILE_DIR:cplay_vkengine_test>"
        COMMAND_EXPAND_LISTS)
endif()
