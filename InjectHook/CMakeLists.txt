cmake_minimum_required(VERSION 3.16)
project(InjectHook VERSION 1.0.0 LANGUAGES CXX)

if(CMAKE_SOURCE_DIR STREQUAL PROJECT_SOURCE_DIR)
  set(is_main_project ON)
  if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Type of the build" FORCE)
  endif()
else()
  set(is_main_project OFF)
endif()

option(BUILD_SHARED_LIBS "Build a shared library" OFF)
option(HOOK_BUILD_TOOLS "Build hookinfo and the examples" ${is_main_project})
option(HOOK_BUILD_TESTS "Build the tests" ${is_main_project})
option(HOOK_INSTALL "Create the install rules" ${is_main_project})
set(HOOK_SANITIZE "" CACHE STRING "Sanitizers for everything, for example address,undefined or thread")
if(NOT HOOK_SANITIZE AND CMAKE_CXX_FLAGS MATCHES "-fsanitize=([^ ]+)")
  set(HOOK_SANITIZE "${CMAKE_MATCH_1}")  # chosen with the general flags of the compiler
endif()

include(GNUInstallDirs)

add_library(injecthook
  src/decoder.cpp
  src/engine.cpp
  src/relocation.cpp
  src/system_linux.cpp
  src/system_windows.cpp)
add_library(InjectHook::injecthook ALIAS injecthook)
target_compile_features(injecthook PUBLIC cxx_std_17)
target_include_directories(injecthook PUBLIC
  $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>
  $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)
target_link_libraries(injecthook PRIVATE ${CMAKE_DL_LIBS})
get_target_property(library_type injecthook TYPE)
if(library_type STREQUAL SHARED_LIBRARY)
  target_compile_definitions(injecthook PUBLIC HOOK_SHARED)
endif()
set_target_properties(injecthook PROPERTIES
  CXX_EXTENSIONS OFF
  POSITION_INDEPENDENT_CODE ON
  CXX_VISIBILITY_PRESET hidden
  VISIBILITY_INLINES_HIDDEN ON
  VERSION ${PROJECT_VERSION}
  SOVERSION ${PROJECT_VERSION_MAJOR}
  WINDOWS_EXPORT_ALL_SYMBOLS ON)

# Settings for the code of this project only; programs that use the library do not get them.
add_library(hook_settings INTERFACE)
target_compile_features(hook_settings INTERFACE cxx_std_17)
if(MSVC)
  target_compile_options(hook_settings INTERFACE /W4)
else()
  target_compile_options(hook_settings INTERFACE -Wall -Wextra)
  if(MINGW)
    target_link_options(hook_settings INTERFACE -static)
  endif()
  if(HOOK_SANITIZE)
    target_compile_options(hook_settings INTERFACE -fsanitize=${HOOK_SANITIZE} -fno-omit-frame-pointer)
    target_link_options(hook_settings INTERFACE -fsanitize=${HOOK_SANITIZE})
    if(HOOK_SANITIZE MATCHES thread)
      # The sanitizer sees neither the lock that several copies of the library share nor that the
      # system is called directly for new memory, and reports races between them that do not exist.
      set_source_files_properties(src/system_linux.cpp PROPERTIES COMPILE_OPTIONS -fno-sanitize=thread)
    endif()
    if(CMAKE_CXX_COMPILER_ID MATCHES Clang AND HOOK_SANITIZE MATCHES undefined)
      # The functions that the tests generate have no description of their type in front of them.
      target_compile_options(hook_settings INTERFACE -fno-sanitize=function)
    endif()
  endif()
endif()
target_link_libraries(injecthook PRIVATE $<BUILD_INTERFACE:hook_settings>)

if(HOOK_BUILD_TOOLS)
  add_executable(hookinfo tools/hookinfo.cpp)
  target_link_libraries(hookinfo PRIVATE injecthook hook_settings)
  add_subdirectory(examples)
endif()

if(HOOK_INSTALL)
  include(CMakePackageConfigHelpers)
  install(TARGETS injecthook EXPORT InjectHookTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
  install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
  if(HOOK_BUILD_TOOLS)
    install(TARGETS hookinfo RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
  endif()
  set(package_dir ${CMAKE_INSTALL_LIBDIR}/cmake/InjectHook)
  install(EXPORT InjectHookTargets NAMESPACE InjectHook:: DESTINATION ${package_dir})
  configure_package_config_file(cmake/InjectHookConfig.cmake.in
    ${PROJECT_BINARY_DIR}/InjectHookConfig.cmake INSTALL_DESTINATION ${package_dir})
  write_basic_package_version_file(${PROJECT_BINARY_DIR}/InjectHookConfigVersion.cmake
    COMPATIBILITY SameMajorVersion)
  install(FILES
    ${PROJECT_BINARY_DIR}/InjectHookConfig.cmake
    ${PROJECT_BINARY_DIR}/InjectHookConfigVersion.cmake
    DESTINATION ${package_dir})
endif()

if(HOOK_BUILD_TESTS)
  include(CTest)
  if(BUILD_TESTING)
    add_subdirectory(tests)
  endif()
endif()
