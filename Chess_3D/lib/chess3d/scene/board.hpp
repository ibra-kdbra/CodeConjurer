// The measures of the board. One square is 1 wide; the middle of the board is the origin, y points up, and White sits at positive z.
#pragma once

#include "chess3d/rules/bits.hpp"
#include "chess3d/scene/vec.hpp"

namespace scene {

constexpr double frameWidth = 0.55;                    // the border with the coordinates
constexpr double boardHalf = 4 + frameWidth;           // from the middle to the outer edge
constexpr double boardThickness = 0.35;                // below the squares
constexpr double tallestPiece = 1.75;                  // no piece is higher
constexpr double flightHeight = 1.1;                   // the arc of a moving piece
constexpr double boundingRadius = 6.6;                 // of a ball around the origin with board, pieces and flights inside

constexpr Vec3 centreOf(chess::Square s) { return {chess::fileOf(s) - 3.5, 0, 3.5 - chess::rankOf(s)}; }

/// The square at a place of the board surface, or noSquare.
inline chess::Square squareAt(double x, double z) {
    if (!(x >= -4 && x < 4 && z > -4 && z <= 4)) return chess::noSquare;
    return chess::makeSquare(static_cast<int>(std::floor(x + 4)), static_cast<int>(std::floor(4 - z)));
}

}  // namespace scene
