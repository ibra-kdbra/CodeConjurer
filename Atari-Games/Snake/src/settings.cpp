#include "settings.h"

#include <algorithm>
#include <array>
#include <sstream>

namespace snake {

namespace {

constexpr const char* heading = "snake settings 1";
constexpr std::array<const char*, 4> speed_names = {"slow", "normal", "fast", "rising"};
constexpr std::array<const char*, 3> size_names = {"small", "normal", "large"};

template <typename Value, std::size_t count>
bool find_name(const std::array<const char*, count>& names, const std::string& name, Value& value)
{
    for (std::size_t i = 0; i < count; ++i) {
        if (name == names[i]) {
            value = static_cast<Value>(i);
            return true;
        }
    }
    return false;
}

bool find_switch(const std::string& name, const char* on, const char* off, bool& value)
{
    value = name == on;
    return value || name == off;
}

} // namespace

bool operator==(const Settings& a, const Settings& b)
{
    return a.speed == b.speed && a.size == b.size && a.open_edges == b.open_edges && a.sound == b.sound;
}

std::string name_of(Speed speed)
{
    return speed_names[static_cast<std::size_t>(speed)];
}

std::string name_of(Size size)
{
    return size_names[static_cast<std::size_t>(size)];
}

Field GameSettings::playing_field() const
{
    Field result;
    if (field) {
        result = *field;
    } else {
        constexpr std::array<int, 3> cells = {20, 40, 60};
        result.width = result.height = cells[static_cast<std::size_t>(chosen.size)];
    }
    result.open_edges = chosen.open_edges;
    return result;
}

double GameSettings::speed(int length) const
{
    if (steps_per_second)
        return *steps_per_second;
    switch (chosen.speed) {
    case Speed::slow:
        return 6;
    case Speed::normal:
        return 10;
    case Speed::fast:
        return 16;
    case Speed::rising:
        return std::min(24.0, 6.0 + 0.25 * std::max(0, length - Course::first_length));
    }
    return 10;
}

std::string GameSettings::description() const
{
    const Field playing = playing_field();
    return std::to_string(playing.width) + "x" + std::to_string(playing.height) + " "
           + (steps_per_second ? std::to_string(*steps_per_second) + "/s" : name_of(chosen.speed)) + " "
           + (chosen.open_edges ? "open" : "deadly");
}

std::string to_text(const Settings& settings)
{
    return std::string(heading) + "\nspeed=" + name_of(settings.speed) + "\nsize=" + name_of(settings.size)
           + "\nedges=" + (settings.open_edges ? "open" : "deadly") + "\nsound=" + (settings.sound ? "on" : "off")
           + "\n";
}

std::optional<Settings> settings_from_text(const std::string& text)
{
    std::istringstream lines(text);
    std::string line;
    if (!std::getline(lines, line) || line != heading)
        return std::nullopt;
    Settings settings;
    while (std::getline(lines, line)) {
        const std::size_t sign = line.find('=');
        if (sign == std::string::npos)
            return std::nullopt;
        const std::string key = line.substr(0, sign), value = line.substr(sign + 1);
        const bool good = key == "speed"   ? find_name(speed_names, value, settings.speed)
                          : key == "size"  ? find_name(size_names, value, settings.size)
                          : key == "edges" ? find_switch(value, "open", "deadly", settings.open_edges)
                          : key == "sound" ? find_switch(value, "on", "off", settings.sound)
                                           : false;
        if (!good)
            return std::nullopt;
    }
    return settings;
}

} // namespace snake
