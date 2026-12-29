// Linear search: compare the value with each element from the front.
//
// It needs no order in the list, and it is the only method here that does not.
// findAll() does not stop at the first match. Written with recursion it would be
// "the matches of the rest, behind a match at the front"; the loop needs no depth.
//
// Time O(n), memory O(1) besides the result.
#include "methods/lists.hpp"

namespace algo {
namespace {

void report(const Steps& steps, std::size_t position, std::int64_t found, bool equal) {
    if (steps) steps("position " + std::to_string(position) + ": " + std::to_string(found) + (equal ? " = found" : ""));
}

} // namespace

std::optional<std::size_t> linearSearch(const List& list, std::int64_t value, const Steps& steps) {
    for (std::size_t i = 0; i < list.size(); ++i) {
        report(steps, i, list[i], list[i] == value);
        if (list[i] == value) return i;
    }
    return std::nullopt;
}

std::vector<std::size_t> findAll(const List& list, std::int64_t value, const Steps& steps) {
    std::vector<std::size_t> positions;
    for (std::size_t i = 0; i < list.size(); ++i) {
        report(steps, i, list[i], list[i] == value);
        if (list[i] == value) positions.push_back(i);
    }
    return positions;
}

} // namespace algo
