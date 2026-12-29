// Everything that has to be drawn for a state of the game, as plain data. The window only has to put it on the screen.
#pragma once

#include <array>
#include <optional>
#include <vector>

#include "chess3d/play/session.hpp"
#include "chess3d/scene/camera.hpp"
#include "chess3d/scene/layout.hpp"

namespace play {

using ColorValue = std::array<float, 4>;  // red, green, blue, cover

/// A flat rectangle with round corners, anywhere in space. Lines, discs, rings, letters and buttons are all made of it.
struct Shape {
    std::array<float, 3> centre;
    std::array<float, 3> along;   // direction of the length
    std::array<float, 3> across;  // direction of the width
    float halfLength;
    float halfWidth;
    float radius;  // of the corners
    float border;  // 0: filled, above 0: only a line of this width, below 0: fades out from the middle to the edge
    ColorValue color;
};

struct PieceDrawing {
    chess::Piece piece;
    scene::Vec3 place;                  // of the foot
    std::optional<ColorValue> outline;
};

struct Picture {
    std::vector<PieceDrawing> pieces;
    std::vector<Shape> marks;  // on the board, in space
    std::vector<Shape> flat;   // texts and buttons, in pixels from the upper left corner
};

/// Where the pointer is and what it is over.
struct Pointer {
    double x = -1;
    double y = -1;
    chess::Square square = chess::noSquare;
    std::optional<scene::Vec3> surface;  // the place on the board plane, for a piece that is dragged
    bool draggedFar = false;             // the pointer has left the place where the button was pressed
};

/// The box in the middle of the window, if a question is open.
std::optional<scene::BoxLayout> boxFor(const Session& session, const scene::Layout& layout, double width, double height);

Picture compose(const Session& session, const scene::Layout& layout, const scene::View& view, double width, double height,
                const Pointer& pointer, bool softShadows);

}  // namespace play
