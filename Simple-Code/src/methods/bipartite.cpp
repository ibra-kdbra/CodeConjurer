// Dividing the nodes into two sides, so that every edge leads from one side to the other.
//
// Idea: put the first node on side 1; then its neighbours must be on side 2, their
// neighbours on side 1 and so on. Breadth first search does this. There is a solution
// unless an edge connects two nodes of the same side.
//
// In that case the ways from both ends of this edge back to the place where they meet, and
// the edge itself, are a cycle with an odd number of nodes. This proves that no other
// attempt would succeed: along such a cycle the sides cannot alternate.
//
// Time O(nodes + edges), memory O(nodes) besides the graph.
#include "methods/graphs.hpp"

#include <algorithm>

namespace algo {
namespace {

// Begins with the smallest node and goes towards the smaller of its two neighbours.
void normalizeCycle(std::vector<int>& cycle) {
    std::rotate(cycle.begin(), std::min_element(cycle.begin(), cycle.end()), cycle.end());
    if (cycle.size() > 2 && cycle[1] > cycle.back()) std::reverse(cycle.begin() + 1, cycle.end());
}

} // namespace

Sides divideIntoSides(const Graph& graph, const Steps& steps) {
    const Neighbours neighbours(graph, false);
    const std::size_t size = static_cast<std::size_t>(graph.nodes) + 1;
    std::vector<int> depth(size, -1); // the side is depth % 2
    std::vector<int> parent(size, 0);
    std::vector<int> queue;
    const auto at = [](std::vector<int>& list, int node) -> int& { return list[static_cast<std::size_t>(node)]; };

    Sides result;
    for (int first = 1; first <= graph.nodes; ++first) {
        if (at(depth, first) >= 0) continue;
        at(depth, first) = 0;
        queue.assign(1, first);
        for (std::size_t front = 0; front < queue.size(); ++front) {
            const int node = queue[front];
            if (steps)
                steps("node " + std::to_string(node) + " is on side " + std::to_string(at(depth, node) % 2 + 1));
            for (const Neighbours::Arc& arc : neighbours.of(node)) {
                if (at(depth, arc.to) < 0) {
                    at(depth, arc.to) = at(depth, node) + 1;
                    at(parent, arc.to) = node;
                    queue.push_back(arc.to);
                } else if (at(depth, arc.to) % 2 == at(depth, node) % 2) {
                    if (steps)
                        steps("the edge " + std::to_string(node) + " " + std::to_string(arc.to) +
                              " connects two nodes of the same side");
                    std::vector<int> left{node};
                    std::vector<int> right{arc.to};
                    while (left.back() != right.back()) {
                        std::vector<int>& deeper = at(depth, left.back()) >= at(depth, right.back()) ? left : right;
                        deeper.push_back(at(parent, deeper.back()));
                    }
                    left.insert(left.end(), right.rbegin() + 1, right.rend());
                    normalizeCycle(left);
                    result.oddCycle = std::move(left);
                    return result;
                }
            }
        }
    }
    for (int node = 1; node <= graph.nodes; ++node)
        (at(depth, node) % 2 == 0 ? result.first : result.second).push_back(node);
    return result;
}

} // namespace algo
