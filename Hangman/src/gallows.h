// The drawing that grows with every error.
#pragma once

#include "canvas.h"

#include <vector>

namespace hangman {

struct PictureStroke {
    enum class Part { Gallows, Figure, Face };
    Part part = Part::Gallows;
    std::vector<Point> points; // in a field of kPictureWidth x kPictureHeight, y downwards
};

constexpr float kPictureWidth = 100;
constexpr float kPictureHeight = 120;

// The empty gallows for 0 errors, the complete figure for `maxErrors`, and a different picture for every number
// between them.
std::vector<PictureStroke> hangingPicture(int errors, int maxErrors);

// The picture for a win: the figure stands next to the gallows.
std::vector<PictureStroke> freePicture();

void drawPicture(Canvas& canvas, const Box& area, const std::vector<PictureStroke>& strokes);

} // namespace hangman
