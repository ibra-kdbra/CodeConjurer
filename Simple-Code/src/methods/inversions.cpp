// Number of inversions: pairs that stand in the wrong order.
//
// Idea: sort the list by merging and count on the way. When two sorted halves are
// merged and a value of the right half is taken before the rest of the left half,
// it stood behind all these values although it is smaller. So each such step adds the
// number of values that are left in the left half. Equal values are taken from the left
// first and count nothing.
//
// The method is usually written with recursion: sort both halves, then merge. Here
// the parts of length 1, 2, 4, ... are merged one length after the other.
//
// Time O(n log n), memory O(n).
#include "methods/lists.hpp"

#include <algorithm>

namespace algo {

std::uint64_t countInversions(List& list, const Steps& steps) {
    std::uint64_t inversions = 0;
    List merged(list.size());
    for (std::size_t length = 1; length < list.size(); length *= 2) {
        for (std::size_t begin = 0; begin < list.size(); begin += 2 * length) {
            const std::size_t middle = std::min(begin + length, list.size());
            const std::size_t end = std::min(middle + length, list.size());
            std::size_t left = begin;
            std::size_t right = middle;
            for (std::size_t target = begin; target < end; ++target) {
                if (right == end || (left < middle && list[left] <= list[right])) {
                    merged[target] = list[left++];
                } else {
                    inversions += middle - left;
                    merged[target] = list[right++];
                }
            }
        }
        list.swap(merged);
        if (steps) steps("parts of " + std::to_string(2 * length) + ": " + joinText(list) + " (" +
                         std::to_string(inversions) + " so far)");
    }
    return inversions;
}

} // namespace algo
