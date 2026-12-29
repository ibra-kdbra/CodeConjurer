// Depth first search.
//
// The recursive definition: visit(node) notes the node and then calls visit() for each
// neighbour that was not visited yet. The recursion can be as deep as the graph has nodes,
// so the calls are kept on a stack of our own. Each entry remembers which neighbour is next.
//
// It is a common mistake to push all neighbours at once and to mark them at this moment:
// this visits the nodes in an order that no depth first search has.
//
// Time O(nodes + edges), memory O(nodes) besides the graph.
#include "methods/graphs.hpp"

namespace algo {

std::vector<int> depthFirstOrder(const Graph& graph, int start, bool all, const Steps& steps) {
    struct Call {
        int node;
        const Neighbours::Arc* next;
    };
    const Neighbours neighbours(graph);
    std::vector<bool> visited(static_cast<std::size_t>(graph.nodes) + 1, false);
    std::vector<int> order;
    std::vector<Call> calls;

    const auto visit = [&](int node) {
        visited[static_cast<std::size_t>(node)] = true;
        order.push_back(node);
        calls.push_back({node, neighbours.of(node).first});
        if (steps) {
            std::vector<int> way;
            for (const Call& call : calls) way.push_back(call.node);
            steps("visit " + std::to_string(node) + ", way from the start: " + joinText(way));
        }
    };
    const auto visitFrom = [&](int first) {
        visit(first);
        while (!calls.empty()) {
            Call& call = calls.back();
            if (call.next == neighbours.of(call.node).last) {
                if (steps && calls.size() > 1)
                    steps("go back from " + std::to_string(call.node) + " to " +
                          std::to_string(calls[calls.size() - 2].node));
                calls.pop_back();
                continue;
            }
            const int to = (call.next++)->to;
            if (!visited[static_cast<std::size_t>(to)]) visit(to);
        }
    };

    visitFrom(start);
    if (all)
        for (int node = 1; node <= graph.nodes; ++node)
            if (!visited[static_cast<std::size_t>(node)]) visitFrom(node);
    return order;
}

} // namespace algo
