// Maps: a world in a text file.
//
//     world 1000 1000             # first, if it is there at all; otherwise the world has the given size
//     wall 480 0 40 600           # upper left corner, width, height
//     unit 200 500 size 30 speed 120 colour 3060ff kind 1
//
// Everything after the two coordinates of a unit may be left out.
#pragma once

#include <istream>
#include <optional>
#include <string>

#include "muster/text.hpp"
#include "muster/world.hpp"

namespace muster {

struct WorldSize {
    double width = 1000;
    double height = 1000;
};

// Throw FileError with the name and the line of what is wrong.
World readMap(std::istream& in, const std::string& name, WorldSize usual = {});
World readMapFile(const std::string& path, WorldSize usual = {});

// Units on their way are written at the place where they are going to rest, so that the map can always be read again.
std::string writeMap(const World& world);
// Writes a new file beside the old one and puts it in the place of the old one when it is complete. Returns what went
// wrong, or nothing.
std::optional<std::string> saveFile(const std::string& path, const std::string& contents);
// The same with a map of the world.
std::optional<std::string> saveMap(const World& world, const std::string& path);

// The part of a `unit` line after the word itself. Throws std::invalid_argument.
struct UnitLine {
    Point centre;
    UnitSpec spec;
};
UnitLine readUnitWords(const std::vector<std::string>& words);
// The part of a `wall` line after the word itself. Throws std::invalid_argument.
Rect readWallWords(const std::vector<std::string>& words);

}  // namespace muster
