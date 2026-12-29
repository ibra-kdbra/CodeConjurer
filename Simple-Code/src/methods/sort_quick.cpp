// Quicksort.
//
// Idea: choose an element, the pivot, and divide the list into the smaller elements, the
// equal ones and the larger ones. The equal ones are in their final place. The other two
// parts are sorted in the same way.
//
// Two things make the simple version bad:
//   - With the first element as the pivot, a sorted list is divided into nothing and the
//     rest: n^2 / 2 comparisons. Here the pivot is chosen by a random generator with a fixed
//     start, so no ordinary list is bad, and two runs do the same.
//   - Putting equal elements on one side makes a list of equal values just as bad. Dividing
//     into three parts deals with them in one pass.
//
// Only the smaller part waits on a stack while the larger one goes on, so that at most
// log2(n) parts are waiting.
//
// Time O(n log n) expected, memory O(log n). Equal elements do not keep their order.
#include "methods/sorting.hpp"

#include <utility>

namespace algo {

void quickSort(List& list, Order& order, const Steps& steps) {
    struct Range {
        std::size_t begin, end;
    };
    std::vector<Range> waiting;
    if (list.size() > 1) waiting.push_back({0, list.size()});
    std::uint64_t random = 88172645463325252u; // xorshift64

    while (!waiting.empty()) {
        Range part = waiting.back();
        waiting.pop_back();
        while (part.end - part.begin > 1) {
            random ^= random << 13;
            random ^= random >> 7;
            random ^= random << 17;
            const std::int64_t pivot = list[part.begin + static_cast<std::size_t>(random % (part.end - part.begin))];

            // [begin, smaller) < pivot, [smaller, i) == pivot, [larger, end) > pivot
            std::size_t smaller = part.begin;
            std::size_t larger = part.end;
            for (std::size_t i = part.begin; i < larger;) {
                if (order.before(list[i], pivot)) {
                    if (i != smaller) {
                        std::swap(list[i], list[smaller]);
                        order.moved(3);
                    }
                    ++smaller;
                    ++i;
                } else if (order.before(pivot, list[i])) {
                    --larger;
                    if (i != larger) {
                        std::swap(list[i], list[larger]);
                        order.moved(3);
                    }
                } else {
                    ++i;
                }
            }
            if (steps)
                steps("positions " + std::to_string(part.begin) + " to " + std::to_string(part.end - 1) + ", pivot " +
                      std::to_string(pivot) + ": " + joinText(list));

            Range left{part.begin, smaller};
            Range right{larger, part.end};
            if (left.end - left.begin > right.end - right.begin) std::swap(left, right);
            waiting.push_back(left); // the smaller one waits
            part = right;
        }
    }
}

} // namespace algo
