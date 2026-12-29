cmake_minimum_required(VERSION 3.16...3.28)
project(volumetric_light LANGUAGES CXX)
include("${CMAKE_CURRENT_LIST_DIR}/../cmake/GlExample.cmake")
gl_example(volumetric_light ALSO shadow_mapping)
