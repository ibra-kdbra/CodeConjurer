# Installs the project, then builds and runs a small program with find_package, and once more with add_subdirectory:
#     cmake -D BUILD=... -D SOURCE=... -D CONSUMER=... -D WORK=... -D CONFIG=... -D COMPILER=... -P install.cmake

cmake_policy(VERSION 3.16)

function(run)
    execute_process(COMMAND ${ARGN} RESULT_VARIABLE status OUTPUT_VARIABLE text ERROR_VARIABLE text)
    if(NOT status EQUAL 0)
        message(FATAL_ERROR "failed (${status}): ${ARGN}\n${text}")
    endif()
endfunction()

file(REMOVE_RECURSE "${WORK}")
run("${CMAKE_COMMAND}" --install "${BUILD}" --prefix "${WORK}/installed" --config "${CONFIG}")

file(GLOB_RECURSE installed RELATIVE "${WORK}/installed" "${WORK}/installed/*")
foreach(needed introspective.h introspective_lua.h introspectiveConfig.cmake introspectiveConfigVersion.cmake)
    if(NOT "${installed}" MATCHES "/${needed}(;|$)")
        message(FATAL_ERROR "${needed} is not installed, only: ${installed}")
    endif()
endforeach()

foreach(way package subdirectory)
    if(way STREQUAL "package")
        set(options "-DCMAKE_PREFIX_PATH=${WORK}/installed")
    else()
        set(options "-DSOURCE_OF_INTROSPECTIVE=${SOURCE}")
    endif()
    run("${CMAKE_COMMAND}" -S "${CONSUMER}" -B "${WORK}/${way}" "-DCMAKE_CXX_COMPILER=${COMPILER}"
        "-DCMAKE_BUILD_TYPE=Release" ${options})
    run("${CMAKE_COMMAND}" --build "${WORK}/${way}" --config Release)
    find_program(program_${way} consumer PATHS "${WORK}/${way}" "${WORK}/${way}/Release" NO_DEFAULT_PATH)
    run("${program_${way}}")
endforeach()
file(REMOVE_RECURSE "${WORK}")
