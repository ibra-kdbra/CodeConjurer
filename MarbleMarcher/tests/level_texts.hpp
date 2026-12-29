// Levels for tests that do not depend on the levels of the game.
#pragma once

#include "core/level.hpp"

namespace marble::testing_levels {

// A round table with a ball in its middle. The marble starts 20 radii in front of the flag; there is nothing between
// them. `heading` 0 looks at the flag.
inline const char* const plainText = R"(name = Plain
kind = test
symmetry = cube
rounds = 0
scale = 2
turn = 0 0 0
shift = 0 0 0
leaf = 0 0 0
rounding = 0.2
core = table 0 3
gravity = down
radius = 0.05
start = 1 0.05 1
heading = 0
flag = 1 0 0
limit = -1
medals = 120 180 300
)";

inline Level plain() { return readLevel(plainText); }

// The same, but the ball in the middle goes up and down by half its size within two seconds.
inline Level moving() {
    std::string text = plainText;
    const auto put = [&](const std::string& from, const std::string& to) { text.replace(text.find(from), from.size(), to); };
    put("rounds = 0", "rounds = 1");
    put("scale = 2", "scale = 1.5");
    text += "swing_turn = 0 0 0\nswing_shift = 0 0.15 0\nswing_period = 2\n";
    return readLevel(text);
}

}  // namespace marble::testing_levels
