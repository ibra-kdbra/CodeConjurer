// Joining ropes at the lowest total cost. Joining two costs the sum of their lengths.
//
// Idea: a length is paid again in every later join it takes part in. So the short ropes
// should be joined first: always take the two shortest ones. (Exchange argument: in a
// best plan the two ropes with the most joins can be swapped for the two shortest without
// making it dearer. This is Huffman's method.)
//
// Time O(n log n) with a heap, memory O(n). Sums have 128 bits.
#include "methods/lists.hpp"

#include <functional>
#include <queue>

namespace algo {

Wide joinRopes(const List& lengths, const Steps& steps) {
    std::priority_queue<Wide, std::vector<Wide>, std::greater<>> ropes(std::greater<>(),
                                                                       {lengths.begin(), lengths.end()});
    Wide total;
    while (ropes.size() > 1) {
        const Wide first = ropes.top();
        ropes.pop();
        const Wide second = ropes.top();
        ropes.pop();
        const Wide joined = first + second;
        ropes.push(joined);
        total += joined;
        if (steps)
            steps(toText(first) + " + " + toText(second) + " = " + toText(joined) + ", cost so far " + toText(total));
    }
    return total;
}

} // namespace algo
