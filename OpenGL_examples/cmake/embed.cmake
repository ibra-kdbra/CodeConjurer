# cmake -DOUT=file.cpp -DFUNCTION=name -P embed.cmake
# Reads the names of the shader files from file.cpp.list and writes their text into file.cpp.
# Not file(STRINGS), which ends a line at the first letter that is not ASCII.
file(READ "${OUT}.list" paths)
string(REGEX REPLACE "\n+$" "" paths "${paths}")
string(REPLACE "\n" ";" paths "${paths}")
file(WRITE "${OUT}.new" "// Generated from the shader files.\n#include \"kit/sources.h\"\n\nnamespace kit {\n"
  "const std::vector<ShaderSource>& ${FUNCTION}() {\n  static const std::vector<ShaderSource> files{\n")
foreach(path IN LISTS paths)
  get_filename_component(name "${path}" NAME)
  file(READ "${path}" text)
  file(APPEND "${OUT}.new" "{\"${name}\", R\"glsl(${text})glsl\"},\n")
endforeach()
file(APPEND "${OUT}.new" "  };\n  return files;\n}\n}  // namespace kit\n")
file(RENAME "${OUT}.new" "${OUT}")
