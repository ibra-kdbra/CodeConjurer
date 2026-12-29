#include "lanthorn/shader_text.h"

#include <algorithm>
#include <cctype>

namespace lanthorn {
namespace {

void expand(const std::string& name, const ShaderSource& source, ShaderText& out) {
  if (std::find(out.files.begin(), out.files.end(), name) != out.files.end()) return;
  const std::optional<std::string> content = source(name);
  if (!content) throw Error("the shader file '" + name + "' is missing");
  const std::size_t number = out.files.size();
  out.files.push_back(name);
  out.text += "#line 1 " + std::to_string(number) + "\n";
  std::size_t line = 0;
  for (std::size_t begin = 0; begin < content->size();) {
    const std::size_t end = std::min(content->find('\n', begin), content->size());
    const std::string one = content->substr(begin, end - begin);
    begin = end + 1;
    ++line;
    const std::size_t first = one.find_first_not_of(" \t");
    if (first == std::string::npos || one.compare(first, 8, "#include") != 0) {
      out.text += one + "\n";
      continue;
    }
    const std::size_t open = one.find('"', first);
    const std::size_t close = open == std::string::npos ? open : one.find('"', open + 1);
    if (close == std::string::npos) throw Error(name + ": line " + std::to_string(line) + ": #include needs a name in quotes");
    expand(one.substr(open + 1, close - open - 1), source, out);
    out.text += "#line " + std::to_string(line + 1) + " " + std::to_string(number) + "\n";
  }
}

}  // namespace

ShaderText expand_shader(const std::string& name, const ShaderSource& source, const std::vector<std::string>& defines, const std::string& version) {
  ShaderText out;
  out.text = "#version " + version + "\n";
  for (const std::string& define : defines) out.text += "#define " + define + "\n";
  expand(name, source, out);
  return out;
}

std::string name_shader_files(const std::string& log, const std::vector<std::string>& files) {
  std::string out;
  for (std::size_t begin = 0; begin < log.size();) {
    const std::size_t end = std::min(log.find('\n', begin), log.size());
    std::string line = log.substr(begin, end - begin);
    begin = end + 1;
    // The number stands at the start, or behind "ERROR: ".
    const std::size_t start = line.rfind("ERROR: ", 0) == 0 ? 7 : 0;
    std::size_t digits = start;
    while (digits < line.size() && std::isdigit(static_cast<unsigned char>(line[digits])) != 0) ++digits;
    if (digits > start && digits - start < 6 && digits < line.size() && (line[digits] == ':' || line[digits] == '(')) {
      const std::size_t number = std::stoul(line.substr(start, digits - start));
      if (number < files.size()) line.replace(start, digits - start, files[number]);
    }
    out += line + "\n";
  }
  return out;
}

}  // namespace lanthorn
