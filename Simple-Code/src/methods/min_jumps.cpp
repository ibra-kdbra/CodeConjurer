// Fewest jumps from the first to the last position of a list.
//
// Idea: with 0 jumps one can be at position 0 only. If the positions up to `reach` can
// be reached with k jumps, then with k + 1 jumps everything up to the largest i + jumps[i]
// for i <= reach can be reached. So it is enough to know, for each number of jumps, the
// farthest position, and the place from which it was reached.
//
// Time O(n), memory O(number of jumps).
#include "methods/lists.hpp"

namespace algo {

std::optional<std::vector<std::size_t>> fewestJumps(const List& jumps, const Steps& steps) {
    std::vector<std::size_t> way{0};
    std::size_t reach = 0;    // farthest position with the jumps made so far
    std::size_t farthest = 0; // farthest position with one jump more
    std::size_t from = 0;     // where that jump begins
    const std::size_t last = jumps.empty() ? 0 : jumps.size() - 1;
    int number = 0;

    for (std::size_t i = 0; reach < last; ++i) {
        const std::size_t distance = last - i;
        const std::size_t jump =
            static_cast<std::uint64_t>(jumps[i]) < distance ? static_cast<std::size_t>(jumps[i]) : distance;
        if (i + jump > farthest) {
            farthest = i + jump;
            from = i;
        }
        if (i < reach) continue;
        // All positions that can be reached with the present number of jumps have been looked at.
        if (farthest <= reach) return std::nullopt;
        ++number;
        if (steps)
            steps("jump " + std::to_string(number) + ": from " + std::to_string(from) + ", reaches up to " +
                  std::to_string(farthest));
        if (from != 0) way.push_back(from);
        reach = farthest;
    }
    if (last > 0) way.push_back(last);
    return way;
}

} // namespace algo
