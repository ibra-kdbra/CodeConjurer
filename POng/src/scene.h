// The picture of the game as a list of rectangles, in units of the field. Nothing here depends on a window.
#pragma once

#include "game.h"

#include <string>
#include <vector>

namespace pong {

enum class Shade { Black, Grey, White };

struct Shape {
    double x = 0; // upper left corner
    double y = 0;
    double width = 0;
    double height = 0;
    Shade shade = Shade::White;
};

struct Label {
    std::string text;
    double x = 0; // upper left corner
    double y = 0;
    double size = 1; // side of one square of the letters
    Shade shade = Shade::White;

    double width() const;
    double height() const;
};

struct Scene {
    std::vector<Shape> shapes; // in the order of painting, on black ground; the texts are among them
    std::vector<Label> labels; // the texts again, for whoever wants to know what the picture says
};

Scene compose(const Game& game);

} // namespace pong
