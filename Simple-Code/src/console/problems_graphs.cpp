// Commands for the problems on graphs and trees, and for the grid of oranges.
#include <algorithm>

#include "console/memory_guard.hpp"
#include "console/problem.hpp"
#include "methods/graphs.hpp"
#include "methods/grids.hpp"

namespace algo {
namespace {

constexpr std::int64_t kMostNodes = 2147483645;
const Option kUndirected{"--undirected", "", "each edge can be used in both directions"};
const Option kDirected{"--directed", "", "each edge leads from its first node to its second one"};
const Option kStart{"--start", "S", "the node to begin with (default: 1)"};

enum class Weights { None, Any, NotNegative };

// N M, then M edges; `behind` more values must follow.
Graph readGraph(Call& call, bool directed, Weights weights, std::size_t behind = 0) {
    if (call.has("--directed") && call.has("--undirected"))
        throw InputError("--directed and --undirected exclude each other");
    if (call.has("--directed")) directed = true;
    if (call.has("--undirected")) directed = false;

    Graph graph;
    graph.directed = directed;
    graph.nodes = static_cast<int>(call.input.number("the number of nodes", {1, kMostNodes}));
    const std::int64_t count = call.input.number("the number of edges", {0, kMostNodes});
    const Limits node{1, graph.nodes};
    const std::vector<Limits> limits{node, node, Limits{}};
    const std::size_t width = weights == Weights::None ? 2 : 3;
    const std::vector<std::int64_t> numbers = call.input.groups(count, width, "edges", limits, behind);
    graph.edges.reserve(static_cast<std::size_t>(count));
    for (std::size_t i = 0; i < numbers.size(); i += width) {
        const std::int64_t weight = width == 3 ? numbers[i + 2] : 1;
        if (weights == Weights::NotNegative && weight < 0)
            throw InputError("the edge " + std::to_string(numbers[i]) + " " + std::to_string(numbers[i + 1]) +
                             " has the negative weight " + std::to_string(weight) +
                             "; bellman-ford can deal with negative weights");
        graph.edges.push_back({static_cast<int>(numbers[i]), static_cast<int>(numbers[i + 1]), weight});
    }
    return graph;
}

int startOption(const Call& call, const Graph& graph) {
    return call.has("--start") ? static_cast<int>(call.number("--start", {1, graph.nodes})) : 1;
}

void reportCycle(Call& call, const std::vector<int>& cycle) {
    call.answer.none();
    call.answer.detail("negative_cycle", cycle, "negative cycle: ");
}

void answerDistances(Call& call, const Graph& graph, const Distances& distances) {
    if (!distances.negativeCycle.empty()) return reportCycle(call, distances.negativeCycle);
    if (call.has("--to")) {
        const int target = static_cast<int>(call.number("--to", {1, graph.nodes}));
        const std::optional<Wide>& distance = distances.to[static_cast<std::size_t>(target)];
        if (!distance) return call.answer.none();
        call.answer.result(*distance);
        call.answer.detail("way", distances.wayTo(target));
        return;
    }
    call.answer.result(std::vector<std::optional<Wide>>(distances.to.begin() + 1, distances.to.end()));
}

void runBellmanFord(Call& call) {
    const Graph graph = readGraph(call, true, Weights::Any, 1);
    const int start = static_cast<int>(call.input.number("the start", {1, graph.nodes}));
    call.input.finish();
    if (call.has("--to")) call.number("--to", {1, graph.nodes});
    answerDistances(call, graph, bellmanFord(graph, start, call.steps, [&] {
                        call.note("this graph needs many rounds and may take long");
                    }));
}

void runDijkstra(Call& call) {
    const Graph graph = readGraph(call, true, Weights::NotNegative, 1);
    const int start = static_cast<int>(call.input.number("the start", {1, graph.nodes}));
    call.input.finish();
    if (call.has("--to")) call.number("--to", {1, graph.nodes});
    answerDistances(call, graph, dijkstra(graph, start, call.steps));
}

void runFloydWarshall(Call& call) {
    const Graph graph = readGraph(call, true, Weights::Any);
    call.input.finish();
    const double n = graph.nodes;
    if (n * n * 17 < static_cast<double>(memoryLeft())) call.announceWork(n * n * n, 3.8e8);
    const DistanceTable table = floydWarshall(graph, call.steps);
    if (!table.negativeCycle.empty()) return reportCycle(call, table.negativeCycle);
    std::vector<std::vector<std::optional<Wide>>> rows(static_cast<std::size_t>(graph.nodes));
    for (int from = 1; from <= graph.nodes; ++from)
        for (int to = 1; to <= graph.nodes; ++to)
            rows[static_cast<std::size_t>(from - 1)].push_back(table.between(from, to));
    call.answer.result(rows);
}

void runDepthFirst(Call& call) {
    const Graph graph = readGraph(call, false, Weights::None);
    call.input.finish();
    call.answer.result(depthFirstOrder(graph, startOption(call, graph), call.has("--all"), call.steps));
}

void runBreadthFirst(Call& call) {
    if (call.has("--all") && call.has("--distances"))
        throw InputError("--all and --distances exclude each other: there would be several starts");
    const Graph graph = readGraph(call, false, Weights::None);
    call.input.finish();
    const Breadth breadth = breadthFirst(graph, startOption(call, graph), call.has("--all"), call.steps);
    if (!call.has("--distances")) return call.answer.result(breadth.order);
    std::vector<std::optional<int>> distances;
    for (std::size_t node = 1; node < breadth.distance.size(); ++node)
        distances.push_back(breadth.distance[node] < 0 ? std::nullopt : std::optional<int>(breadth.distance[node]));
    call.answer.result(distances);
}

void runBipartite(Call& call) {
    const Graph graph = readGraph(call, false, Weights::None);
    call.input.finish();
    const Sides sides = divideIntoSides(graph, call.steps);
    if (!sides.oddCycle.empty()) {
        call.answer.none();
        call.answer.detail("odd_cycle", sides.oddCycle, "odd cycle: ");
        return;
    }
    call.answer.result(std::vector<std::vector<int>>{sides.first, sides.second});
}

void runComponents(Call& call) {
    const Graph graph = readGraph(call, true, Weights::None);
    call.input.finish();
    call.answer.result(strongComponents(graph, call.steps));
}

void runCentroid(Call& call) {
    Graph tree;
    tree.nodes = static_cast<int>(call.input.number("the number of nodes", {1, kMostNodes}));
    const Limits node{1, tree.nodes};
    const std::vector<std::int64_t> numbers = call.input.groups(tree.nodes - 1, 2, "edges", {node, node});
    for (std::size_t i = 0; i < numbers.size(); i += 2)
        tree.edges.push_back({static_cast<int>(numbers[i]), static_cast<int>(numbers[i + 1])});
    const Centroids found = centroids(tree, call.steps);
    if (!found.problem.empty()) throw InputError("the edges are no tree: " + found.problem);
    call.answer.result(found.nodes);
}

void runRotting(Call& call) {
    Board oranges;
    oranges.rows = static_cast<std::size_t>(call.input.number("the number of rows", {0, kMostNodes}));
    oranges.columns = static_cast<std::size_t>(call.input.number("the number of columns", {0, kMostNodes}));
    const std::vector<std::int64_t> cells =
        call.input.groups(static_cast<std::int64_t>(oranges.rows * oranges.columns), 1, "cells", {{0, 2}});
    oranges.cells.assign(cells.begin(), cells.end());
    const std::optional<std::size_t> minutes = minutesToRot(std::move(oranges), call.steps);
    if (!minutes) return call.answer.none();
    call.answer.result(static_cast<std::uint64_t>(*minutes));
}

} // namespace

std::vector<Problem> graphProblems() {
    const std::string group = "Graphs and trees";
    const Option way{"--to", "T", "print the distance of node T and the way to it"};
    const Option all{"--all", "", "go on with the next node that was not visited"};
    return {
        {"bellman-ford", group, "distances from one node, negative weights allowed", false,
         {way, kDirected, kUndirected}, runBellmanFord},
        {"dijkstra", group, "distances from one node, no negative weights", false, {way, kDirected, kUndirected},
         runDijkstra},
        {"floyd-warshall", group, "distances between all pairs of nodes", false, {kDirected, kUndirected},
         runFloydWarshall},
        {"dfs", group, "depth first order of the nodes", false, {kStart, all, kDirected, kUndirected}, runDepthFirst},
        {"bfs", group, "breadth first order of the nodes, or distances in edges", false,
         {kStart, all, {"--distances", "", "print the number of edges to each node"}, kDirected, kUndirected},
         runBreadthFirst},
        {"bipartite", group, "divide the nodes into two sides without inner edges", false, {kDirected, kUndirected},
         runBipartite},
        {"components", group, "strongly connected components", false, {}, runComponents},
        {"centroid", group, "centroids of a tree", false, {}, runCentroid},
        {"rotting", group, "minutes until all oranges on a grid are rotten", false, {}, runRotting},
    };
}

} // namespace algo
