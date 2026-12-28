// Draws the state of the program.
#pragma once

#include "term/canvas.hpp"
#include "ui/app.hpp"

namespace ui {

// How many entries the columns show at once in a terminal with so many lines.
std::size_t list_height(int rows);

// The lines of a page, broken so that they fit into the columns.
std::vector<std::string> wrapped(const std::vector<std::string>& lines, int columns);

term::Canvas draw(const State& state, int rows, int columns);

}  // namespace ui
