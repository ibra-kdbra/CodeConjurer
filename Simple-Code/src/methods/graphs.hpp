// Problems on graphs. Nodes have the numbers 1 to N, as in the input.
#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "core/steps.hpp"
#include "core/wide.hpp"

namespace algo {

struct Edge {
    int from;
    int to;
    std::int64_t weight = 1;
};

struct Graph {
    int nodes = 0;
    bool directed = false;
    std::vector<Edge> edges;
};

// The edges that leave each node, in the order of the input. An undirected edge can be
// used from both ends.
class Neighbours {
public:
    struct Arc {
        int to;
        int edge; // position in Graph::edges
    };
    struct Range {
        const Arc* first;
        const Arc* last;
        const Arc* begin() const { return first; }
        const Arc* end() const { return last; }
    };

    explicit Neighbours(const Graph& graph) : Neighbours(graph, graph.directed) {}
    Neighbours(const Graph& graph, bool directed);
    Range of(int node) const {
        const std::size_t n = static_cast<std::size_t>(node);
        return {arcs_.data() + start_[n], arcs_.data() + start_[n + 1]};
    }

private:
    std::vector<std::size_t> start_;
    std::vector<Arc> arcs_;
};

// Order in which depth first search visits the nodes. With `all` it goes on with the next
// node that was not visited.
std::vector<int> depthFirstOrder(const Graph& graph, int start, bool all, const Steps& steps = {});

struct Breadth {
    std::vector<int> order;
    std::vector<int> distance; // by node, -1 if it was not reached; [0] is not used
};
Breadth breadthFirst(const Graph& graph, int start, bool all, const Steps& steps = {});

struct Sides {
    std::vector<int> first, second; // ascending
    std::vector<int> oddCycle;      // not empty if there is no solution
};
Sides divideIntoSides(const Graph& graph, const Steps& steps = {});

// Strongly connected components, ordered by their smallest node, nodes ascending.
std::vector<std::vector<int>> strongComponents(const Graph& graph, const Steps& steps = {});

struct Distances {
    std::vector<std::optional<Wide>> to; // by node; [0] is not used
    std::vector<int> before;             // node before each node on a shortest way, 0 if none
    std::vector<int> negativeCycle;      // not empty if there is one; then the rest has no meaning

    std::vector<int> wayTo(int node) const;
};
// `longRun` is called once when it turns out that the calculation will take many steps.
Distances bellmanFord(const Graph& graph, int start, const Steps& steps = {},
                      const std::function<void()>& longRun = {});
// The nodes of some negative cycle, from the smallest one on; empty if there is none.
std::vector<int> findNegativeCycle(const Graph& graph);
// All weights must be 0 or more.
Distances dijkstra(const Graph& graph, int start, const Steps& steps = {});

struct DistanceTable {
    int nodes = 0;
    std::vector<Wide> distance;
    std::vector<unsigned char> reachable;
    std::vector<int> negativeCycle;

    std::optional<Wide> between(int from, int to) const {
        const std::size_t cell = static_cast<std::size_t>(from - 1) * static_cast<std::size_t>(nodes) +
                                 static_cast<std::size_t>(to - 1);
        if (reachable[cell] == 0) return std::nullopt;
        return distance[cell];
    }
};
DistanceTable floydWarshall(const Graph& graph, const Steps& steps = {});

struct Centroids {
    std::vector<int> nodes; // ascending
    std::string problem;    // why the edges are no tree; empty if they are one
};
Centroids centroids(const Graph& tree, const Steps& steps = {});

} // namespace algo
