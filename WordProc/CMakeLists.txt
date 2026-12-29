cmake_minimum_required(VERSION 3.16)
project(WordProc VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Debug, Release, RelWithDebInfo or MinSizeRel" FORCE)
endif()

include(CTest)
include(GNUInstallDirs)

set(WORDPROC_QT "" CACHE STRING "Version of Qt: 5 or 6; empty takes the newest that is installed")
if(WORDPROC_QT)
    set(qt_names Qt${WORDPROC_QT})
else()
    set(qt_names Qt6 Qt5)
endif()
find_package(QT NAMES ${qt_names} QUIET COMPONENTS Widgets PrintSupport)
if(NOT QT_FOUND)
    message(FATAL_ERROR "Qt was not found. On Debian and Ubuntu install the package qt6-base-dev "
                        "or, for Qt 5, qtbase5-dev.")
endif()
set(QT Qt${QT_VERSION_MAJOR})
find_package(${QT} 5.15 REQUIRED COMPONENTS Widgets PrintSupport)
find_package(ZLIB QUIET)
if(NOT ZLIB_FOUND)
    message(FATAL_ERROR "zlib was not found. On Debian and Ubuntu install the package zlib1g-dev.")
endif()
message(STATUS "Qt ${${QT}_VERSION}")

add_library(wordproc-options INTERFACE)
target_compile_definitions(wordproc-options INTERFACE
    QT_NO_CAST_FROM_ASCII QT_NO_CAST_TO_ASCII QT_NO_NARROWING_CONVERSIONS_IN_CONNECT
    WORDPROC_VERSION="${PROJECT_VERSION}")
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(wordproc-options INTERFACE -Wall -Wextra -pedantic)
endif()

# Documents, formats, search and settings: no widgets.
add_library(wordproc-core STATIC
    src/core/document.cpp
    src/core/editing.cpp
    src/core/encoding.cpp
    src/core/format.cpp
    src/core/html_reader.cpp
    src/core/html_writer.cpp
    src/core/i18n.cpp
    src/core/markdown.cpp
    src/core/names.cpp
    src/core/odt_reader.cpp
    src/core/odt_writer.cpp
    src/core/pages.cpp
    src/core/picture.cpp
    src/core/recovery.cpp
    src/core/search.cpp
    src/core/settings.cpp
    src/core/storage.cpp
    src/core/zip.cpp
    translations/translations.qrc)
target_include_directories(wordproc-core PUBLIC src/core)
target_link_libraries(wordproc-core PUBLIC ${QT}::Gui wordproc-options PRIVATE ZLIB::ZLIB)

add_subdirectory(src/gui)
if(BUILD_TESTING)
    add_subdirectory(tests)
endif()
