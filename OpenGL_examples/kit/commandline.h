// Command line of all examples. Nothing here needs a display.
#pragma once
#include <functional>
#include <glm/glm.hpp>
#include <optional>
#include <string>
#include <vector>

namespace kit {

// Place of the camera and the point it looks at.
struct View {
  glm::vec3 eye{0, 0, 5};
  glm::vec3 target{0};
};

struct Settings {
  std::optional<glm::ivec2> size;
  bool fullscreen = false;
  std::string mode;  // keys to press at the start
  std::optional<View> view;
  unsigned seed = 1;
  std::optional<int> samples;
  bool vsync = true;
  std::string render;  // name of the picture to write, empty for a window
  std::optional<double> time;
  std::optional<long> frames;
  std::string shaderFolder;
  bool debug = false;
  bool info = false, keys = false, help = false, version = false;
};

class CommandLine {
 public:
  CommandLine();  // knows the options that all examples share

  using Take = std::function<void(const std::string&)>;
  // An option with a value. `take` throws UsageError if it does not like the value.
  void add(std::string name, std::string valueName, std::string help, Take take);
  void add(std::string name, std::string valueName, std::string help, int& value, int least, int most);

  // Throws UsageError. The arguments come without the name of the program.
  Settings parse(const std::vector<std::string>& arguments);

  std::string help(const std::string& program, const std::string& summary) const;

 private:
  struct Option {
    std::string name, valueName, help;
    Take take;
  };
  void flag(std::string name, std::string help, bool& value);

  std::vector<Option> options_;
  size_t shared_ = 0;  // so many of the options belong to all examples
  Settings settings_;
};

// Strict conversions: the whole text has to be a finite number inside the limits.
double parseNumber(const std::string& text, double least, double most);
long parseInteger(const std::string& text, long least, long most);

}  // namespace kit
