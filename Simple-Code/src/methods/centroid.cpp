// Centroids of a tree: nodes after whose removal no part has more than half of the nodes.
//
// Idea: choose any root and count the nodes below each node. If a node is removed, its
// parts are the trees below its children, and everything that is not below the node itself.
// So the sizes of all parts are known from one count.
//
// Every tree has one centroid, or two that are neighbours.
//
// Whether the edges are a tree is tested first with groups of connected nodes (union-find):
// an edge between two nodes of the same group closes a cycle.
//
// Time O(N) and nearly O(N) for the test, memory O(N).
#include "methods/graphs.hpp"

#include <algorithm>

namespace algo {

Centroids centroids(const Graph& tree, const Steps& steps) {
    const std::size_t size = static_cast<std::size_t>(tree.nodes) + 1;
    const auto at = [](std::vector<int>& list, int node) -> int& { return list[static_cast<std::size_t>(node)]; };
    Centroids result;

    std::vector<int> group(size);
    for (int node = 0; node <= tree.nodes; ++node) at(group, node) = node;
    const auto groupOf = [&](int node) {
        while (at(group, node) != node) node = at(group, node) = at(group, at(group, node));
        return node;
    };
    std::string cycle;
    for (const Edge& edge : tree.edges) {
        const int a = groupOf(edge.from);
        const int b = groupOf(edge.to);
        if (a == b && cycle.empty())
            cycle = "the edge " + std::to_string(edge.from) + " " + std::to_string(edge.to) + " closes a cycle";
        at(group, a) = b;
    }
    for (int node = 2; node <= tree.nodes; ++node) {
        if (groupOf(node) == groupOf(1)) continue;
        result.problem = "node " + std::to_string(node) + " is not connected with node 1";
        break;
    }
    if (!cycle.empty()) result.problem = cycle + (result.problem.empty() ? "" : ", and " + result.problem);
    if (!result.problem.empty()) return result;

    // Breadth first order from node 1; backwards, all children come before their parent.
    const Neighbours neighbours(tree, false);
    std::vector<int> order{1};
    std::vector<int> parent(size, 0);
    for (std::size_t front = 0; front < order.size(); ++front)
        for (const Neighbours::Arc& arc : neighbours.of(order[front]))
            if (arc.to != at(parent, order[front])) {
                at(parent, arc.to) = order[front];
                order.push_back(arc.to);
            }
    std::vector<int> below(size, 1); // nodes below, the node itself included
    std::vector<int> largestPart(size, 0);
    for (std::size_t i = order.size(); i-- > 0;) {
        const int node = order[i];
        const int largest = std::max(at(largestPart, node), tree.nodes - at(below, node));
        if (steps)
            steps("without node " + std::to_string(node) + " the largest part has " + std::to_string(largest) +
                  (largest == 1 ? " node" : " nodes"));
        if (largest <= tree.nodes / 2) result.nodes.push_back(node);
        const int above = at(parent, node);
        at(below, above) += at(below, node);
        at(largestPart, above) = std::max(at(largestPart, above), at(below, node));
    }
    std::sort(result.nodes.begin(), result.nodes.end());
    return result;
}

} // namespace algo
