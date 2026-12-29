// Draws the world and what the user is doing with it.
#pragma once

#include <string>

#include "commander.hpp"
#include "look.hpp"

namespace muster {

struct PictureSettings {
    double pixelsPerPoint = 1;  // more than 1 on screens with a high resolution
    double now = 0;             // the time that is given to the commander
    std::string status;         // a line in the upper left corner, may be empty
};
void paint(SDL_Renderer* renderer, const Commander& commander, const Looks& looks, const PictureSettings& settings);

// Writes the present picture without any window, drawn by the software renderer of SDL. Throws std::runtime_error if this
// is not possible, FileError if the file is the reason; then an old file of this name is as it was.
void writePicture(const std::string& path, const Commander& commander, const Looks& looks, double now);

}  // namespace muster
