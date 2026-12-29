// Shortest distances between all pairs of nodes (Floyd-Warshall).
//
// Idea: allow the nodes 1, 2, 3, ... one after the other as places on the way. When node k
// is added, a shortest way from i to j either does not use it (known already), or it goes
// from i to k and from k to j, and both parts only use smaller nodes on the way:
//     D(i, j) = min(D(i, j), D(i, k) + D(k, j))
// The loop over k has to be the outer one. This is the most frequent mistake.
//
// If a distance D(i, i) gets below 0, there is a negative cycle. The calculation must stop
// at once then, because the numbers could double in every further round.
//
// Time O(N^3), memory O(N^2). Distances have 128 bits. Unreachable pairs have their own
// table and no "very large number", which would be wrong as soon as something is added to it.
#include "methods/graphs.hpp"

namespace algo {

DistanceTable floydWarshall(const Graph& graph, const Steps& steps) {
    const std::size_t n = static_cast<std::size_t>(graph.nodes);
    DistanceTable table;
    table.nodes = graph.nodes;
    table.distance.resize(n * n);
    table.reachable.assign(n * n, 0);

    const auto connect = [&](int from, int to, std::int64_t weight) {
        const std::size_t cell = static_cast<std::size_t>(from - 1) * n + static_cast<std::size_t>(to - 1);
        if (table.reachable[cell] != 0 && table.distance[cell] <= Wide(weight)) return;
        table.reachable[cell] = 1;
        table.distance[cell] = Wide(weight);
    };
    for (int node = 1; node <= graph.nodes; ++node) connect(node, node, 0);
    for (const Edge& edge : graph.edges) {
        connect(edge.from, edge.to, edge.weight);
        if (!graph.directed) connect(edge.to, edge.from, edge.weight);
    }

    const auto hasNegativeCycle = [&] {
        for (std::size_t i = 0; i < n; ++i)
            if (table.distance[i * n + i].isNegative()) return true;
        return false;
    };
    for (std::size_t k = 0; k < n && !hasNegativeCycle(); ++k) {
        for (std::size_t i = 0; i < n; ++i) {
            if (table.reachable[i * n + k] == 0) continue;
            const Wide toK = table.distance[i * n + k];
            for (std::size_t j = 0; j < n; ++j) {
                if (table.reachable[k * n + j] == 0) continue;
                const Wide distance = toK + table.distance[k * n + j];
                const std::size_t cell = i * n + j;
                if (table.reachable[cell] != 0 && table.distance[cell] <= distance) continue;
                table.reachable[cell] = 1;
                table.distance[cell] = distance;
            }
        }
        if (steps) {
            steps("ways over the nodes up to " + std::to_string(k + 1) + ":");
            for (std::size_t i = 0; i < n; ++i) {
                std::string line = " ";
                for (std::size_t j = 0; j < n; ++j)
                    line += " " + (table.reachable[i * n + j] != 0 ? toText(table.distance[i * n + j]) : "-");
                steps(line);
            }
        }
    }
    if (hasNegativeCycle()) table.negativeCycle = findNegativeCycle(graph);
    return table;
}

} // namespace algo
