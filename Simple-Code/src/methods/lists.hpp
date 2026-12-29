// Problems on lists of numbers. Positions begin with 0.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "core/steps.hpp"
#include "core/wide.hpp"

namespace algo {

using List = std::vector<std::int64_t>;

// Positions of a way from the first to the last element with the fewest jumps, if
// jumps[i] is the longest jump from position i. Nothing if there is no way.
std::optional<std::vector<std::size_t>> fewestJumps(const List& jumps, const Steps& steps = {});

struct Part {
    Wide sum;
    std::size_t first = 0;
    std::size_t last = 0;
};
// The contiguous part with the largest sum. The list must not be empty.
Part largestPart(const List& list, const Steps& steps = {});

// Maximum of each group of `width` neighbours; 1 <= width <= list.size().
List windowMaxima(const List& list, std::size_t width, const Steps& steps = {});

// Number of pairs i < j with list[i] > list[j]. The list is sorted afterwards.
std::uint64_t countInversions(List& list, const Steps& steps = {});

// Lowest total cost of joining all ropes, if joining two costs the sum of their lengths.
Wide joinRopes(const List& lengths, const Steps& steps = {});

// Rounds until all machines have the same number of items; nothing if that is impossible.
std::optional<Wide> roundsToBalance(const List& items, const Steps& steps = {});

struct Stop {
    std::int64_t position;
    std::int64_t amount;
};
// Positions of the fewest fuel stops, ascending. Nothing if the destination is out of reach.
std::optional<std::vector<std::int64_t>> fewestStops(std::int64_t distance, std::int64_t fuel, std::vector<Stop> stops,
                                                     const Steps& steps = {});

// Value of the lowest common ancestor of a and b in the search tree that arises when the
// values are inserted in the given order. Both must be in the list.
std::int64_t commonAncestorInSearchTree(const List& inserted, std::int64_t a, std::int64_t b,
                                        const Steps& steps = {});

// -- Knapsack ---------------------------------------------------------------------------

struct Item {
    std::int64_t weight;
    std::int64_t value;
};
struct Packing {
    Wide value;
    std::vector<std::size_t> items; // ascending
};
enum class PackingMethod { TakeAll, Table, Search, None };
struct PackingPlan {
    PackingMethod method = PackingMethod::None;
    double cost = 0; // number of basic steps, at most
};
PackingPlan planPacking(const std::vector<Item>& items, std::int64_t capacity, std::uint64_t memory);
Packing packItems(const std::vector<Item>& items, std::int64_t capacity, std::uint64_t memory,
                  const Steps& steps = {});

// -- Searching --------------------------------------------------------------------------

// All positions of value.
std::vector<std::size_t> findAll(const List& list, std::int64_t value, const Steps& steps = {});

// The first position of value. binarySearch() and jumpSearch() need a sorted list.
std::optional<std::size_t> linearSearch(const List& list, std::int64_t value, const Steps& steps = {});
std::optional<std::size_t> binarySearch(const List& list, std::int64_t value, const Steps& steps = {});
std::optional<std::size_t> jumpSearch(const List& list, std::int64_t value, const Steps& steps = {});

struct Matrix {
    std::size_t rows = 0;
    std::size_t columns = 0;
    List cells; // row by row
    std::int64_t at(std::size_t row, std::size_t column) const { return cells[row * columns + column]; }
};
struct Cell {
    std::size_t row;
    std::size_t column;
};
// The first cell that is smaller than its left or upper neighbour.
std::optional<Cell> firstUnsortedCell(const Matrix& matrix);
// A cell with the value; rows and columns must be ascending.
std::optional<Cell> searchMatrix(const Matrix& matrix, std::int64_t value, const Steps& steps = {});

} // namespace algo
