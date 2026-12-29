// Fewest rounds until all machines in a row have the same number of items. In a round
// each machine may pass one item to its left and one to its right neighbour.
//
// Idea: look at the gap between two neighbours. If the machines on its left have d items
// too many (or too few), then d items must cross this gap, one in each round. So at least
// max |d| rounds are needed. They are also enough: a machine that has nothing to pass on at
// first receives from the other side one item per round, and it keeps `average` of them, so
// the later start is made up for by the smaller number it has to pass.
//
// There is no solution if the sum is not a multiple of the number of machines.
// Time O(n), memory O(1). Sums have 128 bits.
#include "methods/lists.hpp"

namespace algo {

std::optional<Wide> roundsToBalance(const List& items, const Steps& steps) {
    if (items.empty()) return Wide(0);
    Wide sum;
    for (const std::int64_t count : items) sum += Wide(count);
    Wide average = sum;
    if (average.divideBy(static_cast<std::uint32_t>(items.size())) != 0) return std::nullopt;
    if (steps) steps("average " + toText(average));

    Wide rounds;
    Wide surplus; // items that the machines up to here have too many
    for (std::size_t i = 0; i < items.size(); ++i) {
        surplus += Wide(items[i]);
        surplus -= average;
        const Wide crossing = surplus.isNegative() ? -surplus : surplus;
        if (crossing > rounds) rounds = crossing;
        if (steps && i + 1 < items.size())
            steps(toText(crossing) + " items cross from " +
                  (surplus.isNegative() ? std::to_string(i + 1) + " to " + std::to_string(i)
                                        : std::to_string(i) + " to " + std::to_string(i + 1)));
    }
    return rounds;
}

} // namespace algo
