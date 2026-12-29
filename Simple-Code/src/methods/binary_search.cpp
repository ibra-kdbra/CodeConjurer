// Binary search in a sorted list.
//
// Idea: all elements before `low` are smaller than the value, all elements from `high` on
// are not smaller. Looking at the middle of the open part halves it each time. When it is
// empty, `low` is the first element that is not smaller: the first match, if there is one.
//
// Stopping at the first equal element would give any of several equal ones.
// The middle is low + (high - low) / 2, because low + high could overflow.
//
// Time O(log n), memory O(1).
#include "methods/lists.hpp"

namespace algo {

std::optional<std::size_t> binarySearch(const List& list, std::int64_t value, const Steps& steps) {
    std::size_t low = 0;
    std::size_t high = list.size();
    while (low < high) {
        const std::size_t middle = low + (high - low) / 2;
        const bool smaller = list[middle] < value;
        if (steps)
            steps("positions " + std::to_string(low) + " to " + std::to_string(high - 1) + ", middle " +
                  std::to_string(middle) + ": " + std::to_string(list[middle]) +
                  (smaller ? " is smaller, go right" : " is not smaller, go left"));
        if (smaller) low = middle + 1;
        else high = middle;
    }
    if (low < list.size() && list[low] == value) return low;
    return std::nullopt;
}

} // namespace algo
