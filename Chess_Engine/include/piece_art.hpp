#pragma once

#include "shapes.hpp"
#include "utils.hpp"

namespace Chess
{

// The pieces are drawn to be seen on these two
inline constexpr Rgb light_square { 233, 226, 208 };
inline constexpr Rgb dark_square  { 125, 148, 146 };

/*!
  Draw a piece on a transparent background.

  The pieces are outlines, not pictures: draw them again for another size instead of scaling the result.
  @param size: the side of the square in pixels, the result is empty if it isn't positive.
*/
Bitmap render_piece(PieceType type, PieceColor color, int size);

//! A white dot in the middle of a square, to mark it.
Bitmap render_dot(int size);

} // namespace Chess
