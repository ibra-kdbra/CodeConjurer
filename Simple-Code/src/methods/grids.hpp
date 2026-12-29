// Problems on grids. Rows and columns begin with 0.
#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#include "core/steps.hpp"

namespace algo {

struct Place {
    std::size_t row = 0;
    std::size_t column = 0;
    friend bool operator==(const Place& a, const Place& b) { return a.row == b.row && a.column == b.column; }
};

struct Board {
    std::size_t rows = 0;
    std::size_t columns = 0;
    std::vector<char> cells; // row by row; what a value means depends on the problem
    std::size_t index(Place place) const { return place.row * columns + place.column; }
};

// Minutes until all fresh oranges (1) have been infected by the rotten ones (2); 0 is an
// empty place. Nothing if some orange stays fresh.
std::optional<std::size_t> minutesToRot(Board oranges, const Steps& steps = {});

struct GridWay {
    std::vector<Place> way;   // from start to goal, both included; empty if there is none
    std::vector<char> looked; // for each cell: 1 if the search has looked at it
};
// Shortest way over free cells (0) to the four neighbours of a cell.
GridWay shortestWay(const Board& board, Place start, Place goal, const Steps& steps = {});

} // namespace algo
