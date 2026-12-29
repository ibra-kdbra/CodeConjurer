// Shader sources made of several files: #include "name" and defines, with error messages that name the file and its line.
#pragma once

#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "lanthorn/error.h"

namespace lanthorn {

struct ShaderText {
  std::string text;
  std::vector<std::string> files;  // the number of a file in messages of the compiler is its place here
};
using ShaderSource = std::function<std::optional<std::string>(const std::string& name)>;

// Puts `version` first, then a #define for every entry of `defines`, then the file with its includes. Every file is taken once.
// Throws Error for files that are missing.
ShaderText expand_shader(const std::string& name, const ShaderSource& source, const std::vector<std::string>& defines, const std::string& version = "330 core");

// Replaces the numbers of files at the start of the lines of a compiler's message ("1:12(3):" or "1(12) :") by their names.
std::string name_shader_files(const std::string& log, const std::vector<std::string>& files);

}  // namespace lanthorn
