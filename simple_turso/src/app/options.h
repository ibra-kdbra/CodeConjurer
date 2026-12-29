// The command line: what was asked for, checked completely before anything is done.
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "lanthorn/frame.h"

namespace lanthorn::app {

// Wrong use; the program ends with status 2.
class UsageError : public Error {
 public:
  using Error::Error;
};

struct Options {
  std::string command = "view";
  std::vector<std::string> files;  // the scene, or the arguments of check, info and convert
  std::optional<std::pair<int, int>> size;
  Shadows shadows = Shadows::normal;
  bool ssao = false;
  bool occlusion = true;
  int threads = 0;  // 0: one per processor
  std::optional<std::array<float, 5>> camera;
  std::optional<float> fov;
  double time = 0;
  int frames = 0;  // 0: not given
  float fps = 30;
  int count = -1;
  std::uint32_t seed = 1;
  std::string output;
  std::string stats;
  std::vector<std::string> data;
  bool fullscreen = false;
  bool vsync = true;
  int verbose = 1;  // 0 errors only, 2 more
  bool gl_check = false;
  bool core = false;
  int warmup = 30;
  bool help = false;
  bool version = false;
};

// Throws UsageError with a message that names the option.
Options parse_options(const std::vector<std::string>& arguments);
std::string help_text(const std::string& command);

}  // namespace lanthorn::app
