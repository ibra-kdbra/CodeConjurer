#include "options.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <iomanip>
#include <sstream>

namespace lanthorn::app {
namespace {

template <typename T>
T number(const std::string& option, const std::string& text, T low, T high) {
  T value{};
  const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
  if (error != std::errc() || end != text.data() + text.size() || !(value >= low && value <= high)) {
    std::ostringstream range;
    range << std::setprecision(10) << low << " to " << high;
    throw UsageError(option + ": '" + text + "' is not a number from " + range.str());
  }
  return value;
}

std::vector<std::string> split(const std::string& text, char at) {
  std::vector<std::string> parts{{}};
  for (const char c : text) {
    if (c == at) parts.emplace_back();
    else parts.back() += c;
  }
  return parts;
}

const char* const kCommands[] = {"view", "render", "bench", "check", "info", "convert", "help"};
bool is_command(const std::string& name) { return std::find(std::begin(kCommands), std::end(kCommands), name) != std::end(kCommands); }

}  // namespace

Options parse_options(const std::vector<std::string>& arguments) {
  Options o;
  std::size_t i = 0;
  if (!arguments.empty() && !arguments[0].empty() && arguments[0][0] != '-') {
    if (!is_command(arguments[0])) throw UsageError("there is no command '" + arguments[0] + "'; try 'lanthorn help'");
    o.command = arguments[0];
    i = 1;
  }
  for (; i < arguments.size(); ++i) {
    const std::string& a = arguments[i];
    if (a.size() < 2 || a[0] != '-') {
      o.files.push_back(a);
      continue;
    }
    const auto value = [&]() -> const std::string& {
      if (i + 1 >= arguments.size()) throw UsageError(a + ": a value is missing");
      return arguments[++i];
    };
    if (a == "--help" || a == "-h") {
      o.help = true;
    } else if (a == "--version") {
      o.version = true;
    } else if (a == "--size") {
      const std::vector<std::string> parts = split(value(), 'x');
      if (parts.size() != 2) throw UsageError("--size: the form is WIDTHxHEIGHT");
      o.size = {number("--size", parts[0], 16, 16384), number("--size", parts[1], 16, 16384)};
    } else if (a == "--shadows") {
      const std::string& v = value();
      if (v == "off") o.shadows = Shadows::off;
      else if (v == "normal") o.shadows = Shadows::normal;
      else if (v == "soft") o.shadows = Shadows::soft;
      else throw UsageError("--shadows: off, normal or soft, not '" + v + "'");
    } else if (a == "--ssao") {
      o.ssao = true;
    } else if (a == "--no-occlusion") {
      o.occlusion = false;
    } else if (a == "--threads") {
      const std::string& v = value();
      o.threads = v == "auto" ? 0 : number("--threads", v, 1, 64);
    } else if (a == "--camera") {
      const std::vector<std::string> parts = split(value(), ',');
      if (parts.size() != 5) throw UsageError("--camera: the form is X,Y,Z,YAW,PITCH");
      std::array<float, 5> c{};
      for (std::size_t k = 0; k < 5; ++k) c[k] = number("--camera", parts[k], -1e7F, 1e7F);
      o.camera = c;
    } else if (a == "--fov") {
      o.fov = number("--fov", value(), 1.0F, 170.0F);
    } else if (a == "--time") {
      o.time = number("--time", value(), -1e9, 1e9);
    } else if (a == "--frames") {
      o.frames = number("--frames", value(), 1, 100000);
    } else if (a == "--warmup") {
      o.warmup = number("--warmup", value(), 0, 100000);
    } else if (a == "--fps") {
      o.fps = number("--fps", value(), 0.001F, 100000.0F);
    } else if (a == "--count") {
      o.count = number("--count", value(), 0, 1000000);
    } else if (a == "--seed") {
      o.seed = number<std::uint32_t>("--seed", value(), 0, 0xFFFFFFFFU);
    } else if (a == "-o") {
      o.output = value();
      if (o.output.empty()) throw UsageError("-o: the name is empty");
    } else if (a == "--stats") {
      o.stats = value();
    } else if (a == "--data") {
      o.data.push_back(value());
    } else if (a == "--fullscreen") {
      o.fullscreen = true;
    } else if (a == "--no-vsync") {
      o.vsync = false;
    } else if (a == "--gl-check") {
      o.gl_check = true;
    } else if (a == "--core") {
      o.core = true;
    } else if (a == "-v") {
      o.verbose = 2;
    } else if (a == "-q") {
      o.verbose = 0;
    } else {
      throw UsageError("unknown option " + a);
    }
  }
  if (o.help || o.version) return o;
  const std::size_t files = o.files.size();
  const std::string& c = o.command;
  if ((c == "view" || c == "render" || c == "bench" || c == "help") && files > 1) throw UsageError("surplus argument '" + o.files[1] + "'");
  if ((c == "check" || c == "info") && files == 0) throw UsageError(c + ": a file is missing");
  if (c == "info" && files > 1) throw UsageError("surplus argument '" + o.files[1] + "'");
  if (c == "convert" && files != 2) throw UsageError("convert: the two arguments IN and OUT are expected");
  if (c == "render" && o.output.empty()) throw UsageError("render: the option -o FILE.png is missing");
  if (c != "render" && !o.output.empty()) throw UsageError("-o belongs to 'render' only");
  if (c != "bench" && o.core) throw UsageError("--core belongs to 'bench' only");
  if (c == "help" && files == 1 && !is_command(o.files[0])) throw UsageError("there is no command '" + o.files[0] + "'");
  return o;
}

std::string help_text(const std::string& command) {
  const std::string scene =
      "SCENE is rooms, boxes, crowd or the path of a scene file; the default is rooms.\n"
      "  --size WxH               16x16 to 16384x16384, default 1280x720\n"
      "  --shadows off|normal|soft\n"
      "  --ssao                   ambient occlusion on\n"
      "  --no-occlusion           occlusion culling off\n"
      "  --threads N|auto         1 to 64, default: one per processor\n"
      "  --camera X,Y,Z,YAW,PITCH\n"
      "  --fov DEG                1 to 170\n"
      "  --time S                 time of the animations\n"
      "  --count N                plants, boxes or figures of a built-in scene, 0 to 1000000\n"
      "  --seed N                 places in built-in scenes, default 1\n"
      "  --data DIR               another folder for files of scenes; may be repeated\n"
      "  --stats FILE|-           one CSV row per frame\n"
      "  --gl-check               stop at the first OpenGL error\n"
      "  -v, -q                   more messages, errors only\n";
  if (command == "view") {
    return "lanthorn view [SCENE] [options]\nOpens a window. --frames N ends after N frames; --fullscreen; --no-vsync.\n"
           "Keys: WASD walk, Shift faster, E/Q or PageUp/PageDown up and down, +/- speed, mouse look, Tab releases the mouse,\n"
           "F1 F2 F3 scenes, Space stops the movement, 1 shadows, 2 ambient occlusion, 3 occlusion culling, 4 boxes,\n"
           "5 shadow maps, H help and figures, P save a picture, R start view, F full screen, V vertical sync, Escape ends.\n" + scene;
  }
  if (command == "render") return "lanthorn render [SCENE] -o FILE.png [--frames N] [--fps N] [options]\nDraws without a window. With N > 1 the files are FILE-0001.png and so on.\n" + scene;
  if (command == "bench") return "lanthorn bench [SCENE] [--warmup N] [--frames N] [--core] [options]\nMeasures a fixed flight; --core measures without OpenGL.\n" + scene;
  if (command == "check") return "lanthorn check FILE...\nReads scenes, models, animations and pictures completely and reports the first fault of each.\n";
  if (command == "info") return "lanthorn info FILE\nSays what a scene, model, animation or picture file contains.\n";
  if (command == "convert") return "lanthorn convert IN OUT\nScene to .scene.json or .bin, model to .obj, picture to .png.\n";
  return "lanthorn view [SCENE]            opens a window\n"
         "lanthorn render [SCENE] -o FILE  draws pictures without a window\n"
         "lanthorn bench [SCENE]           measures\n"
         "lanthorn check FILE...           checks files\n"
         "lanthorn info FILE               describes a file\n"
         "lanthorn convert IN OUT          converts a file\n"
         "lanthorn help [COMMAND]          help; also --help, --version\n"
         "Status: 0 success, 1 no display or OpenGL, 2 wrong use, 3 a file is missing, damaged or cannot be written.\n";
}

}  // namespace lanthorn::app
