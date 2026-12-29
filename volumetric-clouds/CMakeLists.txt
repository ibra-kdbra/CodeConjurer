cmake_minimum_required(VERSION 3.16...4.0)
project(volumetric-clouds VERSION 1.0.0 LANGUAGES CXX)

option(WITH_WINDOW "Build the window and the renderer of the graphics card; needs Qt 6" ON)
include(CTest)  # BUILD_TESTING
include(GNUInstallDirs)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Debug, Release, RelWithDebInfo or MinSizeRel" FORCE)
endif()
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)

find_package(Threads REQUIRED)
find_package(ZLIB)

# --- Everything that needs neither Qt nor OpenGL ---

add_library(nimbus STATIC
    core/flight.cpp core/history.cpp core/image.cpp core/newfile.cpp core/noise.cpp core/presets.cpp core/quality.cpp core/render.cpp
    core/scene.cpp core/settings.cpp core/sky.cpp core/supply.cpp core/terrain.cpp cli/options.cpp cli/run.cpp)
target_include_directories(nimbus PUBLIC core cli)
target_compile_options(nimbus PUBLIC -Wall -Wextra)
# The same numbers on every processor: a multiplication and an addition are not joined.
target_compile_options(nimbus PUBLIC -ffp-contract=off)
target_compile_definitions(nimbus PRIVATE NIMBUS_VERSION="${PROJECT_VERSION}")
target_link_libraries(nimbus PUBLIC Threads::Threads)
if(ZLIB_FOUND)
    target_compile_definitions(nimbus PRIVATE NIMBUS_HAS_ZLIB)
    target_link_libraries(nimbus PRIVATE ZLIB::ZLIB)
else()
    message(STATUS "zlib was not found: pictures can be written as .ppm and .pfm, but not as .png")
endif()

# --- The window ---

set(HAS_WINDOW OFF)
if(WITH_WINDOW)
    find_package(Qt6 QUIET COMPONENTS Widgets OpenGL OpenGLWidgets)
    if(Qt6_FOUND)
        set(HAS_WINDOW ON)
        message(STATUS "Qt ${Qt6_VERSION} was found: the program gets its window")
    else()
        message(STATUS "Qt 6 (Widgets, OpenGL, OpenGLWidgets) was not found: the program is built without a window, it can only render pictures with the processor")
    endif()
endif()

if(HAS_WINDOW)
    set(shaders ${CMAKE_CURRENT_SOURCE_DIR}/gpu/shaders)
    set(shader_header ${CMAKE_CURRENT_BINARY_DIR}/shaders/shaders.hpp)
    add_custom_command(
        OUTPUT ${shader_header}
        COMMAND ${CMAKE_COMMAND} -DOUT=${shader_header}
                "-DSOURCES=full=${shaders}/full.vert|scene=${shaders}/scene.glsl|clouds=${shaders}/clouds.glsl|behind=${shaders}/behind.frag|cloudPass=${shaders}/clouds.frag|compose=${shaders}/compose.frag"
                -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed.cmake
        DEPENDS cmake/embed.cmake ${shaders}/full.vert ${shaders}/scene.glsl ${shaders}/clouds.glsl ${shaders}/behind.frag ${shaders}/clouds.frag ${shaders}/compose.frag
        COMMENT "Putting the shaders into a header"
        VERBATIM)
    add_library(nimbus_window STATIC
        gpu/card.cpp gpu/renderer.cpp ${shader_header}
        gui/panel.cpp gui/panel.hpp gui/state.hpp gui/view.cpp gui/view.hpp gui/window.cpp gui/window.hpp gui/start.cpp gui/start.hpp)
    set_target_properties(nimbus_window PROPERTIES AUTOMOC ON)
    target_include_directories(nimbus_window PUBLIC gpu gui PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/shaders)
    target_link_libraries(nimbus_window PUBLIC nimbus Qt6::Widgets Qt6::OpenGL Qt6::OpenGLWidgets)
    add_executable(volumetric-clouds gui/main.cpp)
    target_link_libraries(volumetric-clouds PRIVATE nimbus_window)
else()
    add_executable(volumetric-clouds cli/main.cpp)
    target_link_libraries(volumetric-clouds PRIVATE nimbus)
endif()

# --- Installation ---

install(TARGETS volumetric-clouds RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
if(HAS_WINDOW)
    # The icon is a picture that the program draws itself.
    if(ZLIB_FOUND AND NOT CMAKE_CROSSCOMPILING)
        set(icon ${CMAKE_CURRENT_BINARY_DIR}/volumetric-clouds.png)
        add_custom_command(
            OUTPUT ${icon}
            COMMAND volumetric-clouds --render ${icon} --renderer cpu --size 128x128 --preset dusk
            DEPENDS volumetric-clouds
            COMMENT "Drawing the icon"
            VERBATIM)
        add_custom_target(icon ALL DEPENDS ${icon})
        install(FILES ${icon} DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/128x128/apps)
    endif()
    install(FILES desktop/volumetric-clouds.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
endif()

if(BUILD_TESTING)
    add_subdirectory(tests)
endif()
