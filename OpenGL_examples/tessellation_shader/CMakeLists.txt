cmake_minimum_required(VERSION 3.16...3.28)
project(tessellation_shader LANGUAGES CXX)
include("${CMAKE_CURRENT_LIST_DIR}/../cmake/GlExample.cmake")
gl_example(tessellation_shader)
