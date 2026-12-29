// Breadth first search.
//
// Idea: a queue holds the nodes that were found and not yet looked at. The node at the front
// is taken, and its new neighbours go to the back. So all nodes with the distance d are
// looked at before the first one with the distance d + 1, and the first way that is found to
// a node is a shortest one.
//
// Time O(nodes + edges), memory O(nodes) besides the graph.
#include "methods/graphs.hpp"

namespace algo {

Breadth breadthFirst(const Graph& graph, int start, bool all, const Steps& steps) {
    const Neighbours neighbours(graph);
    Breadth result;
    result.distance.assign(static_cast<std::size_t>(graph.nodes) + 1, -1);
    std::vector<int>& queue = result.order; // nodes before `front` were looked at, the others wait
    std::size_t front = 0;

    const auto searchFrom = [&](int first) {
        result.distance[static_cast<std::size_t>(first)] = 0;
        queue.push_back(first);
        while (front < queue.size()) {
            const int node = queue[front++];
            const int next = result.distance[static_cast<std::size_t>(node)] + 1;
            for (const Neighbours::Arc& arc : neighbours.of(node)) {
                int& distance = result.distance[static_cast<std::size_t>(arc.to)];
                if (distance >= 0) continue;
                distance = next;
                queue.push_back(arc.to);
            }
            if (steps)
                steps("visit " + std::to_string(node) + " at distance " + std::to_string(next - 1) + ", queue: " +
                      joinText(std::vector<int>(queue.begin() + static_cast<std::ptrdiff_t>(front), queue.end())));
        }
    };

    searchFrom(start);
    if (all)
        for (int node = 1; node <= graph.nodes; ++node)
            if (result.distance[static_cast<std::size_t>(node)] < 0) searchFrom(node);
    return result;
}

} // namespace algo
