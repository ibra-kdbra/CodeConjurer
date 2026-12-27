// Where the field is inside a window of any size, and how to get from one to the other.
#pragma once

#include "scene.h"

namespace pong {

struct PixelBox {
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;

    bool operator==(const PixelBox& other) const {
        return x == other.x && y == other.y && width == other.width && height == other.height;
    }
};

// The largest box with the proportion 4 : 3, in the middle of the window.
PixelBox fitField(int windowWidth, int windowHeight);

// Shapes that touch each other in the field also touch each other on the screen. What is outside of the field is cut
// off, and a shape that is completely outside has the width or the height 0. Every other shape has at least one pixel.
PixelBox toPixels(const PixelBox& field, const Shape& shape);

// The height in the field that belongs to a row of the window. Rows above and below the field give its edges.
double toFieldHeight(const PixelBox& field, double row);

} // namespace pong
