// Rotting oranges: how long does it take until all are rotten?
//
// Idea: this is a breadth first search that begins at all rotten oranges at once. The oranges
// that rot in minute t are the neighbours of those that rotted in minute t - 1. One minute
// is one layer of the search. A fresh orange that is never reached means "no solution".
//
// Time O(rows * columns), memory O(rows * columns).
#include "methods/grids.hpp"

namespace algo {

std::optional<std::size_t> minutesToRot(Board oranges, const Steps& steps) {
    std::size_t fresh = 0;
    std::vector<Place> layer;
    for (std::size_t r = 0; r < oranges.rows; ++r)
        for (std::size_t c = 0; c < oranges.columns; ++c) {
            const char orange = oranges.cells[oranges.index({r, c})];
            if (orange == 1) ++fresh;
            if (orange == 2) layer.push_back({r, c});
        }

    std::size_t minutes = 0;
    while (fresh > 0 && !layer.empty()) {
        std::vector<Place> next;
        const auto infect = [&](Place place) {
            char& orange = oranges.cells[oranges.index(place)];
            if (orange != 1) return;
            orange = 2;
            --fresh;
            next.push_back(place);
        };
        for (const Place p : layer) {
            if (p.row > 0) infect({p.row - 1, p.column});
            if (p.row + 1 < oranges.rows) infect({p.row + 1, p.column});
            if (p.column > 0) infect({p.row, p.column - 1});
            if (p.column + 1 < oranges.columns) infect({p.row, p.column + 1});
        }
        layer.swap(next);
        if (layer.empty()) break;
        ++minutes;
        if (steps) {
            steps("minute " + std::to_string(minutes) + ", still fresh: " + std::to_string(fresh));
            for (std::size_t r = 0; r < oranges.rows; ++r) {
                std::string line = " ";
                for (std::size_t c = 0; c < oranges.columns; ++c)
                    line += std::string(" ") + static_cast<char>('0' + oranges.cells[oranges.index({r, c})]);
                steps(line);
            }
        }
    }
    if (fresh > 0) return std::nullopt;
    return minutes;
}

} // namespace algo
