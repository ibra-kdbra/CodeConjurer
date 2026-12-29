// Largest sum of a contiguous part that is not empty (Kadane's method).
//
// Idea: go through the list and keep the best part that ends at the present place.
// It either continues the best part that ended one place before, or it begins here.
// Continuing is better unless that part has a negative sum. The best of all these
// parts is the answer.
//
// Of several parts with the largest sum, the one that begins first is taken, and of
// these the shortest. Therefore a part with the sum 0 is continued, and a later part
// only replaces the best one if its sum is really larger.
//
// Time O(n), memory O(1). Sums have 128 bits.
#include "methods/lists.hpp"

namespace algo {

Part largestPart(const List& list, const Steps& steps) {
    Part best{Wide(list.at(0)), 0, 0};
    Part ending = best; // the best part that ends at i
    for (std::size_t i = 0; i < list.size(); ++i) {
        if (i > 0) {
            if (ending.sum.isNegative()) ending = {Wide(0), i, i};
            ending.sum += Wide(list[i]);
            ending.last = i;
            if (ending.sum > best.sum) best = ending;
        }
        if (steps)
            steps("up to " + std::to_string(i) + ": " + toText(ending.sum) + " from " + std::to_string(ending.first) +
                  ", best " + toText(best.sum));
    }
    return best;
}

} // namespace algo
