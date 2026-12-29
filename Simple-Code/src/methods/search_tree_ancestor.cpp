// Lowest common ancestor of two values in a binary search tree that arises by inserting
// a list value by value.
//
// Idea: go down from the root. As long as both values are smaller than the node, the
// answer is on the left; as long as both are larger, on the right. The first node between
// them (or equal to one of them) is the answer.
//
// The tree itself is not needed. The nodes of this way down can be read off the list: a
// node of the way is the first inserted value inside the limits that the nodes above it have
// set. So one pass is enough, also for a sorted list, whose tree would be one long chain.
//
// Time O(n), memory O(1).
#include "methods/lists.hpp"

#include <algorithm>

namespace algo {

std::int64_t commonAncestorInSearchTree(const List& inserted, std::int64_t a, std::int64_t b, const Steps& steps) {
    const std::int64_t smaller = std::min(a, b);
    const std::int64_t larger = std::max(a, b);
    std::optional<std::int64_t> low;  // the answer is larger than this
    std::optional<std::int64_t> high; // and smaller than this
    for (const std::int64_t node : inserted) {
        if ((low && node <= *low) || (high && node >= *high)) continue; // in another branch
        if (node < smaller) {
            low = node;
            if (steps) steps(std::to_string(node) + ": both are larger, go right");
        } else if (node > larger) {
            high = node;
            if (steps) steps(std::to_string(node) + ": both are smaller, go left");
        } else {
            if (steps) steps(std::to_string(node) + ": lies between them");
            return node;
        }
    }
    return smaller; // not reached if both values are in the list
}

} // namespace algo
