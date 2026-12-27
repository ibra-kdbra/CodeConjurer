# Installs the library into a directory of its own and uses it from outside, in every way that is
# promised.
#   cmake -D SOURCE=<library> -D WORK=<directory> -D SHARED=ON|OFF -D VERSION=<version>
#         -D GENERATOR=<name> -D COMPILER=<path> -D FLAGS=<flags> [-D BUILD=<directory>] -P package.cmake
# BUILD is a finished build of that kind; without it, the library is built here.
cmake_minimum_required(VERSION 3.16)

function(run)
  cmake_parse_arguments(arg "FAILS" "OUTPUT;MATCHES" "COMMAND" ${ARGN})
  execute_process(COMMAND ${arg_COMMAND} RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE output)
  string(REPLACE ";" " " command "${arg_COMMAND}")
  if(arg_FAILS AND status EQUAL 0)
    message(FATAL_ERROR "this should have failed: ${command}\n${output}")
  elseif(NOT arg_FAILS AND NOT status EQUAL 0)
    message(FATAL_ERROR "status ${status}: ${command}\n${output}")
  endif()
  if(arg_MATCHES AND NOT output MATCHES "${arg_MATCHES}")
    message(FATAL_ERROR "expected \"${arg_MATCHES}\" from: ${command}\n${output}")
  endif()
  if(arg_OUTPUT)
    set(${arg_OUTPUT} "${output}" PARENT_SCOPE)
  endif()
endfunction()

set(expected "{\"address\":{\"city\":\"London\"},\"born\":1815,\"name\":\"Ada\",\"tags\":[\"math\",\"engines\",1.5]}
[\"math\",\"engines\",1.5]
line 1, column 4: end of text inside an array
unexpected_end
/name integer
{\"a\":\"1\"}
${VERSION}
")

function(build_and_run directory)
  run(COMMAND ${CMAKE_COMMAND} --build ${directory} --parallel 2)
  run(COMMAND ${directory}/consumer OUTPUT output)
  if(NOT output STREQUAL expected)
    message(FATAL_ERROR "the consumer in ${directory} printed:\n${output}")
  endif()
endfunction()

set(common -G ${GENERATOR} -D CMAKE_CXX_COMPILER=${COMPILER} "-DCMAKE_CXX_FLAGS=${FLAGS}")
set(consumer_source ${SOURCE}/tests/consumer)
file(REMOVE_RECURSE ${WORK})
file(MAKE_DIRECTORY ${WORK})

# ---- Build and install
if(NOT BUILD)
  set(BUILD ${WORK}/build)
  run(COMMAND ${CMAKE_COMMAND} -S ${SOURCE} -B ${BUILD} ${common} -D CMAKE_BUILD_TYPE=Debug -D BUILD_TESTING=OFF
              -D BUILD_SHARED_LIBS=${SHARED})
  run(COMMAND ${CMAKE_COMMAND} --build ${BUILD} --parallel 2)
endif()
run(COMMAND ${CMAKE_COMMAND} --install ${BUILD} --prefix ${WORK}/first)
# The installed files may be moved as a whole.
file(RENAME ${WORK}/first ${WORK}/prefix)
set(prefix ${WORK}/prefix)

# The tool finds the library without any help.
run(COMMAND ${prefix}/bin/jsonconv --version MATCHES "^jsonconv ${VERSION}\n$")

# ---- find_package, with and without a version
run(COMMAND ${CMAKE_COMMAND} -B ${WORK}/plain -S ${consumer_source} ${common} -D WAY=package -D CMAKE_PREFIX_PATH=${prefix})
build_and_run(${WORK}/plain)

function(request version where)
  run(COMMAND ${CMAKE_COMMAND} -B ${WORK}/version -S ${consumer_source} -G ${GENERATOR} -D WAY=version
              -D CMAKE_PREFIX_PATH=${where} "-DREQUEST=${version}" ${ARGN})
  file(REMOVE_RECURSE ${WORK}/version)
endfunction()
string(REGEX MATCH "^[0-9]+" major ${VERSION})
math(EXPR next "${major} + 1")
math(EXPR previous "${major} - 1")
request("" ${prefix})
request(${major} ${prefix})
request("${VERSION} EXACT" ${prefix})
request(${major}.999 ${prefix} FAILS MATCHES "compatible")
request(${next} ${prefix} FAILS MATCHES "compatible")
request(${previous} ${prefix} FAILS MATCHES "compatible")

# A later version of the package, for programs that ask for an earlier one.
file(COPY ${prefix}/ DESTINATION ${WORK}/later)
file(GLOB_RECURSE version_file ${WORK}/later/JsonConverterConfigVersion.cmake)
file(READ ${version_file} content)
string(REPLACE "${VERSION}" "${major}.7.1" content "${content}")
file(WRITE ${version_file} "${content}")
request(${VERSION} ${WORK}/later)
request(${major}.6 ${WORK}/later)
request(${major}.8 ${WORK}/later FAILS MATCHES "compatible")
request(${previous}.0 ${WORK}/later FAILS MATCHES "compatible")

# ---- The build directory as a package, and the source directory as a part of the project
run(COMMAND ${CMAKE_COMMAND} -B ${WORK}/tree -S ${consumer_source} ${common} -D WAY=package
            -D JsonConverter_DIR=${BUILD})
build_and_run(${WORK}/tree)
set(kind "")
if(SHARED)
  set(kind -D BUILD_SHARED_LIBS=ON)  # static is what one gets without a word
endif()
run(COMMAND ${CMAKE_COMMAND} -B ${WORK}/part -S ${consumer_source} ${common} -D WAY=subdirectory
            -D LIBRARY_SOURCE=${SOURCE} ${kind})
build_and_run(${WORK}/part)
run(COMMAND ${CMAKE_COMMAND} --install ${WORK}/part --prefix ${WORK}/nothing)
if(EXISTS ${WORK}/nothing)
  message(FATAL_ERROR "the library installs files although it is a part of another project")
endif()

# ---- pkg-config
find_program(PKG_CONFIG pkg-config)
if(PKG_CONFIG)
  file(GLOB_RECURSE pc_file ${prefix}/jsonconverter.pc)
  get_filename_component(pc_directory ${pc_file} DIRECTORY)
  set(ENV{PKG_CONFIG_PATH} ${pc_directory})
  run(COMMAND ${PKG_CONFIG} --modversion jsonconverter MATCHES "^${VERSION}\n$")
  run(COMMAND ${PKG_CONFIG} --cflags --libs jsonconverter OUTPUT pc_flags)
  string(STRIP "${pc_flags}" pc_flags)
  separate_arguments(pc_flags UNIX_COMMAND "${pc_flags}")
  separate_arguments(flags UNIX_COMMAND "${FLAGS}")
  get_filename_component(library_directory ${pc_directory} DIRECTORY)
  file(MAKE_DIRECTORY ${WORK}/pc)
  run(COMMAND ${COMPILER} ${flags} -std=c++17 ${consumer_source}/consumer.cpp ${pc_flags}
              -Wl,-rpath,${library_directory} -o ${WORK}/pc/consumer)
  run(COMMAND ${WORK}/pc/consumer OUTPUT output)
  if(NOT output STREQUAL expected)
    message(FATAL_ERROR "the consumer built with pkg-config printed:\n${output}")
  endif()
else()
  message(STATUS "pkg-config was not found; its file is not tested")
endif()

# ---- What the shared library shows to the outside
find_program(NM nm)
if(SHARED AND NM)
  file(GLOB_RECURSE library ${prefix}/libjsonconverter.so)
  if(library)
    run(COMMAND ${NM} -DC --defined-only ${library} OUTPUT symbols)
    if(NOT symbols MATCHES "jsonconverter::try_read\\(" OR NOT symbols MATCHES "typeinfo for jsonconverter::Error")
      message(FATAL_ERROR "the interface is not exported")
    endif()
    if(symbols MATCHES "jsonconverter::(Parser|utf8|file_system|detail::NameIndex|to_double)")
      message(FATAL_ERROR "the library exports its inner parts: ${CMAKE_MATCH_0}")
    endif()
  endif()
endif()
file(REMOVE_RECURSE ${WORK})
