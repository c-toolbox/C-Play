#
# Copyright: 2024-2026 Erik Sunden <eriksunden85@gmail.com>
#
# SPDX-License-Identifier: GPL-3.0-or-later
#

install(FILES org.ctoolbox.cplay.desktop DESTINATION ${KDE_INSTALL_APPDIR})
install(FILES org.ctoolbox.cplay.appdata.xml DESTINATION ${KDE_INSTALL_METAINFODIR})

# The shaders of the Shader layer, with their pictures. They belong to this version of C-Play, so they
# are installed with it, also when the dependencies are not.
install(DIRECTORY shaders DESTINATION "${CMAKE_INSTALL_PREFIX}/bin/data")

# Outside Windows there are no dependencies to deploy, but C-Play still looks for its data next to
# the executable (bin/data), so the data items are always installed there.
if(CPLAY_INSTALL_DEPENDENCIES OR NOT WIN32)
    option(CPLAY_INSTALL_ITEMS_TO_DATA "Copy specific data items to C-Play" ON)
    if(CPLAY_INSTALL_ITEMS_TO_DATA)
        get_target_property(_qmake_executable Qt6::qmake IMPORTED_LOCATION)
        get_filename_component(_qt_bin_dir "${_qmake_executable}" DIRECTORY)
        get_filename_component(_qt_dir "${_qt_bin_dir}" DIRECTORY)
        install(CODE "set(PROJECT_SOURCE_DIR \"${PROJECT_SOURCE_DIR}\")")
        install(CODE "set(QT_BIN_DIR \"${_qt_bin_dir}\")")
        install(CODE [[
            message("Copying Color Schemes Icons")
        ]])
        install(DIRECTORY "${PROJECT_SOURCE_DIR}/data/color-schemes" DESTINATION "${CMAKE_INSTALL_PREFIX}/bin/data" OPTIONAL)
        install(CODE [[
            message("Copying Breeze Icons")
        ]])
        install(DIRECTORY "${_qt_bin_dir}/data/icons" DESTINATION "${CMAKE_INSTALL_PREFIX}/bin/data" OPTIONAL)
        install(CODE [[
            message("Copying ImPres")
        ]])
        install(DIRECTORY "${PROJECT_SOURCE_DIR}/data/impres" DESTINATION "${CMAKE_INSTALL_PREFIX}/bin/data" OPTIONAL)
        install(CODE [[
            message("Copying MultiVideo")
        ]])
        install(DIRECTORY "${PROJECT_SOURCE_DIR}/data/multivideo" DESTINATION "${CMAKE_INSTALL_PREFIX}/bin/data" OPTIONAL)
        install(CODE [[
            message("Copying MPV Configs")
        ]])
        install(DIRECTORY "${PROJECT_SOURCE_DIR}/data/mpv-conf" DESTINATION "${CMAKE_INSTALL_PREFIX}/bin/data" OPTIONAL)
        install(CODE [[
            message("Copying Fonts")
        ]])
        install(DIRECTORY "${PROJECT_SOURCE_DIR}/data/fonts" DESTINATION "${CMAKE_INSTALL_PREFIX}/bin/data" OPTIONAL)
        install(CODE [[
			message("Copying Data Items")
			file(INSTALL DESTINATION "${CMAKE_INSTALL_PREFIX}/bin/data/images" FILES "${PROJECT_SOURCE_DIR}/data/images/C_play_transparent.ico")
			file(INSTALL DESTINATION "${CMAKE_INSTALL_PREFIX}/bin/data/images" FILES "${PROJECT_SOURCE_DIR}/data/images/C_play_transparent.png")
			file(INSTALL DESTINATION "${CMAKE_INSTALL_PREFIX}/bin/data/images" FILES "${PROJECT_SOURCE_DIR}/data/images/icon.rc")
            if(EXISTS "${PROJECT_SOURCE_DIR}/data/http-server-conf.json")
                file(INSTALL
                    DESTINATION "${CMAKE_INSTALL_PREFIX}/bin/data"
                    FILES "${PROJECT_SOURCE_DIR}/data/http-server-conf.json"
                )
            else()
                message("${PROJECT_SOURCE_DIR}/data/http-server-conf.json was not found")
            endif()
            # Node id per IP address, used by multi-video compositions and per-node stream/capture settings.
            if(EXISTS "${PROJECT_SOURCE_DIR}/data/nodes.json")
                file(INSTALL
                    DESTINATION "${CMAKE_INSTALL_PREFIX}/bin/data"
                    FILES "${PROJECT_SOURCE_DIR}/data/nodes.json"
                )
            else()
                message("${PROJECT_SOURCE_DIR}/data/nodes.json was not found")
            endif()
            if(EXISTS "${PROJECT_SOURCE_DIR}/data/predefined-streams.json")
                file(INSTALL
                    DESTINATION "${CMAKE_INSTALL_PREFIX}/bin/data"
                    FILES "${PROJECT_SOURCE_DIR}/data/predefined-streams.json"
                )
            else()
                message("${PROJECT_SOURCE_DIR}/data/predefined-streams.json was not found")
            endif()
            if(EXISTS "${PROJECT_SOURCE_DIR}/data/predefined-directshows.json")
                file(INSTALL
                    DESTINATION "${CMAKE_INSTALL_PREFIX}/bin/data"
                    FILES "${PROJECT_SOURCE_DIR}/data/predefined-directshows.json"
                )
            else()
                message("${PROJECT_SOURCE_DIR}/data/predefined-directshows.json was not found")
            endif()
            if(EXISTS "${PROJECT_SOURCE_DIR}/data/predefined-captures.json")
                file(INSTALL
                    DESTINATION "${CMAKE_INSTALL_PREFIX}/bin/data"
                    FILES "${PROJECT_SOURCE_DIR}/data/predefined-captures.json"
                )
            else()
                message("${PROJECT_SOURCE_DIR}/data/predefined-captures.json was not found")
            endif()
            if(EXISTS "${PROJECT_SOURCE_DIR}/data/predefined-rest-commands.json")
                file(INSTALL
                    DESTINATION "${CMAKE_INSTALL_PREFIX}/bin/data"
                    FILES "${PROJECT_SOURCE_DIR}/data/predefined-rest-commands.json"
                )
            else()
                message("${PROJECT_SOURCE_DIR}/data/predefined-rest-commands.json was not found")
            endif()
            if(EXISTS "${PROJECT_SOURCE_DIR}/data/predefined-tcp-control.json")
                file(INSTALL
                    DESTINATION "${CMAKE_INSTALL_PREFIX}/bin/data"
                    FILES "${PROJECT_SOURCE_DIR}/data/predefined-tcp-control.json"
                          "${PROJECT_SOURCE_DIR}/data/EventModel.json"
                          "${PROJECT_SOURCE_DIR}/data/TcpControlActions.json"
                )
            else()
                message("${PROJECT_SOURCE_DIR}/data/predefined-tcp-control.json was not found")
            endif()
            if(BUILD_CPLAY_WITH_CLUX)
                if(EXISTS "${PROJECT_SOURCE_DIR}/data/clux-server.json")
                    file(INSTALL
                        DESTINATION "${CMAKE_INSTALL_PREFIX}/bin/data"
                        FILES "${PROJECT_SOURCE_DIR}/data/clux-server.json"
                    )
                else()
                    message("${PROJECT_SOURCE_DIR}/data/clux-server.json was not found")
                endif()
            endif()
            if(BUILD_CPLAY_WITH_MEDIA_MTX)
                if(EXISTS "${PROJECT_SOURCE_DIR}/data/mediamtx-servers.json")
                    file(INSTALL
                        DESTINATION "${CMAKE_INSTALL_PREFIX}/bin/data"
                        FILES "${PROJECT_SOURCE_DIR}/data/mediamtx-servers.json"
                    )
                else()
                    message("${PROJECT_SOURCE_DIR}/data/mediamtx-servers.json was not found")
                endif()
            endif()
            if(EXISTS "${QT_BIN_DIR}/data/icontheme.rcc")
                file(INSTALL
                    DESTINATION "${CMAKE_INSTALL_PREFIX}/bin/data"
                    FILES "${QT_BIN_DIR}/data/icontheme.rcc"
                )
            else()
                message("${QT_BIN_DIR}/data/icontheme.rcc was not found")
            endif()
        ]])
		if(BUILD_CPLAY_WITH_VULKAN_ENGINE)
			install(FILES "${PROJECT_SOURCE_DIR}/data/vulkan-engine-conf.json" DESTINATION "${CMAKE_INSTALL_PREFIX}/bin/data")
		endif()
		install(DIRECTORY DESTINATION "${CMAKE_INSTALL_PREFIX}/bin/data/log")
    endif() 
endif()
