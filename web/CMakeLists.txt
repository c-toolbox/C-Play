#
# Copyright: 2026 Erik Sunden <eriksunden85@gmail.com>
#
# SPDX-License-Identifier: GPL-3.0-or-later
#

# Web apps served by the C-Play HTTP server. Each is built with pnpm into its dist folder and
# installed to bin/data/web/<name>, where the server looks for it.
if(BUILD_CPLAY_WEB_VIEWS)
    if(WIN32)
        find_program(PNPM_EXECUTABLE NAMES pnpm.cmd pnpm)
    else()
        find_program(PNPM_EXECUTABLE NAMES pnpm)
        # In WSL the Windows PATH is appended, which finds the Windows pnpm (under /mnt/<drive>),
        # and that cannot run without a Windows node. Only accept a native pnpm.
        if(PNPM_EXECUTABLE MATCHES "^/mnt/[a-zA-Z]/")
            message(STATUS "Ignoring Windows pnpm found through the WSL PATH: ${PNPM_EXECUTABLE}")
            set(PNPM_EXECUTABLE "PNPM_EXECUTABLE-NOTFOUND" CACHE FILEPATH "" FORCE)
        endif()
    endif()
endif()

function(cplay_web_app name description)
    set(_dir "${CMAKE_CURRENT_SOURCE_DIR}/${name}")
    # On Windows the app is built in place (web/<name>/dist). Elsewhere it is built in a copy in the
    # build tree: node_modules holds platform-specific binaries (esbuild, rollup), so building in a
    # source tree that is shared with a Windows checkout (e.g. from WSL) would break the other side.
    if(WIN32)
        set(_build_dir "${_dir}")
    else()
        set(_build_dir "${CMAKE_CURRENT_BINARY_DIR}/${name}")
    endif()
    if(BUILD_CPLAY_WEB_VIEWS)
        if(PNPM_EXECUTABLE)
            file(GLOB_RECURSE _sources CONFIGURE_DEPENDS "${_dir}/src/*" "${_dir}/public/*")
            set(_files index.html package.json pnpm-lock.yaml vite.config.ts svelte.config.js tsconfig.json)
            set(_copy_commands "")
            if(NOT WIN32)
                set(_copy_commands
                    COMMAND "${CMAKE_COMMAND}" -E rm -rf "${_build_dir}/src" "${_build_dir}/public"
                    COMMAND "${CMAKE_COMMAND}" -E copy_directory "${_dir}/src" "${_build_dir}/src"
                    COMMAND "${CMAKE_COMMAND}" -E copy_directory "${_dir}/public" "${_build_dir}/public")
                foreach(_file ${_files})
                    list(APPEND _copy_commands COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${_dir}/${_file}" "${_build_dir}/${_file}")
                endforeach()
            endif()
            list(TRANSFORM _files PREPEND "${_dir}/" OUTPUT_VARIABLE _file_paths)
            add_custom_command(
                OUTPUT "${_build_dir}/dist/index.html"
                ${_copy_commands}
                COMMAND "${PNPM_EXECUTABLE}" install --frozen-lockfile
                COMMAND "${PNPM_EXECUTABLE}" run build
                WORKING_DIRECTORY "${_build_dir}"
                DEPENDS ${_sources} ${_file_paths}
                COMMENT "Building the ${description} (web/${name})"
                VERBATIM)
            add_custom_target(${name}_web ALL DEPENDS "${_build_dir}/dist/index.html")
            set_target_properties(${name}_web PROPERTIES FOLDER "Web")
        else()
            message(STATUS "pnpm not found, build web/${name} by hand: pnpm install && pnpm build")
        endif()
    endif()

    # Asset names change with every build: clear the last install, so only this build remains.
    # Not without a build to replace it (dist is optional).
    set(_destination "${CMAKE_INSTALL_PREFIX}/bin/data/web/${name}")
    install(CODE "
        if(EXISTS \"${_build_dir}/dist/index.html\")
            file(REMOVE_RECURSE \"\$ENV{DESTDIR}${_destination}\")
        endif()
    ")
    install(DIRECTORY "${_build_dir}/dist/"
        DESTINATION "${_destination}" OPTIONAL)
endfunction()

cplay_web_app(presentation_mode "presenter view")
cplay_web_app(movie_mode "movie view")
cplay_web_app(layer_mode "layer view")
cplay_web_app(views_mode "start page of the web views")
