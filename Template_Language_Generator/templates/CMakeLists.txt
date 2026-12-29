{{#cmake}}
{{#has_license}}
# SPDX-License-Identifier: {{license_id}}
{{/has_license}}
cmake_minimum_required(VERSION {{cmake_version}}...3.28)
project({{file_name}}
  VERSION {{version}}
{{#description}}
  DESCRIPTION "{{description|cmake}}"
{{/description}}
  LANGUAGES {{cmake_language}})

{{#tests}}
include(CTest)    # defines the option BUILD_TESTING
{{/tests}}
include(GNUInstallDirs)

option({{macro_prefix}}SANITIZE "Build with AddressSanitizer and UndefinedBehaviorSanitizer" OFF)
option({{macro_prefix}}SPLIT_DEBUG "Move debug information to separate files, where gdb finds it" OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "Debug, Release, RelWithDebInfo or MinSizeRel" FORCE)
endif()

set(CMAKE_{{cmake_language}}_STANDARD {{std}})
set(CMAKE_{{cmake_language}}_STANDARD_REQUIRED ON)
set(CMAKE_{{cmake_language}}_EXTENSIONS OFF)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}/bin")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}/lib")
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}/lib")

add_compile_options(-Wall -Wextra)
if({{macro_prefix}}SANITIZE)
  add_compile_options(-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer)
  add_link_options(-fsanitize=address,undefined)
{{#static_program}}
else()    # AddressSanitizer does not work in a static program
  add_link_options(-static)
{{/static_program}}
endif()
{{#has_packages}}

find_package(PkgConfig REQUIRED)
{{#static_program}}
pkg_check_modules(PACKAGES REQUIRED{{#packages}} {{name}}{{/packages}})
{{/static_program}}
{{^static_program}}
pkg_check_modules({{macro_prefix}}PACKAGES REQUIRED IMPORTED_TARGET{{#packages}} {{name}}{{/packages}})
{{/static_program}}
{{/has_packages}}

# Moves the debug information of a target to a file beside it, with a link to it in the target.
function(split_debug target directory)
  if({{macro_prefix}}SPLIT_DEBUG AND CMAKE_OBJCOPY)
    set(file "$<TARGET_FILE:${target}>")
    add_custom_command(TARGET ${target} POST_BUILD
      COMMAND "${CMAKE_OBJCOPY}" --only-keep-debug "${file}" "${file}.debug"
      COMMAND "${CMAKE_OBJCOPY}" --strip-unneeded "--add-gnu-debuglink=${file}.debug" "${file}"
      VERBATIM)
    install(FILES "${file}.debug" DESTINATION "${directory}/.debug")
  endif()
endfunction()

# The lists of source files are read again at every build, so that new files are found.
{{#executable}}
file(GLOB_RECURSE sources CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/src/*.{{source_suffix}}")
list(REMOVE_ITEM sources "${PROJECT_SOURCE_DIR}/src/main.{{source_suffix}}")

{{#tests}}
# Everything except main.{{source_suffix}}. The program and the tests are linked with it.
{{/tests}}
{{^tests}}
# Everything except main.{{source_suffix}}, so that tests can be linked with it.
{{/tests}}
add_library({{identifier}}_parts OBJECT ${sources})
target_include_directories({{identifier}}_parts PUBLIC "${PROJECT_SOURCE_DIR}/src")
target_compile_definitions({{identifier}}_parts PUBLIC {{macro_prefix}}VERSION="${PROJECT_VERSION}")
{{#has_packages}}
{{#static_program}}
target_compile_options({{identifier}}_parts PUBLIC ${PACKAGES_STATIC_CFLAGS})
target_link_libraries({{identifier}}_parts PUBLIC ${PACKAGES_STATIC_LDFLAGS})
{{/static_program}}
{{^static_program}}
target_link_libraries({{identifier}}_parts PUBLIC PkgConfig::{{macro_prefix}}PACKAGES)
{{/static_program}}
{{/has_packages}}

# The targets have names of their own, because "test" or "install" would be taken.
add_executable({{identifier}}_program "${PROJECT_SOURCE_DIR}/src/main.{{source_suffix}}")
set_target_properties({{identifier}}_program PROPERTIES OUTPUT_NAME "{{file_name}}")
target_link_libraries({{identifier}}_program PRIVATE {{identifier}}_parts)
split_debug({{identifier}}_program "${CMAKE_INSTALL_BINDIR}")
install(TARGETS {{identifier}}_program RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
{{/executable}}
{{#library}}
file(GLOB_RECURSE sources CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/src/*.{{source_suffix}}")

# The targets have names of their own, because "test" or "install" would be taken.
{{#shared}}
add_library({{identifier}}_shared SHARED ${sources})
set_target_properties({{identifier}}_shared PROPERTIES
  EXPORT_NAME {{identifier}}
  VERSION ${PROJECT_VERSION}
  SOVERSION ${PROJECT_VERSION_MAJOR})
split_debug({{identifier}}_shared "${CMAKE_INSTALL_LIBDIR}")
add_library({{identifier}}::{{identifier}} ALIAS {{identifier}}_shared)
{{#static}}
add_library({{identifier}}_static STATIC ${sources})
add_library({{identifier}}::{{identifier}}_static ALIAS {{identifier}}_static)
set(libraries {{identifier}}_shared {{identifier}}_static)
{{/static}}
{{^static}}
set(libraries {{identifier}}_shared)
{{/static}}
{{/shared}}
{{^shared}}
add_library({{identifier}}_static STATIC ${sources})
set_target_properties({{identifier}}_static PROPERTIES EXPORT_NAME {{identifier}})
add_library({{identifier}}::{{identifier}} ALIAS {{identifier}}_static)
set(libraries {{identifier}}_static)
{{/shared}}

foreach(library IN LISTS libraries)
  # Only what is marked with {{macro_prefix}}API is visible outside of the library.
  set_target_properties(${library} PROPERTIES
    OUTPUT_NAME "{{link_name}}"
    {{cmake_language}}_VISIBILITY_PRESET hidden)
  target_include_directories(${library} PUBLIC
    "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>"
    "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>")
endforeach()
{{#has_packages}}
{{#shared}}
target_link_libraries({{identifier}}_shared PRIVATE PkgConfig::{{macro_prefix}}PACKAGES)
{{/shared}}
{{#static}}
target_link_libraries({{identifier}}_static PUBLIC PkgConfig::{{macro_prefix}}PACKAGES)
{{/static}}
{{/has_packages}}

add_executable({{identifier}}_example "${PROJECT_SOURCE_DIR}/example/main.{{source_suffix}}")
set_target_properties({{identifier}}_example PROPERTIES OUTPUT_NAME example)
target_link_libraries({{identifier}}_example PRIVATE {{identifier}}::{{identifier}})

install(DIRECTORY "${PROJECT_SOURCE_DIR}/include/" DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}")
install(TARGETS ${libraries} EXPORT {{identifier}}_targets
  ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}"
  LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}")

# For users with CMake: find_package({{file_name}}) and the target {{identifier}}::{{identifier}}
include(CMakePackageConfigHelpers)
set(package_directory "${CMAKE_INSTALL_LIBDIR}/cmake/{{file_name}}")
{{#has_packages}}
file(WRITE "${PROJECT_BINARY_DIR}/{{file_name}}Config.cmake" "include(CMakeFindDependencyMacro)
find_dependency(PkgConfig)
pkg_check_modules({{macro_prefix}}PACKAGES REQUIRED IMPORTED_TARGET{{#packages}} {{name}}{{/packages}})
include(\"\${CMAKE_CURRENT_LIST_DIR}/{{file_name}}Targets.cmake\")
")
{{/has_packages}}
{{^has_packages}}
file(WRITE "${PROJECT_BINARY_DIR}/{{file_name}}Config.cmake"
  "include(\"\${CMAKE_CURRENT_LIST_DIR}/{{file_name}}Targets.cmake\")\n")
{{/has_packages}}
write_basic_package_version_file("${PROJECT_BINARY_DIR}/{{file_name}}ConfigVersion.cmake"
  COMPATIBILITY SameMinorVersion)
install(EXPORT {{identifier}}_targets NAMESPACE {{identifier}}:: FILE {{file_name}}Targets.cmake
  DESTINATION "${package_directory}")
install(FILES
  "${PROJECT_BINARY_DIR}/{{file_name}}Config.cmake"
  "${PROJECT_BINARY_DIR}/{{file_name}}ConfigVersion.cmake"
  DESTINATION "${package_directory}")

# For all other users: pkg-config {{file_name}}. The prefix is found from the place of the file.
file(RELATIVE_PATH to_prefix
  "${CMAKE_INSTALL_FULL_LIBDIR}/pkgconfig" "${CMAKE_INSTALL_PREFIX}")
file(WRITE "${PROJECT_BINARY_DIR}/{{file_name}}.pc" "prefix=\${pcfiledir}/${to_prefix}
libdir=\${prefix}/${CMAKE_INSTALL_LIBDIR}
includedir=\${prefix}/${CMAKE_INSTALL_INCLUDEDIR}
{{#has_dollar}}
dollar=\$
{{/has_dollar}}

Name: {{file_name}}
{{#description}}
Description: {{description|pkgconfig|cmake}}
{{/description}}
{{^description}}
Description: {{title|pkgconfig|cmake}}
{{/description}}
Version: ${PROJECT_VERSION}
{{#has_packages}}
{{#shared}}
Requires.private:{{#packages}} {{name}}{{/packages}}
{{/shared}}
{{^shared}}
Requires:{{#packages}} {{name}}{{/packages}}
{{/shared}}
{{/has_packages}}
Cflags: -I\${includedir}
Libs: -L\${libdir} -l{{link_name}}
")
install(FILES "${PROJECT_BINARY_DIR}/{{file_name}}.pc"
  DESTINATION "${CMAKE_INSTALL_LIBDIR}/pkgconfig")
{{/library}}
{{#tests}}

# Every file tests/*.{{source_suffix}} is a test program.
if(BUILD_TESTING)
  file(GLOB tests CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/tests/*.{{source_suffix}}")
  foreach(source IN LISTS tests)
    get_filename_component(name "${source}" NAME_WE)
    add_executable({{identifier}}_tests_${name} "${source}")
    set_target_properties({{identifier}}_tests_${name} PROPERTIES
      OUTPUT_NAME "${name}"
      RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}/tests")
{{#executable}}
    target_link_libraries({{identifier}}_tests_${name} PRIVATE {{identifier}}_parts)
{{/executable}}
{{#library}}
    target_link_libraries({{identifier}}_tests_${name} PRIVATE {{identifier}}::{{identifier}})
{{/library}}
    add_test(NAME "${name}" COMMAND {{identifier}}_tests_${name})
  endforeach()
endif()
{{/tests}}

# "uninstall" removes the files that the last installation from this directory has copied.
file(WRITE "${PROJECT_BINARY_DIR}/uninstall.cmake" [=[
set(list "${CMAKE_CURRENT_LIST_DIR}/install_manifest.txt")
if(NOT EXISTS "${list}")
  message(FATAL_ERROR "Nothing has been installed from this directory: ${list} does not exist")
endif()
file(STRINGS "${list}" files)
foreach(file IN LISTS files)
  message(STATUS "Removing $ENV{DESTDIR}${file}")
  file(REMOVE "$ENV{DESTDIR}${file}")
  # Directories that belong to this project alone go too when they are empty.
  get_filename_component(directory "$ENV{DESTDIR}${file}" DIRECTORY)
  while(directory MATCHES "/(include/{{identifier}}|cmake/{{file_name}}|[.]debug)(/|$)")
    file(GLOB rest LIST_DIRECTORIES TRUE "${directory}/*")
    if(rest)
      break()
    endif()
    file(REMOVE_RECURSE "${directory}")
    get_filename_component(directory "${directory}" DIRECTORY)
  endwhile()
endforeach()
]=])
if(PROJECT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
  add_custom_target(uninstall
    COMMAND "${CMAKE_COMMAND}" -P "${PROJECT_BINARY_DIR}/uninstall.cmake")
endif()
{{/cmake}}
