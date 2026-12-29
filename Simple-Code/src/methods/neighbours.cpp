// Lists of neighbours in two flat arrays: the arcs of node n are arcs_[start_[n]] up to
// arcs_[start_[n + 1]]. Counting first and filling afterwards keeps the order of the input.
#include "methods/graphs.hpp"

namespace algo {

Neighbours::Neighbours(const Graph& graph, bool directed) : start_(static_cast<std::size_t>(graph.nodes) + 2, 0) {
    const auto index = [](int node) { return static_cast<std::size_t>(node); };
    for (const Edge& edge : graph.edges) {
        ++start_[index(edge.from) + 1];
        if (!directed && edge.from != edge.to) ++start_[index(edge.to) + 1];
    }
    for (std::size_t n = 1; n < start_.size(); ++n) start_[n] += start_[n - 1];

    std::vector<std::size_t> next(start_.begin(), start_.end() - 1);
    arcs_.resize(start_.back());
    for (std::size_t e = 0; e < graph.edges.size(); ++e) {
        const Edge& edge = graph.edges[e];
        arcs_[next[index(edge.from)]++] = {edge.to, static_cast<int>(e)};
        if (!directed && edge.from != edge.to) arcs_[next[index(edge.to)]++] = {edge.from, static_cast<int>(e)};
    }
}

} // namespace algo
