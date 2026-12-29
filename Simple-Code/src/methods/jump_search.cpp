// Jump search in a sorted list.
//
// Idea: jump forward in blocks of sqrt(n) elements until the last element of a block is
// not smaller than the value. If the value is in the list, its first place is in this
// block, and it is found there element by element.
//
// With blocks of the size b there are at most n/b jumps and b single steps; the sum is
// smallest for b = sqrt(n). Binary search needs fewer comparisons, but this method only
// goes back once, which matters if going back is expensive (a tape, a linked list).
//
// Time O(sqrt(n)), memory O(1).
#include "methods/lists.hpp"

#include <algorithm>

namespace algo {

std::optional<std::size_t> jumpSearch(const List& list, std::int64_t value, const Steps& steps) {
    std::size_t block = 1;
    while (block * block < list.size()) ++block;

    std::size_t begin = 0;
    while (begin < list.size()) {
        const std::size_t end = std::min(begin + block, list.size());
        const bool smaller = list[end - 1] < value;
        if (steps)
            steps("block " + std::to_string(begin) + " to " + std::to_string(end - 1) + " ends with " +
                  std::to_string(list[end - 1]) + (smaller ? ": jump" : ": look inside"));
        if (!smaller) break;
        begin = end;
    }
    for (std::size_t i = begin; i < std::min(begin + block, list.size()); ++i) {
        if (steps) steps("position " + std::to_string(i) + ": " + std::to_string(list[i]));
        if (list[i] == value) return i;
        if (list[i] > value) break;
    }
    return std::nullopt;
}

} // namespace algo
