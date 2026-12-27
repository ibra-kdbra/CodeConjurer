# Installs into an empty folder and uninstalls again:
# cmake -DSCRIPT=... -DBUILD_DIR=... -DWORK_DIR=... -P install_script_test.cmake
cmake_minimum_required(VERSION 3.16)

set(root "${WORK_DIR}/install root")
file(REMOVE_RECURSE "${root}")
file(MAKE_DIRECTORY "${root}/usr/share/GenXPassword/qss" "${root}/usr/share/applications"
    "${root}/usr/local/bin")
# Left behind by version 2.0.0, and something that is none of our business.
file(WRITE "${root}/usr/share/GenXPassword/qss/dark.css" "")
file(WRITE "${root}/usr/share/applications/GenXPassword.desktop" "")
file(WRITE "${root}/usr/local/bin/other" "")

function(run_script)
    # From another folder on purpose: the paths must not depend on where the script is started.
    execute_process(COMMAND ${CMAKE_COMMAND} -E env "BUILD_DIR=${BUILD_DIR}" "DESTDIR=${root}" bash "${SCRIPT}" ${ARGN}
        WORKING_DIRECTORY / RESULT_VARIABLE status OUTPUT_VARIABLE out ERROR_VARIABLE err)
    if(NOT status EQUAL 0)
        message(FATAL_ERROR "${SCRIPT} ${ARGN}: ${status}\n${out}\n${err}")
    endif()
endfunction()

run_script(install)
foreach(file opt/GenXPassword/bin/GenXPassword usr/share/applications/genxpassword.desktop
        usr/share/icons/hicolor/scalable/apps/genxpassword.svg)
    if(NOT EXISTS "${root}/${file}")
        message(SEND_ERROR "not installed: ${file}")
    endif()
endforeach()
if(EXISTS "${root}/usr/share/applications/GenXPassword.desktop")
    message(SEND_ERROR "two menu entries after an update")
endif()
file(READ_SYMLINK "${root}/usr/local/bin/GenXPassword" link)
if(NOT link STREQUAL "/opt/GenXPassword/bin/GenXPassword")
    message(SEND_ERROR "wrong link: ${link}")
endif()

run_script(uninstall)
file(GLOB_RECURSE left LIST_DIRECTORIES false RELATIVE "${root}" "${root}/*")
if(NOT left STREQUAL "usr/local/bin/other")
    message(SEND_ERROR "after uninstalling: ${left}")
endif()
file(REMOVE_RECURSE "${root}")
