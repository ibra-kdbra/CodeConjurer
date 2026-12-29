#include "kit/commandline.h"

#include <charconv>
#include <cmath>
#include <sstream>

#include "kit/error.h"

namespace kit {
namespace {

std::string tidy(double value) {
  std::ostringstream out;
  out.precision(12);
  out << value;
  return out.str();
}

template <typename T>
T parseAs(const std::string& text, T least, T most) {
  T value{};
  const char* end = text.data() + text.size();
  const auto result = std::from_chars(text.data(), end, value);
  // The comparison is written so that it also refuses "nan".
  if (text.empty() || result.ec != std::errc{} || result.ptr != end || !(value >= least && value <= most))
    throw UsageError("'" + text + "' is not a number from " + tidy(double(least)) + " to " + tidy(double(most)));
  return value;
}

glm::ivec2 parseSize(const std::string& text) {
  const size_t cross = text.find('x');
  if (cross == std::string::npos) throw UsageError("'" + text + "' is not a size such as 1280x720");
  return {int(parseInteger(text.substr(0, cross), 16, 8192)), int(parseInteger(text.substr(cross + 1), 16, 8192))};
}

View parseView(const std::string& text) {
  std::vector<float> numbers;
  std::istringstream in(text + ",");
  for (std::string part; std::getline(in, part, ',');) numbers.push_back(float(parseNumber(part, -1e6, 1e6)));
  if (numbers.size() != 6) throw UsageError("'" + text + "' is not of the form X,Y,Z,TX,TY,TZ");
  const View view{{numbers[0], numbers[1], numbers[2]}, {numbers[3], numbers[4], numbers[5]}};
  if (glm::distance(view.eye, view.target) < 1e-3f) throw UsageError("the camera stands on the point it looks at");
  return view;
}

}  // namespace

double parseNumber(const std::string& text, double least, double most) { return parseAs<double>(text, least, most); }
long parseInteger(const std::string& text, long least, long most) { return parseAs<long>(text, least, most); }

CommandLine::CommandLine() {
  add("--size", "WxH", "size of the window or picture, 16x16 to 8192x8192 (default 1280x720)",
      [this](const std::string& text) { settings_.size = parseSize(text); });
  flag("--fullscreen", "use the whole screen", settings_.fullscreen);
  add("--mode", "KEYS", "press these keys at the start, for example \"C M\"; the space bar is written Space",
      [this](const std::string& text) { settings_.mode += (settings_.mode.empty() ? "" : " ") + text; });
  add("--camera", "X,Y,Z,TX,TY,TZ", "place of the camera and the point it looks at",
      [this](const std::string& text) { settings_.view = parseView(text); });
  add("--seed", "N", "start of all random numbers (default 1)",
      [this](const std::string& text) { settings_.seed = unsigned(parseInteger(text, 0, 4294967295L)); });
  add("--samples", "N", "samples per pixel: 0, 2, 4 or 8 (default 4)", [this](const std::string& text) {
    if (text != "0" && text != "2" && text != "4" && text != "8")
      throw UsageError("'" + text + "' is not one of 0, 2, 4, 8");
    settings_.samples = text[0] - '0';
  });
  flag("--no-vsync", "draw as many pictures as possible", settings_.vsync);
  add("--render", "FILE", "write one picture and end; needs no display; PNG, or PPM for *.ppm and -",
      [this](const std::string& text) {
        if (text.empty()) throw UsageError("the name of the picture is empty");
        settings_.render = text;
      });
  add("--time", "SECONDS", "start at this moment, 0 to 3600",
      [this](const std::string& text) { settings_.time = parseNumber(text, 0, 3600); });
  add("--frames", "N", "end after N pictures and print the mean time per picture",
      [this](const std::string& text) { settings_.frames = parseInteger(text, 1, 1000000000); });
  add("--shaders", "FOLDER", "take the shaders from this folder; F5 loads them again",
      [this](const std::string& text) {
        if (text.empty()) throw UsageError("the name of the folder is empty");
        settings_.shaderFolder = text;
      });
  flag("--debug", "print the messages of the driver; status 1 if there is a serious one", settings_.debug);
  flag("--info", "print the version and the name of the OpenGL driver", settings_.info);
  flag("--keys", "print the list of the keys", settings_.keys);
  flag("--help", "print this text", settings_.help);
  flag("--version", "print the version", settings_.version);
  shared_ = options_.size();
}

void CommandLine::add(std::string name, std::string valueName, std::string help, Take take) {
  options_.push_back({std::move(name), std::move(valueName), std::move(help), std::move(take)});
}

void CommandLine::add(std::string name, std::string valueName, std::string help, int& value, int least, int most) {
  help += ", " + std::to_string(least) + " to " + std::to_string(most) + " (default " + std::to_string(value) + ")";
  add(std::move(name), std::move(valueName), std::move(help),
      [&value, least, most](const std::string& text) { value = int(parseInteger(text, least, most)); });
}

void CommandLine::flag(std::string name, std::string help, bool& value) {
  // A flag turns its default around; --no-vsync is the only one that starts as true.
  add(std::move(name), "", std::move(help), [&value, was = value](const std::string&) { value = !was; });
}

Settings CommandLine::parse(const std::vector<std::string>& arguments) {
  for (size_t i = 0; i < arguments.size(); ++i) {
    std::string name = arguments[i];
    std::optional<std::string> value;
    if (const size_t equals = name.find('='); name.rfind("--", 0) == 0 && equals != std::string::npos) {
      value = name.substr(equals + 1);
      name.resize(equals);
    }
    const Option* found = nullptr;
    for (const Option& option : options_)
      if (option.name == name) found = &option;
    if (!found) throw UsageError("unknown argument '" + arguments[i] + "'; --help lists the options");
    if (found->valueName.empty()) {
      if (value) throw UsageError(name + " takes no value");
    } else if (!value) {
      if (i + 1 == arguments.size()) throw UsageError(name + " needs a value: " + name + " " + found->valueName);
      value = arguments[++i];
    }
    try {
      found->take(value.value_or(""));
    } catch (const UsageError& error) {
      throw UsageError(name + ": " + error.what());
    }
  }
  if (!settings_.render.empty() && settings_.frames) throw UsageError("--render and --frames exclude each other");
  if (!settings_.render.empty() && settings_.fullscreen)
    throw UsageError("--render and --fullscreen exclude each other");
  return settings_;
}

std::string CommandLine::help(const std::string& program, const std::string& summary) const {
  std::ostringstream out;
  out << program << ": " << summary << "\n\nUsage: " << program << " [options]\n";
  auto list = [&](size_t from, size_t to) {
    for (size_t i = from; i < to; ++i) {
      std::string left = "  " + options_[i].name + (options_[i].valueName.empty() ? "" : " ") + options_[i].valueName;
      left.resize(std::max<size_t>(left.size() + 2, 28), ' ');
      out << left << options_[i].help << "\n";
    }
  };
  if (options_.size() > shared_) {
    out << "\nOnly " << program << ":\n";
    list(shared_, options_.size());
  }
  out << "\nAll examples:\n";
  list(0, shared_);
  return out.str();
}

}  // namespace kit
