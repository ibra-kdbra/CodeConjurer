// Letters as strokes on a grid of 5 x 7 points: x from 0 to 4, y from 0 (top) to 6 (base line).
#pragma once

#include <functional>

#include "muster/geometry.hpp"

namespace muster::strokes {

inline constexpr double advance = 6;
inline constexpr double lineHeight = 10;

// Calls draw(from, to) for each stroke of the letter. An unknown character is an empty box.
void visit(char letter, const std::function<void(Point from, Point to)>& draw);
bool isKnown(char letter);

}  // namespace muster::strokes
