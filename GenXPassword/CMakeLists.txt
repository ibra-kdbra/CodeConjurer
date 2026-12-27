cmake_minimum_required(VERSION 3.16...3.28)

file(STRINGS core/version.h GENX_VERSION_LINE REGEX "^#define GENX_VERSION ")
string(REGEX REPLACE ".*\"([0-9.]+)\".*" "\\1" GENX_VERSION "${GENX_VERSION_LINE}")
project(GenXPassword VERSION ${GENX_VERSION} LANGUAGES CXX)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release)
endif()

option(GENX_BUILD_CLI "Build the genxpass command line program" ON)
option(GENX_BUILD_GUI "Build the graphical program when Qt 6 or Qt 5.15 is available" ON)
include(CTest)
include(GNUInstallDirs)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
# Same place as with qmake: build/bin
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/bin)

add_library(genx_warnings INTERFACE)
if(MSVC)
    target_compile_options(genx_warnings INTERFACE /W4 /utf-8)
else()
    target_compile_options(genx_warnings INTERFACE -Wall -Wextra)
endif()

# Generation logic, no Qt, no input or output.
add_library(genx_core STATIC
    core/biguint.cpp core/biguint.h
    core/passphrase.cpp core/passphrase.h
    core/password.cpp core/password.h
    core/random.cpp core/random.h
    core/secret.cpp core/secret.h
    core/unicode.cpp core/unicode.h
    core/version.h
    data/words.cpp)
target_include_directories(genx_core PUBLIC core)
target_link_libraries(genx_core PRIVATE genx_warnings)
if(WIN32)
    target_link_libraries(genx_core PUBLIC bcrypt)
endif()

if(GENX_BUILD_CLI OR BUILD_TESTING)
    add_library(genx_cli STATIC cli/cli.cpp cli/cli.h)
    target_include_directories(genx_cli PUBLIC cli)
    target_link_libraries(genx_cli PUBLIC genx_core PRIVATE genx_warnings)
endif()

if(GENX_BUILD_CLI)
    add_executable(genxpass cli/main.cpp)
    target_link_libraries(genxpass PRIVATE genx_cli genx_warnings)
    install(TARGETS genxpass RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
endif()

if(GENX_BUILD_GUI)
    set(GENX_QT "")
    find_package(Qt6 QUIET COMPONENTS Widgets)
    if(Qt6_FOUND)
        set(GENX_QT Qt6)
    else()
        find_package(Qt5 5.15 QUIET COMPONENTS Widgets)
        if(Qt5_FOUND)
            set(GENX_QT Qt5)
        endif()
    endif()
endif()

if(GENX_BUILD_GUI AND GENX_QT)
    message(STATUS "GenXPassword: building the graphical program with ${GENX_QT} ${${GENX_QT}_VERSION}")
    # Its own library, so that the tests can use the window.
    add_library(genx_gui STATIC
        include/appearance.h src/appearance.cpp
        include/clipboardguard.h src/clipboardguard.cpp
        include/framelesswindow.h src/framelesswindow.cpp
        include/icons.h
        include/passwordgenerator.h src/passwordgenerator.cpp
        include/settings.h src/settings.cpp
        include/switchbutton.h src/switchbutton.cpp
        include/window.h src/window.cpp)
    set_target_properties(genx_gui PROPERTIES AUTOMOC ON)
    target_include_directories(genx_gui PUBLIC include)
    target_link_libraries(genx_gui PUBLIC genx_core ${GENX_QT}::Widgets PRIVATE genx_warnings)

    set(GENX_RESOURCES ${CMAKE_CURRENT_SOURCE_DIR}/resources/i18n.qrc ${CMAKE_CURRENT_SOURCE_DIR}/resources/icons.qrc
        ${CMAKE_CURRENT_SOURCE_DIR}/resources/qss.qrc)

    add_executable(GenXPassword WIN32 MACOSX_BUNDLE src/main.cpp ${GENX_RESOURCES})
    set_target_properties(GenXPassword PROPERTIES AUTORCC ON)
    if(WIN32)
        file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/icon.rc "IDI_ICON1 ICON \"${CMAKE_CURRENT_SOURCE_DIR}/icons/appIcon.ico\"\n")
        enable_language(RC)
        target_sources(GenXPassword PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/icon.rc)
    endif()
    target_link_libraries(GenXPassword PRIVATE genx_gui genx_warnings)

    install(TARGETS GenXPassword RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR} BUNDLE DESTINATION .)
    if(UNIX AND NOT APPLE)
        install(FILES install_scripts/genxpassword.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
        install(FILES icons/genxpassword.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
        install(FILES icons/genxpassword.png DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/512x512/apps)
    endif()
elseif(GENX_BUILD_GUI)
    message(STATUS "GenXPassword: neither Qt 6 nor Qt 5.15 (Widgets) found, skipping the graphical program")
endif()

if(BUILD_TESTING)
    add_subdirectory(tests)
endif()
