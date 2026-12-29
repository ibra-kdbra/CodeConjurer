// Strongly connected components (Tarjan's method): groups of nodes in which there is a way
// from each node to each other one.
//
// Idea: number the nodes in the order of a depth first search. For each node keep `low`, the
// smallest number of a node that can be reached from it or from the nodes below it, as long
// as that node does not belong to a finished component. If at the end `low` is the number of
// the node itself, nothing below it leads further up: the node and everything that was
// found since then and is not finished is a component.
//
// As in depth_first.cpp the calls are kept on a stack of our own.
// Time O(nodes + edges), and sorting the output; memory O(nodes) besides the graph.
#include "methods/graphs.hpp"

#include <algorithm>

namespace algo {

std::vector<std::vector<int>> strongComponents(const Graph& graph, const Steps& steps) {
    struct Call {
        int node;
        const Neighbours::Arc* next;
    };
    const Neighbours neighbours(graph, true);
    const std::size_t size = static_cast<std::size_t>(graph.nodes) + 1;
    std::vector<int> number(size, 0); // 0: not visited
    std::vector<int> low(size, 0);
    std::vector<bool> open(size, false); // visited, component not finished
    std::vector<int> openNodes;
    std::vector<Call> calls;
    std::vector<std::vector<int>> components;
    int count = 0;
    const auto index = [](int node) { return static_cast<std::size_t>(node); };

    const auto visit = [&](int node) {
        number[index(node)] = low[index(node)] = ++count;
        open[index(node)] = true;
        openNodes.push_back(node);
        calls.push_back({node, neighbours.of(node).first});
        if (steps) steps("visit " + std::to_string(node) + " as number " + std::to_string(count));
    };

    for (int first = 1; first <= graph.nodes; ++first) {
        if (number[index(first)] != 0) continue;
        visit(first);
        while (!calls.empty()) {
            const int node = calls.back().node;
            if (calls.back().next != neighbours.of(node).last) {
                const int to = (calls.back().next++)->to;
                if (number[index(to)] == 0) visit(to);
                else if (open[index(to)]) low[index(node)] = std::min(low[index(node)], number[index(to)]);
                continue;
            }
            calls.pop_back();
            if (!calls.empty()) {
                int& above = low[index(calls.back().node)];
                above = std::min(above, low[index(node)]);
            }
            if (low[index(node)] != number[index(node)]) continue;
            std::vector<int> component;
            do {
                component.push_back(openNodes.back());
                open[index(openNodes.back())] = false;
                openNodes.pop_back();
            } while (component.back() != node);
            std::sort(component.begin(), component.end());
            if (steps) steps("component: " + joinText(component));
            components.push_back(std::move(component));
        }
    }
    std::sort(components.begin(), components.end(), [](const auto& a, const auto& b) { return a[0] < b[0]; });
    return components;
}

} // namespace algo
