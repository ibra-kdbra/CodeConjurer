# Writes the pages docs/problems/*.md into a C++ file, so that `algo help` can show them.
# Called at build time with -DPAGES=<directory> -DOUTPUT=<file>.
file(GLOB pages "${PAGES}/*.md")
list(SORT pages)
set(text "// Made from docs/problems by cmake/EmbedPages.cmake.\n#include <cstring>\n#include <string>\n\n")
string(APPEND text "namespace algo {\n\nconst char* helpPage(const std::string& problem);\n\n")
string(APPEND text "const char* helpPage(const std::string& problem) {\n")
foreach(page IN LISTS pages)
  get_filename_component(name "${page}" NAME_WE)
  file(READ "${page}" content)
  string(APPEND text "    if (problem == \"${name}\")\n        return R\"page(${content})page\";\n")
endforeach()
string(APPEND text "    return nullptr;\n}\n\n} // namespace algo\n")
file(WRITE "${OUTPUT}" "${text}")
