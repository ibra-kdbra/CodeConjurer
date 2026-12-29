// Merge sort.
//
// Idea: two sorted parts can be joined to a sorted one by always taking the smaller of the
// two front values. Parts of length 1 are sorted; so join neighbours to parts of length 2,
// 4, 8 and so on. This is the usual recursion "sort both halves, then merge", done from
// the bottom, so it needs no depth.
//
// Equal values keep their order, because the left part is preferred: the method is stable.
// Time O(n log n) for every list, memory O(n) for the target of the merging.
#include "methods/sorting.hpp"

#include <algorithm>

namespace algo {

void mergeSort(List& list, Order& order, const Steps& steps) {
    List merged(list.size());
    for (std::size_t length = 1; length < list.size(); length *= 2) {
        for (std::size_t begin = 0; begin < list.size(); begin += 2 * length) {
            const std::size_t middle = std::min(begin + length, list.size());
            const std::size_t end = std::min(middle + length, list.size());
            std::size_t left = begin;
            std::size_t right = middle;
            for (std::size_t target = begin; target < end; ++target) {
                const bool takeRight = left == middle || (right < end && order.before(list[right], list[left]));
                merged[target] = takeRight ? list[right++] : list[left++];
            }
        }
        order.moved(list.size());
        list.swap(merged);
        if (steps) steps("parts of " + std::to_string(2 * length) + ": " + joinText(list));
    }
}

} // namespace algo
