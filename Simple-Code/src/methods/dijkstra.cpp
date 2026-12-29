// Shortest ways from one node, with weights that are not negative (Dijkstra).
//
// Idea: of all nodes that were found and are not finished, take the one with the smallest
// distance. No later way can improve it, because every way to it from another unfinished
// node is already as long and only gets longer. So it is finished, and its edges are used to
// improve its neighbours. This argument breaks down for negative weights: use Bellman-Ford.
//
// The queue may hold a node several times. Only its first, smallest entry counts.
// Time O(edges * log(edges)), memory O(nodes + edges). Distances have 128 bits.
#include "methods/graphs.hpp"

#include <functional>
#include <queue>
#include <utility>

namespace algo {

Distances dijkstra(const Graph& graph, int start, const Steps& steps) {
    const auto index = [](int node) { return static_cast<std::size_t>(node); };
    const Neighbours neighbours(graph);
    Distances result;
    result.to.resize(index(graph.nodes) + 1);
    result.before.assign(index(graph.nodes) + 1, 0);
    std::vector<bool> finished(index(graph.nodes) + 1, false);

    using Entry = std::pair<Wide, int>;
    std::priority_queue<Entry, std::vector<Entry>, std::greater<>> queue;
    result.to[index(start)] = Wide(0);
    queue.push({Wide(0), start});
    while (!queue.empty()) {
        const auto [distance, node] = queue.top();
        queue.pop();
        if (finished[index(node)]) continue;
        finished[index(node)] = true;
        if (steps) steps("finished: " + std::to_string(node) + " with distance " + toText(distance));
        for (const Neighbours::Arc& arc : neighbours.of(node)) {
            const Wide longer = distance + Wide(graph.edges[index(arc.edge)].weight);
            std::optional<Wide>& known = result.to[index(arc.to)];
            if (known && *known <= longer) continue;
            known = longer;
            result.before[index(arc.to)] = node;
            queue.push({longer, arc.to});
            if (steps) steps("  " + std::to_string(arc.to) + " can be reached with " + toText(longer));
        }
    }
    return result;
}

} // namespace algo
