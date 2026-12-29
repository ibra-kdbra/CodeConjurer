# Included by the collection and by every single example.
#
#   gl_example(NAME [ALSO OTHER])
#
# makes the program NAME from NAME.cpp and all files in shaders/. With ALSO it can use the shaders of
# the example OTHER as well.
include_guard(GLOBAL)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

# Names such as "tree" exist as commands already, therefore an own folder.
set(CMAKE_INSTALL_DOCDIR "" CACHE PATH "Folder for the texts and shaders")
if(NOT CMAKE_INSTALL_DOCDIR)
  set(CMAKE_INSTALL_DOCDIR "share/doc/opengl-examples" CACHE PATH "Folder for the texts and shaders" FORCE)
endif()
include(GNUInstallDirs)
set(GL_EXAMPLES_BINDIR "${CMAKE_INSTALL_LIBEXECDIR}/opengl-examples" CACHE STRING
  "Folder for the installed programs")

# Looked for here and not in kit/, because imported targets are only visible below the folder that found them.
find_package(glfw3 3.3 REQUIRED)
find_package(glm REQUIRED)
find_package(PNG REQUIRED)
find_package(OpenGL REQUIRED COMPONENTS OpenGL EGL)

get_filename_component(GL_EXAMPLES_ROOT "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
set(GL_EXAMPLES_CMAKE_DIR "${CMAKE_CURRENT_LIST_DIR}")

function(gl_examples_warnings target)
  if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(${target} PRIVATE -Wall -Wextra)
  endif()
endfunction()

# Writes the text of all files in the folders into a C++ source that defines kit::FUNCTION().
# The rule depends on the files, so a changed shader is part of the next build.
function(embed_shaders target function)
  set(paths "")
  foreach(folder IN LISTS ARGN)
    file(GLOB found CONFIGURE_DEPENDS "${folder}/*.*")
    list(APPEND paths ${found})
  endforeach()
  set(out "${CMAKE_CURRENT_BINARY_DIR}/${target}_${function}.cpp")
  string(REPLACE ";" "\n" lines "${paths}")
  file(GENERATE OUTPUT "${out}.list" CONTENT "${lines}\n")
  add_custom_command(OUTPUT "${out}"
    COMMAND "${CMAKE_COMMAND}" "-DOUT=${out}" "-DFUNCTION=${function}" -P "${GL_EXAMPLES_CMAKE_DIR}/embed.cmake"
    DEPENDS ${paths} "${out}.list" "${GL_EXAMPLES_CMAKE_DIR}/embed.cmake"
    COMMENT "Embedding the shaders of ${target}"
    VERBATIM)
  target_sources(${target} PRIVATE "${out}")
endfunction()

if(NOT TARGET kit)
  add_subdirectory("${GL_EXAMPLES_ROOT}/kit" "${CMAKE_BINARY_DIR}/kit")
endif()

function(gl_example name)
  cmake_parse_arguments(PARSE_ARGV 1 arg "" "ALSO" "")
  set(folders "${CMAKE_CURRENT_SOURCE_DIR}/shaders")
  if(arg_ALSO)
    list(APPEND folders "${GL_EXAMPLES_ROOT}/${arg_ALSO}/shaders")
  endif()
  add_executable(${name} ${name}.cpp)
  target_link_libraries(${name} PRIVATE kit)
  gl_examples_warnings(${name})
  embed_shaders(${name} exampleShaders ${folders})
  install(TARGETS ${name} RUNTIME DESTINATION "${GL_EXAMPLES_BINDIR}")
  install(DIRECTORY shaders DESTINATION "${CMAKE_INSTALL_DOCDIR}/${name}")
  install(FILES README.md DESTINATION "${CMAKE_INSTALL_DOCDIR}/${name}")
endfunction()
