# SPDX-License-Identifier: GPL-3.0-or-later

cmake_minimum_required(VERSION 3.25)

# The same tests can run in a player build or on a machine without SGCT, mpv or KDE.
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    project(cplay-tests LANGUAGES CXX)
    set_property(GLOBAL PROPERTY USE_FOLDERS ON)
    include(CTest)
    if(NOT BUILD_TESTING)
        return()
    endif()
    find_package(Qt6 6.6 REQUIRED COMPONENTS Core)
    find_package(glm CONFIG REQUIRED)
    find_package(nlohmann_json CONFIG REQUIRED)
    option(BUILD_CPLAY_WITH_CLUX "Test lighting cues during rehearsal" ON)
    if(MSVC)
        add_compile_options(/utf-8)
    endif()
    if(WIN32)
        add_compile_definitions(WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
    endif()
endif()

# Keep the test projects and their runners together in Visual Studio.
set(CMAKE_FOLDER "Tests")

add_custom_target(check-cplay
    COMMAND "${CMAKE_CTEST_COMMAND}" -C "$<CONFIG>" -L cplay --output-on-failure --no-tests=error
            --output-junit "${CMAKE_BINARY_DIR}/cplay-results.xml"
    WORKING_DIRECTORY "${CMAKE_BINARY_DIR}"
    USES_TERMINAL VERBATIM SOURCES README.md check.h)

function(cplay_test name)
    cmake_parse_arguments(TEST "" "" "LIBRARIES;ARGS" ${ARGN})
    set(target cplay-${name}-test)
    add_executable(${target} ${TEST_UNPARSED_ARGUMENTS})
    set_target_properties(${target} PROPERTIES
        WIN32_EXECUTABLE FALSE AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
    target_compile_features(${target} PRIVATE cxx_std_23)
    target_include_directories(${target} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/../src")
    target_link_libraries(${target} PRIVATE ${TEST_LIBRARIES})
    add_test(NAME ${target} COMMAND ${target} ${TEST_ARGS})
    set_tests_properties(${target} PROPERTIES LABELS cplay TIMEOUT 60)
    if(WIN32 AND ("Qt6::Core" IN_LIST TEST_LIBRARIES OR "Qt6::Gui" IN_LIST TEST_LIBRARIES))
        set_tests_properties(${target} PROPERTIES ENVIRONMENT_MODIFICATION
            "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    endif()
    add_dependencies(check-cplay ${target})
endfunction()

cplay_test(playback playback.cpp ../src/utils/framesynccontroller.cpp LIBRARIES Qt6::Core)
cplay_test(documents documents.cpp ../src/utils/textencoding.cpp ../src/utils/autosave.cpp
    ../src/utils/pathutils.cpp LIBRARIES Qt6::Core)
cplay_test(media media.cpp ../src/utils/pathutils.cpp ../src/utils/imagesequenceutils.cpp LIBRARIES Qt6::Core)
cplay_test(package package.cpp ../src/utils/showpackage.cpp ../src/utils/pathutils.cpp
    ../src/utils/textencoding.cpp ../src/utils/nodemediafiles.cpp LIBRARIES Qt6::Core)
cplay_test(isf isfshader.cpp ../src/utils/isfshader.cpp LIBRARIES nlohmann_json::nlohmann_json
    ARGS "${CMAKE_CURRENT_SOURCE_DIR}/../data/shaders")
cplay_test(arrangement layerarrangement.cpp ../src/utils/layerarrangement.cpp)
cplay_test(spatial spatialeffects.cpp ../src/animation/layereffects.cpp ../src/animation/easing.cpp
    LIBRARIES glm::glm)
cplay_test(effectpaste effectpaste.cpp LIBRARIES glm::glm Qt6::Core)
cplay_test(sound soundfeatures.cpp ../src/audio/soundfeatures.cpp)
cplay_test(rehearsal showrehearsal.cpp ../src/utils/showrehearsal.cpp LIBRARIES Qt6::Core)
if(BUILD_CPLAY_WITH_CLUX)
    set_target_properties(cplay-rehearsal-test PROPERTIES AUTOMOC ON)
    target_sources(cplay-rehearsal-test PRIVATE ../src/clux/cluxpreviewrenderer.cpp ../src/clux/cluxpatterns.cpp)
    target_compile_definitions(cplay-rehearsal-test PRIVATE CLUX_SUPPORT)
endif()

if(TARGET sgct)
    cplay_test(sync syncframe.cpp LIBRARIES sgct)
    cplay_test(pointer pointer.cpp ../src/utils/domepointer.cpp LIBRARIES sgct Qt6::Gui)
    cplay_test(nodemedia nodemedia.cpp ../src/utils/nodemediafolder.cpp ../src/utils/nodemediafiles.cpp
        ../src/utils/nodeidentityconfig.cpp ../src/utils/pathutils.cpp ../src/utils/multivideoconfig.cpp
        LIBRARIES sgct Qt6::Core glm::glm nlohmann_json::nlohmann_json
            unofficial::stbimage::stbimage-read-impl)
    # NodeIdentityConfig references the SGCT engine even though the test never starts it.
    if(WIN32)
        target_link_libraries(cplay-nodemedia-test PRIVATE opengl32)
        foreach(sdk IN ITEMS scalable ndi)
            if(TARGET ${sdk})
                set_property(TEST cplay-nodemedia-test APPEND PROPERTY ENVIRONMENT_MODIFICATION
                    "PATH=path_list_prepend:$<TARGET_FILE_DIR:${sdk}>")
            endif()
        endforeach()
    else()
        target_link_libraries(cplay-nodemedia-test PRIVATE OpenGL::GL)
    endif()

    if(CPLAY_BUILD_PLAYBACK_TESTS)
        find_package(Python3 3.9 REQUIRED COMPONENTS Interpreter)
        add_test(NAME cplay-trace-verifier-test
            COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_CURRENT_SOURCE_DIR}/test_clusterplayback.py")
        add_test(NAME cplay-video-copies-test
            COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_CURRENT_SOURCE_DIR}/test_video_copies.py")
        set_tests_properties(cplay-trace-verifier-test cplay-video-copies-test PROPERTIES LABELS cplay TIMEOUT 20)
        target_sources(check-cplay PRIVATE test_clusterplayback.py test_video_copies.py)
        set(CPLAY_PLAYBACK_RUNTIME "${CMAKE_INSTALL_PREFIX}/bin" CACHE PATH
            "Deployed C-Play runtime containing Qt plugins, QML, mpv and FFmpeg")
        foreach(scenario IN ITEMS playback loop-sync loop-sound loop-ahead loop-ahead-2 loop-ahead-3
                section-loop frame-sync continuous-sync frame-offset loop-check
                slide-section slide-pause rejoin rejoin-loop rejoin-shorter rejoin-shorter-sound
                rejoin-shorter-both rejoin-shorter-frame
                load-failure timing-mismatch transition rapid)
            add_test(NAME cplay-cluster-${scenario}
                COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/clusterplayback.py"
                        "$<TARGET_FILE:${TARGET_NAME}>" "${CPLAY_PLAYBACK_RUNTIME}" "${scenario}")
            set_tests_properties(cplay-cluster-${scenario} PROPERTIES
                LABELS integration TIMEOUT 100 RUN_SERIAL TRUE)
        endforeach()
        add_custom_target(check-playback
            COMMAND "${CMAKE_CTEST_COMMAND}" -C "$<CONFIG>" -R cplay-cluster-playback
                    --output-on-failure --no-tests=error --output-junit "${CMAKE_BINARY_DIR}/playback-results.xml"
            WORKING_DIRECTORY "${CMAKE_BINARY_DIR}"
            DEPENDS ${TARGET_NAME} USES_TERMINAL VERBATIM)
        add_custom_target(check-cluster
            COMMAND "${CMAKE_CTEST_COMMAND}" -C "$<CONFIG>" -R "^cplay-cluster-"
                    --output-on-failure --no-tests=error --output-junit "${CMAKE_BINARY_DIR}/cluster-results.xml"
            WORKING_DIRECTORY "${CMAKE_BINARY_DIR}"
            DEPENDS ${TARGET_NAME} USES_TERMINAL VERBATIM SOURCES clusterplayback.py)
        # Opt-in release check on NVDEC hosts. Leave the normal cluster suite portable.
        set(decoder_tests "^cplay-cluster-(playback|continuous-sync|loop-sync|loop-sound|loop-ahead(-2|-3)?|rejoin(-loop|-shorter(-sound|-both|-frame)?)?)$")
        add_custom_target(check-playback-decoders
            COMMAND "${CMAKE_COMMAND}" -E env CPLAY_PLAYBACK_CODEC=h264 CPLAY_PLAYBACK_HWDEC=no --
                    "${CMAKE_CTEST_COMMAND}" -C "$<CONFIG>" -R "${decoder_tests}" -V --no-tests=error
                    --output-junit "${CMAKE_BINARY_DIR}/cluster-h264-software.xml"
            COMMAND "${CMAKE_COMMAND}" -E env CPLAY_PLAYBACK_CODEC=h264 CPLAY_PLAYBACK_HWDEC=nvdec --
                    "${CMAKE_CTEST_COMMAND}" -C "$<CONFIG>" -R "${decoder_tests}" -V --no-tests=error
                    --output-junit "${CMAKE_BINARY_DIR}/cluster-h264-nvdec.xml"
            WORKING_DIRECTORY "${CMAKE_BINARY_DIR}"
            DEPENDS ${TARGET_NAME} USES_TERMINAL VERBATIM)
    endif()
endif()

if(WIN32)
    cplay_test(file-open windowsfileopen.cpp ../data/images/player.rc ../data/images/images.qrc
        ../src/utils/windowsfileopen.cpp ../src/utils/windowsfileassociations.cpp
        LIBRARIES Qt6::Core shell32 user32)
    set_target_properties(cplay-file-open-test PROPERTIES AUTORCC ON)
endif()
