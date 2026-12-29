// A level: landscape, marble, start and flag, medal times and colours.
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "core/marble.hpp"
#include "core/shape.hpp"

namespace marble {

// What lies on the flat places of a landscape. The numbers are those of coverKind in picture_inputs.glsl.
enum class Ground { stone, sand, grass, snow };

struct Look {
    real sunHeight = 40;    // degrees above the horizon
    real sunHeading = 60;   // degrees, 0 = towards -z, 90 = towards +x
    vec3 sun{1.0, 0.93, 0.8};
    vec3 zenith{0.25, 0.45, 0.8};
    vec3 horizon{0.75, 0.85, 0.95};
    vec3 stoneA{0.75, 0.55, 0.4};
    vec3 stoneB{0.45, 0.5, 0.35};
    vec3 stoneC{0.85, 0.8, 0.7};
    real layers = 0.4;      // how clearly the stone shows layers, cracks and shine, 0 to 1
    real cracks = 0.5;
    real polish = 0.15;
    Ground ground = Ground::stone;
    vec3 groundColour{0.75, 0.6, 0.4};
    real clouds = 0.45;     // 0: clear sky, 1: closed
    vec3 glass{0.6, 0.85, 1.0};
    vec3 flag{1.0, 0.35, 0.1};
};

struct Level {
    std::string name;
    std::string kind;        // family of the landscape, one word
    Shape shape;
    bool planet = false;
    real radius = 0.1;
    vec3 start;              // centre of the marble
    real heading = 0;        // of the camera at the start, in degrees
    vec3 flag;               // foot of the pole
    real limit = -10;        // lowest height; on planets the largest distance from the centre
    std::array<int, 3> medals{0, 0, 0};  // steps for gold, silver, bronze
    Look look;
    std::string sum;         // check sum of everything that has an influence on a run

    Goal goal() const;
    std::uint16_t startHeading() const;
    vec3 startNorth() const;
    bool lost(const vec3& at) const;   // fell below the limit
};

// Reads a level text. Throws TextError with the line for unknown or repeated keys, missing values and numbers that are
// not finite or out of range.
Level readLevel(std::string_view text);
Level readLevelFile(const std::string& path);
std::string writeLevel(const Level& level);

// The levels of the game, numbered from 1.
const std::vector<Level>& allLevels();

// Mirrors that belong to a named symmetry: "cube", "sponge", "pyramid", "crystal", "wheel5" ...
// Returns false if the name is unknown.
bool setSymmetry(Shape& shape, std::string_view name);

}  // namespace marble
