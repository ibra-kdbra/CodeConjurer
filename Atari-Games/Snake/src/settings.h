#pragma once

#include "rules.h"

#include <optional>
#include <string>

namespace snake {

enum class Speed { slow, normal, fast, rising };
enum class Size { small, normal, large };

/// What the settings page of the menu offers.
struct Settings {
    Speed speed = Speed::normal;
    Size size = Size::normal;
    bool open_edges = false;
    bool sound = true;
};

bool operator==(const Settings& a, const Settings& b);

std::string name_of(Speed speed);
std::string name_of(Size size);

/// The settings of a game, with the values from the command line that the menu does not know.
struct GameSettings {
    Settings chosen;
    std::optional<int> steps_per_second; ///< --speed
    std::optional<Field> field;          ///< --size; its edges do not matter

    Field playing_field() const;
    double speed(int length) const;
    /// For the leaderboard, for example "40x40 normal deadly".
    std::string description() const;
};

/// The text of the settings file, and back. Anything that is not exactly understood makes the file damaged.
std::string to_text(const Settings& settings);
std::optional<Settings> settings_from_text(const std::string& text);

} // namespace snake
