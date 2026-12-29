cmake_minimum_required(VERSION 3.16...3.28)
project(FmPatches VERSION 1.0.0 LANGUAGES CXX DESCRIPTION "Converters for FM instruments")

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Kind of the build" FORCE)
endif()

if(NOT CMAKE_CXX_STANDARD)
  set(CMAKE_CXX_STANDARD 17)
endif()
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(SANITIZE "" CACHE STRING "Sanitizers for a check, for example address,undefined")

include(CTest)
include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

if(MSVC)
  add_compile_options(/W4 /utf-8)
else()
  add_compile_options(-Wall -Wextra -Wpedantic -Wshadow -Wconversion)
endif()
if(SANITIZE)
  add_compile_options(-fsanitize=${SANITIZE} -fno-sanitize-recover=all -fno-omit-frame-pointer)
  add_link_options(-fsanitize=${SANITIZE})
endif()

# The instruments and the file formats
add_library(fmpatches STATIC
  src/model/demo.cpp
  src/model/instrument.cpp
  src/model/report.cpp
  src/model/text.cpp
  src/formats/bnk.cpp
  src/formats/ibk.cpp
  src/formats/music.cpp
  src/formats/opl_files.cpp
  src/formats/opn.cpp
  src/formats/patch_table.cpp)
add_library(FmPatches::fmpatches ALIAS fmpatches)
target_compile_features(fmpatches PUBLIC cxx_std_17)
target_include_directories(fmpatches PUBLIC
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/src>
  $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}/fmpatches>)

# More encodings for the table of patches, if the C library has them. Nothing is linked for it.
find_package(Iconv QUIET)
if(Iconv_FOUND AND Iconv_IS_BUILT_IN)
  target_compile_definitions(fmpatches PRIVATE FM_WITH_ICONV)
else()
  message(STATUS "No iconv in the C library: --encoding knows only the built-in encodings")
endif()

# The commands as functions, and one program for each
add_library(fmtools STATIC
  src/tools/bank_tools.cpp
  src/tools/command_line.cpp
  src/tools/files.cpp
  src/tools/other_tools.cpp
  src/tools/run.cpp)
target_link_libraries(fmtools PUBLIC fmpatches)
target_compile_definitions(fmtools PRIVATE FM_VERSION="${PROJECT_VERSION}")

set(FM_TOOLS bnk2mml bnk2opl bnk2sbi ibk2mml ibk2opl ibk2sbi csvtowjini opndumper fmdemo)
foreach(tool IN LISTS FM_TOOLS)
  add_executable(${tool} src/tools/main.cpp)
  target_compile_definitions(${tool} PRIVATE FM_TOOL="${tool}")
  target_link_libraries(${tool} PRIVATE fmtools)
endforeach()

install(TARGETS ${FM_TOOLS} RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(TARGETS fmpatches EXPORT FmPatchesTargets ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
foreach(part model formats)
  install(DIRECTORY src/${part} DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/fmpatches FILES_MATCHING PATTERN "*.hpp")
endforeach()
install(EXPORT FmPatchesTargets NAMESPACE FmPatches:: DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/FmPatches FILE FmPatchesConfig.cmake)
write_basic_package_version_file(${CMAKE_CURRENT_BINARY_DIR}/FmPatchesConfigVersion.cmake COMPATIBILITY SameMajorVersion)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/FmPatchesConfigVersion.cmake DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/FmPatches)

if(BUILD_TESTING)
  add_subdirectory(tests)
endif()
