// Counting sort.
//
// Idea: do not compare at all. Count how often each number occurs and write each number as
// often as it was counted. There must be a counter for every number between the smallest and
// the largest value, also for those that do not occur. So the method is excellent for a
// million ages of people and useless for the two numbers 0 and 10^12.
//
// Time O(n + range), memory O(range).
#include "methods/sorting.hpp"

#include <algorithm>

#include "methods/limit.hpp"

namespace algo {

void countingSort(List& list, Order& order, std::uint64_t memory, const Steps& steps) {
    if (list.empty()) return;
    const auto [smallest, largest] = std::minmax_element(list.begin(), list.end());
    const std::uint64_t base = static_cast<std::uint64_t>(*smallest);
    const std::uint64_t range = static_cast<std::uint64_t>(*largest) - base; // right even if the difference has 64 bits
    const std::int64_t low = *smallest;
    if (range >= memory / sizeof(std::size_t))
        throw LimitError("the values lie " + std::to_string(range) +
                         " apart, and counting needs 8 bytes for each number between them");

    std::vector<std::size_t> count(static_cast<std::size_t>(range) + 1, 0);
    for (const std::int64_t value : list) ++count[static_cast<std::size_t>(static_cast<std::uint64_t>(value) - base)];
    order.moved(list.size());
    if (steps)
        for (std::size_t i = 0; i < count.size(); ++i)
            if (count[i] != 0)
                steps(std::to_string(low + static_cast<std::int64_t>(i)) + " occurs " + std::to_string(count[i]) +
                      (count[i] == 1 ? " time" : " times"));

    std::size_t place = 0;
    const auto write = [&](std::size_t i) {
        for (std::size_t k = 0; k < count[i]; ++k) list[place++] = low + static_cast<std::int64_t>(i);
    };
    if (order.descending())
        for (std::size_t i = count.size(); i-- > 0;) write(i);
    else
        for (std::size_t i = 0; i < count.size(); ++i) write(i);
    if (steps) steps("written: " + joinText(list));
}

} // namespace algo
