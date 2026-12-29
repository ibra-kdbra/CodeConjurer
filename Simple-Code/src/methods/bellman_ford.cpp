// Shortest ways from one node, with weights that may be negative (Bellman-Ford).
//
// Idea: keep the shortest distance known so far for each node. If the way over an edge
// u -> v is shorter than what is known for v, improve v. When no edge improves anything any
// more, all distances are right. Without a negative cycle a shortest way has at most N - 1
// edges, so the N-th round over all edges does not find anything new.
//
// Instead of going over all edges in each round, a queue holds the nodes that were improved:
// only their edges can improve others. No node is taken from the queue more than N times, and
// a long path takes one pass in whatever order its edges are given.
//
// Negative cycles: along such a cycle everything gets shorter forever. `before` holds the
// node from which each node was improved last. Following it leads back to the start, unless
// there is a negative cycle: then sooner or later `before` itself contains one. This is
// tested once for every N improvements, which does not make the method slower.
//
// Time O(nodes * edges) at worst, memory O(nodes) besides the graph. Distances are sums and have 128 bits.
#include "methods/graphs.hpp"

#include <algorithm>
#include <deque>

namespace algo {
namespace {

std::size_t index(int node) { return static_cast<std::size_t>(node); }

// A cycle in the graph of the edges before[v] -> v, beginning with its smallest node.
std::vector<int> cycleIn(const std::vector<int>& before) {
    std::vector<int> seenBy(before.size(), 0);
    for (std::size_t first = 1; first < before.size(); ++first) {
        const int mark = static_cast<int>(first);
        int node = mark;
        while (node != 0 && seenBy[index(node)] == 0) {
            seenBy[index(node)] = mark;
            node = before[index(node)];
        }
        if (node == 0 || seenBy[index(node)] != mark) continue;
        std::vector<int> cycle;
        const int end = node;
        do {
            cycle.push_back(node);
            node = before[index(node)];
        } while (node != end);
        std::reverse(cycle.begin(), cycle.end()); // collected against the direction of the edges
        std::rotate(cycle.begin(), std::min_element(cycle.begin(), cycle.end()), cycle.end());
        return cycle;
    }
    return {};
}

// Improves result.to until nothing changes. The nodes in `queue` have a distance.
void improve(const Graph& graph, Distances& result, std::deque<int> queue, const Steps& steps,
             const std::function<void()>& longRun) {
    const Neighbours neighbours(graph);
    std::vector<bool> waiting(result.to.size(), false);
    for (const int node : queue) waiting[index(node)] = true;
    int improvements = 0;
    std::uint64_t looks = 0;
    bool reported = false;

    while (!queue.empty()) {
        const int node = queue.front();
        queue.pop_front();
        waiting[index(node)] = false;
        for (const Neighbours::Arc& arc : neighbours.of(node)) {
            const Wide distance = *result.to[index(node)] + Wide(graph.edges[index(arc.edge)].weight);
            std::optional<Wide>& known = result.to[index(arc.to)];
            ++looks;
            if (known && *known <= distance) continue;
            known = distance;
            result.before[index(arc.to)] = node;
            if (steps)
                steps("distance of " + std::to_string(arc.to) + " is " + toText(distance) + " by way of " +
                      std::to_string(node));
            if (!waiting[index(arc.to)]) {
                waiting[index(arc.to)] = true;
                queue.push_back(arc.to);
            }
            if (++improvements < graph.nodes) continue;
            improvements = 0;
            result.negativeCycle = cycleIn(result.before);
            if (!result.negativeCycle.empty()) return;
        }
        if (!reported && longRun && looks > 300000000) {
            reported = true;
            longRun();
        }
    }
}

} // namespace

std::vector<int> Distances::wayTo(int node) const {
    std::vector<int> way;
    for (; node != 0; node = before[index(node)]) way.push_back(node);
    std::reverse(way.begin(), way.end());
    return way;
}

Distances bellmanFord(const Graph& graph, int start, const Steps& steps, const std::function<void()>& longRun) {
    Distances result;
    result.to.resize(index(graph.nodes) + 1);
    result.before.assign(index(graph.nodes) + 1, 0);
    result.to[index(start)] = Wide(0);
    improve(graph, result, {start}, steps, longRun);
    return result;
}

std::vector<int> findNegativeCycle(const Graph& graph) {
    // Starting everywhere at once finds every cycle, wherever it is.
    Distances result;
    result.to.assign(index(graph.nodes) + 1, Wide(0));
    result.before.assign(index(graph.nodes) + 1, 0);
    std::deque<int> all;
    for (int node = 1; node <= graph.nodes; ++node) all.push_back(node);
    improve(graph, result, std::move(all), {}, {});
    return result.negativeCycle;
}

} // namespace algo
