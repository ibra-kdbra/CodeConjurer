// Fewest fuel stops on the way to a destination.
//
// Idea: drive as far as the fuel goes and remember all stops that were passed. When it
// is not enough for the next stop (or the destination), decide afterwards that one had
// stopped at the passed stop with the most fuel. The largest amount leaves the most
// possibilities, so no other choice can do with fewer stops.
//
// Time O(n log n), memory O(n). The fuel is a sum and has 128 bits.
#include "methods/lists.hpp"

#include <algorithm>
#include <queue>

namespace algo {

std::optional<std::vector<std::int64_t>> fewestStops(std::int64_t distance, std::int64_t fuel, std::vector<Stop> stops,
                                                     const Steps& steps) {
    std::stable_sort(stops.begin(), stops.end(), [](const Stop& a, const Stop& b) { return a.position < b.position; });
    const auto lessFuel = [](const Stop& a, const Stop& b) { return a.amount < b.amount; };
    std::priority_queue<Stop, std::vector<Stop>, decltype(lessFuel)> passed(lessFuel);

    Wide reach(fuel); // how far one gets with all fuel so far
    std::vector<std::int64_t> used;
    std::size_t next = 0;
    while (reach < Wide(distance)) {
        while (next < stops.size() && Wide(stops[next].position) <= reach) passed.push(stops[next++]);
        if (passed.empty() || passed.top().amount == 0) return std::nullopt;
        const Stop best = passed.top();
        passed.pop();
        reach += Wide(best.amount);
        used.push_back(best.position);
        if (steps)
            steps("stop at " + std::to_string(best.position) + " for " + std::to_string(best.amount) + ", reaches " +
                  toText(reach));
    }
    std::sort(used.begin(), used.end());
    return used;
}

} // namespace algo
