// Which square does the pointer mean?
#pragma once

#include <array>

#include "chess3d/rules/position.hpp"
#include "chess3d/scene/camera.hpp"
#include "chess3d/scene/shapes.hpp"

namespace scene {

/// Finds squares with a ray from the eye through the pointer. Only calculation: neither the graphics card nor the picture is asked.
class Picker {
public:
    /// `detail` is how finely the pieces are drawn: then the outlines on the screen and for the pointer are the same.
    explicit Picker(Detail detail = Detail::Normal);

    /// The square of the piece in front, or else the square of the board surface behind the pointer. noSquare outside the board and outside
    /// the area of the view. `absent` is a square whose piece is not drawn there at the moment, because it is being moved.
    chess::Square squareAt(const View& view, double px, double py, const chess::Position& position,
                           chess::Square absent = chess::noSquare) const;
    /// The square of the board surface only, also below pieces.
    static chess::Square surfaceAt(const View& view, double px, double py);

private:
    std::array<Mesh, 6> shapes_;
};

}  // namespace scene
