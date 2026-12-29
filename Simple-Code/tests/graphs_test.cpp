// The problems on graphs, grids and wheels, compared with simple methods.
#include <gtest/gtest.h>

#include <algorithm>
#include <functional>
#include <limits>
#include <set>

#include "methods/graphs.hpp"
#include "methods/grids.hpp"
#include "methods/wheels.hpp"
#include "random.hpp"

using namespace algo;

namespace {

std::size_t at(int node) { return static_cast<std::size_t>(node); }

Graph randomGraph(Random& random, int mostNodes, int mostEdges, std::int64_t low, std::int64_t high) {
    Graph graph;
    graph.nodes = random.integer(1, mostNodes);
    graph.directed = random.integer(0, 1) != 0;
    const int edges = random.integer(0, mostEdges);
    for (int i = 0; i < edges; ++i)
        graph.edges.push_back(
            {random.integer(1, graph.nodes), random.integer(1, graph.nodes), random.between(low, high)});
    return graph;
}

// Shortest lengths of walks with at most `edges` edges: the definition, edge by edge.
std::vector<std::optional<std::int64_t>> walks(const Graph& graph, int start, int edges) {
    std::vector<std::optional<std::int64_t>> best(at(graph.nodes) + 1);
    best[at(start)] = 0;
    for (int k = 0; k < edges; ++k) {
        const auto before = best;
        const auto use = [&](int from, int to, std::int64_t weight) {
            if (!before[at(from)]) return;
            const std::int64_t length = *before[at(from)] + weight;
            if (!best[at(to)] || length < *best[at(to)]) best[at(to)] = length;
        };
        for (const Edge& edge : graph.edges) {
            use(edge.from, edge.to, edge.weight);
            if (!graph.directed) use(edge.to, edge.from, edge.weight);
        }
    }
    return best;
}

// The smallest weight of an edge between two nodes.
std::optional<std::int64_t> cheapestEdge(const Graph& graph, int from, int to) {
    std::optional<std::int64_t> best;
    for (const Edge& edge : graph.edges)
        if ((edge.from == from && edge.to == to) || (!graph.directed && edge.from == to && edge.to == from))
            if (!best || edge.weight < *best) best = edge.weight;
    return best;
}

void checkNegativeCycle(const Graph& graph, const std::vector<int>& cycle) {
    ASSERT_FALSE(cycle.empty());
    std::int64_t sum = 0;
    for (std::size_t i = 0; i < cycle.size(); ++i) {
        const auto weight = cheapestEdge(graph, cycle[i], cycle[(i + 1) % cycle.size()]);
        ASSERT_TRUE(weight.has_value());
        sum += *weight;
    }
    EXPECT_LT(sum, 0);
    EXPECT_EQ(cycle[0], *std::min_element(cycle.begin(), cycle.end()));
    EXPECT_EQ(std::set<int>(cycle.begin(), cycle.end()).size(), cycle.size());
}

} // namespace

TEST(ShortestWays, BellmanFordAgreesWithAllWalks) {
    Random random(40);
    int cycles = 0;
    for (int i = 0; i < 4000; ++i) {
        const Graph graph = randomGraph(random, 6, 12, i % 2 == 0 ? -3 : -1, 9);
        const int start = random.integer(1, graph.nodes);
        const auto expected = walks(graph, start, graph.nodes - 1);
        const bool negative = walks(graph, start, graph.nodes) != expected;
        const Distances found = bellmanFord(graph, start);
        ASSERT_EQ(found.negativeCycle.empty(), !negative);
        if (negative) {
            ++cycles;
            checkNegativeCycle(graph, found.negativeCycle);
            continue;
        }
        for (int node = 1; node <= graph.nodes; ++node) {
            ASSERT_EQ(found.to[at(node)].has_value(), expected[at(node)].has_value());
            if (!found.to[at(node)]) continue;
            ASSERT_EQ(*found.to[at(node)], Wide(*expected[at(node)]));
            const std::vector<int> way = found.wayTo(node);
            ASSERT_EQ(way.front(), start);
            ASSERT_EQ(way.back(), node);
            std::int64_t length = 0;
            for (std::size_t k = 1; k < way.size(); ++k) length += *cheapestEdge(graph, way[k - 1], way[k]);
            ASSERT_EQ(*found.to[at(node)], Wide(length));
        }
    }
    EXPECT_GT(cycles, 300);
    EXPECT_LT(cycles, 3500);
}

TEST(ShortestWays, DijkstraAgreesWithAllWalks) {
    Random random(41);
    for (int i = 0; i < 3000; ++i) {
        const Graph graph = randomGraph(random, 7, 14, 0, 9);
        const int start = random.integer(1, graph.nodes);
        const auto expected = walks(graph, start, graph.nodes - 1);
        const Distances found = dijkstra(graph, start);
        for (int node = 1; node <= graph.nodes; ++node) {
            ASSERT_EQ(found.to[at(node)].has_value(), expected[at(node)].has_value());
            if (!found.to[at(node)]) continue;
            ASSERT_EQ(*found.to[at(node)], Wide(*expected[at(node)]));
            const std::vector<int> way = found.wayTo(node);
            ASSERT_EQ(way.front(), start);
            std::int64_t length = 0;
            for (std::size_t k = 1; k < way.size(); ++k) length += *cheapestEdge(graph, way[k - 1], way[k]);
            ASSERT_EQ(*found.to[at(node)], Wide(length));
        }
    }
}

TEST(ShortestWays, FloydWarshallAgreesWithAllWalks) {
    Random random(42);
    int cycles = 0;
    for (int i = 0; i < 2500; ++i) {
        const Graph graph = randomGraph(random, 6, 12, i % 2 == 0 ? -2 : 0, 9);
        bool negative = false;
        std::vector<std::vector<std::optional<std::int64_t>>> expected;
        for (int start = 1; start <= graph.nodes; ++start) {
            expected.push_back(walks(graph, start, graph.nodes - 1));
            negative = negative || walks(graph, start, graph.nodes) != expected.back();
        }
        const DistanceTable table = floydWarshall(graph);
        ASSERT_EQ(table.negativeCycle.empty(), !negative);
        if (negative) {
            ++cycles;
            checkNegativeCycle(graph, table.negativeCycle);
            continue;
        }
        for (int from = 1; from <= graph.nodes; ++from)
            for (int to = 1; to <= graph.nodes; ++to) {
                const auto distance = table.between(from, to);
                const auto wanted = expected[at(from) - 1][at(to)];
                ASSERT_EQ(distance.has_value(), wanted.has_value());
                if (wanted) {
                    ASSERT_EQ(*distance, Wide(*wanted));
                }
            }
    }
    EXPECT_GT(cycles, 200);
}

TEST(ShortestWays, SumsBeyond64Bits) {
    const std::int64_t large = std::numeric_limits<std::int64_t>::max();
    const Graph graph{4, true, {{1, 2, large}, {2, 3, large}, {3, 4, large}}};
    EXPECT_EQ(bellmanFord(graph, 1).to[4]->toString(), "27670116110564327421");
    EXPECT_EQ(dijkstra(graph, 1).to[4]->toString(), "27670116110564327421");
    EXPECT_EQ(floydWarshall(graph).between(1, 4)->toString(), "27670116110564327421");
    Graph negative = graph;
    for (Edge& edge : negative.edges) edge.weight = std::numeric_limits<std::int64_t>::min();
    EXPECT_EQ(bellmanFord(negative, 1).to[4]->toString(), "-27670116110564327424");
    // Large negative cycles would double the numbers in every round.
    Graph cycles;
    cycles.nodes = 150;
    cycles.directed = true;
    for (int from = 1; from <= 150; ++from)
        for (int to = 1; to <= 150; to += 7) cycles.edges.push_back({from, to, std::numeric_limits<std::int64_t>::min()});
    EXPECT_FALSE(floydWarshall(cycles).negativeCycle.empty());
    EXPECT_FALSE(bellmanFord(cycles, 1).negativeCycle.empty());
}

TEST(Traversal, AgreesWithTheRecursiveDefinition) {
    Random random(43);
    for (int i = 0; i < 3000; ++i) {
        const Graph graph = randomGraph(random, 8, 14, 1, 1);
        const int start = random.integer(1, graph.nodes);
        std::vector<std::vector<int>> neighbours(at(graph.nodes) + 1);
        for (const Edge& edge : graph.edges) {
            neighbours[at(edge.from)].push_back(edge.to);
            if (!graph.directed) neighbours[at(edge.to)].push_back(edge.from);
        }
        std::vector<bool> visited(at(graph.nodes) + 1, false);
        std::vector<int> expected;
        const std::function<void(int)> visit = [&](int node) {
            visited[at(node)] = true;
            expected.push_back(node);
            for (const int next : neighbours[at(node)])
                if (!visited[at(next)]) visit(next);
        };
        visit(start);
        ASSERT_EQ(depthFirstOrder(graph, start, false), expected);
        const auto distances = walks({graph.nodes, graph.directed, graph.edges}, start, graph.nodes - 1);
        const Breadth breadth = breadthFirst(graph, start, false);
        for (int node = 1; node <= graph.nodes; ++node)
            ASSERT_EQ(breadth.distance[at(node)], distances[at(node)] ? static_cast<int>(*distances[at(node)]) : -1);
        for (std::size_t k = 1; k < breadth.order.size(); ++k)
            ASSERT_LE(breadth.distance[at(breadth.order[k - 1])], breadth.distance[at(breadth.order[k])]);
        for (int node = 1; node <= graph.nodes; ++node)
            if (!visited[at(node)]) visit(node);
        ASSERT_EQ(depthFirstOrder(graph, start, true), expected);
        ASSERT_EQ(breadthFirst(graph, start, true).order.size(), at(graph.nodes));
    }
}

TEST(Bipartite, AgreesWithAllDivisions) {
    Random random(44);
    int odd = 0;
    for (int i = 0; i < 3000; ++i) {
        const Graph graph = randomGraph(random, 7, 8, 1, 1);
        bool possible = false;
        for (int choice = 0; choice < (1 << graph.nodes) && !possible; ++choice)
            possible = std::all_of(graph.edges.begin(), graph.edges.end(), [&](const Edge& edge) {
                return ((choice >> (edge.from - 1)) & 1) != ((choice >> (edge.to - 1)) & 1);
            });
        const Sides sides = divideIntoSides(graph);
        ASSERT_EQ(sides.oddCycle.empty(), possible);
        if (possible) {
            ASSERT_EQ(sides.first.size() + sides.second.size(), at(graph.nodes));
            const std::set<int> first(sides.first.begin(), sides.first.end());
            for (const Edge& edge : graph.edges) ASSERT_NE(first.count(edge.from), first.count(edge.to));
            // The smallest node of each part is on the first side.
            for (int node = 1; node <= graph.nodes; ++node) {
                const std::vector<int> part = depthFirstOrder({graph.nodes, false, graph.edges}, node, false);
                if (*std::min_element(part.begin(), part.end()) == node) {
                    ASSERT_EQ(first.count(node), 1u);
                }
            }
            continue;
        }
        ++odd;
        ASSERT_EQ(sides.oddCycle.size() % 2, 1u);
        ASSERT_EQ(std::set<int>(sides.oddCycle.begin(), sides.oddCycle.end()).size(), sides.oddCycle.size());
        const Graph both{graph.nodes, false, graph.edges};
        for (std::size_t k = 0; k < sides.oddCycle.size(); ++k)
            ASSERT_TRUE(cheapestEdge(both, sides.oddCycle[k], sides.oddCycle[(k + 1) % sides.oddCycle.size()]));
    }
    EXPECT_GT(odd, 300);
}

TEST(Components, AgreeWithMutualReachability) {
    Random random(45);
    for (int i = 0; i < 3000; ++i) {
        Graph graph = randomGraph(random, 8, 14, 1, 1);
        graph.directed = true;
        std::vector<std::set<int>> reach(at(graph.nodes) + 1);
        for (int node = 1; node <= graph.nodes; ++node) {
            const std::vector<int> order = depthFirstOrder(graph, node, false);
            reach[at(node)] = {order.begin(), order.end()};
        }
        std::vector<std::vector<int>> expected;
        std::set<int> done;
        for (int node = 1; node <= graph.nodes; ++node) {
            if (done.count(node) != 0) continue;
            expected.emplace_back();
            for (const int other : reach[at(node)])
                if (reach[at(other)].count(node) != 0) {
                    expected.back().push_back(other);
                    done.insert(other);
                }
        }
        ASSERT_EQ(strongComponents(graph), expected);
    }
}

TEST(Centroid, AgreesWithRemovingEachNode) {
    Random random(46);
    for (int i = 0; i < 2000; ++i) {
        Graph tree;
        tree.nodes = random.integer(1, 12);
        for (int node = 2; node <= tree.nodes; ++node) {
            const int other = random.integer(1, node - 1);
            if (random.integer(0, 1) != 0) tree.edges.push_back({node, other});
            else tree.edges.push_back({other, node});
        }
        std::vector<int> expected;
        for (int removed = 1; removed <= tree.nodes; ++removed) {
            Graph rest{tree.nodes, false, {}};
            for (const Edge& edge : tree.edges)
                if (edge.from != removed && edge.to != removed) rest.edges.push_back(edge);
            std::size_t largest = 0;
            for (int node = 1; node <= tree.nodes; ++node)
                if (node != removed) largest = std::max(largest, depthFirstOrder(rest, node, false).size());
            if (2 * largest <= at(tree.nodes)) expected.push_back(removed);
        }
        const Centroids found = centroids(tree);
        ASSERT_TRUE(found.problem.empty());
        ASSERT_EQ(found.nodes, expected);
    }
    EXPECT_NE(centroids({4, false, {{1, 2}, {2, 1}, {3, 4}}}).problem.find("closes a cycle"), std::string::npos);
    EXPECT_NE(centroids({3, false, {{1, 2}, {2, 2}}}).problem.find("node 3 is not connected"), std::string::npos);
}

TEST(Graphs, LongPaths) {
    constexpr int n = 200000;
    Graph path;
    path.nodes = n;
    path.directed = true;
    for (int node = n - 1; node >= 1; --node) path.edges.push_back({node, node + 1, 1}); // against the direction
    EXPECT_EQ(depthFirstOrder(path, 1, false).size(), at(n));
    EXPECT_EQ(breadthFirst(path, 1, false).distance.back(), n - 1);
    EXPECT_EQ(*bellmanFord(path, 1).to[at(n)], Wide(n - 1));
    EXPECT_EQ(*dijkstra(path, 1).to[at(n)], Wide(n - 1));
    EXPECT_EQ(strongComponents(path).size(), at(n));
    EXPECT_EQ(divideIntoSides(path).first.size(), at(n / 2));
    EXPECT_EQ(centroids(path).nodes, (std::vector<int>{n / 2, n / 2 + 1}));
    path.edges.push_back({n, 1, 0});
    EXPECT_EQ(strongComponents(path).size(), 1u);
}

// -- Grids -------------------------------------------------------------------------------

namespace {

Board randomBoard(Random& random, std::size_t side, int kinds) {
    Board board;
    board.rows = random.size(1, side);
    board.columns = random.size(1, side);
    for (std::size_t i = 0; i < board.rows * board.columns; ++i)
        board.cells.push_back(static_cast<char>(random.integer(0, kinds)));
    return board;
}

// Distances from all cells that `begin` accepts, over cells that `free` accepts, by going over
// the whole grid until nothing changes.
template <typename Begin, typename Free>
std::vector<int> gridDistances(const Board& board, Begin begin, Free free) {
    std::vector<int> distance(board.cells.size(), -1);
    for (std::size_t i = 0; i < distance.size(); ++i)
        if (begin(i)) distance[i] = 0;
    for (bool changed = true; changed;) {
        changed = false;
        for (std::size_t r = 0; r < board.rows; ++r)
            for (std::size_t c = 0; c < board.columns; ++c) {
                const std::size_t cell = r * board.columns + c;
                if (!free(cell)) continue;
                const auto look = [&](std::size_t other) {
                    if (distance[other] < 0 || (distance[cell] >= 0 && distance[cell] <= distance[other] + 1)) return;
                    distance[cell] = distance[other] + 1;
                    changed = true;
                };
                if (r > 0) look(cell - board.columns);
                if (r + 1 < board.rows) look(cell + board.columns);
                if (c > 0) look(cell - 1);
                if (c + 1 < board.columns) look(cell + 1);
            }
    }
    return distance;
}

} // namespace

TEST(Rotting, AgreesWithDistances) {
    Random random(47);
    int solved = 0;
    for (int i = 0; i < 3000; ++i) {
        const Board board = randomBoard(random, 5, 2);
        const auto distance = gridDistances(
            board, [&](std::size_t cell) { return board.cells[cell] == 2; },
            [&](std::size_t cell) { return board.cells[cell] == 1; });
        int last = 0;
        bool allRot = true;
        for (std::size_t cell = 0; cell < board.cells.size(); ++cell) {
            if (board.cells[cell] != 1) continue;
            allRot = allRot && distance[cell] >= 0;
            last = std::max(last, distance[cell]);
        }
        const std::optional<std::size_t> minutes = minutesToRot(board);
        ASSERT_EQ(minutes.has_value(), allRot);
        if (!allRot) continue;
        ASSERT_EQ(*minutes, static_cast<std::size_t>(last));
        ++solved;
    }
    EXPECT_GT(solved, 300);
}

TEST(GridPath, AgreesWithDistances) {
    Random random(48);
    int found = 0;
    for (int i = 0; i < 4000; ++i) {
        Board board = randomBoard(random, 7, 2);
        for (char& cell : board.cells) cell = cell == 2 ? 1 : 0; // a third is blocked
        const Place start{random.size(0, board.rows - 1), random.size(0, board.columns - 1)};
        const Place goal{random.size(0, board.rows - 1), random.size(0, board.columns - 1)};
        board.cells[board.index(start)] = board.cells[board.index(goal)] = 0;
        const auto distance = gridDistances(
            board, [&](std::size_t cell) { return cell == board.index(start); },
            [&](std::size_t cell) { return board.cells[cell] == 0; });
        const GridWay result = shortestWay(board, start, goal);
        ASSERT_EQ(result.way.empty(), distance[board.index(goal)] < 0);
        if (result.way.empty()) continue;
        ++found;
        ASSERT_EQ(result.way.size(), static_cast<std::size_t>(distance[board.index(goal)]) + 1);
        ASSERT_TRUE(result.way.front() == start && result.way.back() == goal);
        for (std::size_t k = 0; k < result.way.size(); ++k) {
            ASSERT_EQ(board.cells[board.index(result.way[k])], 0);
            ASSERT_NE(result.looked[board.index(result.way[k])], 0);
            // Each cell of the way is one move from the last one: its distance grows by one.
            ASSERT_EQ(distance[board.index(result.way[k])], static_cast<int>(k));
        }
    }
    EXPECT_GT(found, 1000);
}

// -- Wheels ------------------------------------------------------------------------------

namespace {

int pressesByBreadth(const WheelsPuzzle& puzzle) {
    const auto digits = [](int c) { return std::array<int, 4>{c / 1000, c / 100 % 10, c / 10 % 10, c % 10}; };
    std::vector<int> distance(10000, -1);
    if (puzzle.forbidden[static_cast<std::size_t>(puzzle.start)]) return -1;
    distance[static_cast<std::size_t>(puzzle.start)] = 0;
    std::vector<int> queue{puzzle.start};
    for (std::size_t front = 0; front < queue.size(); ++front)
        for (std::size_t wheel = 0; wheel < 4; ++wheel)
            for (const int step : {1, 9}) {
                auto next = digits(queue[front]);
                next[wheel] = (next[wheel] + step) % 10;
                const int number = next[0] * 1000 + next[1] * 100 + next[2] * 10 + next[3];
                int& known = distance[static_cast<std::size_t>(number)];
                if (known >= 0 || puzzle.forbidden[static_cast<std::size_t>(number)]) continue;
                known = distance[static_cast<std::size_t>(queue[front])] + 1;
                queue.push_back(number);
            }
    return distance[static_cast<std::size_t>(puzzle.target)];
}

int presses(Combination start, Combination target, const std::vector<Combination>& forbidden) {
    WheelsPuzzle puzzle;
    puzzle.start = start;
    puzzle.target = target;
    for (const Combination c : forbidden) puzzle.forbidden.set(static_cast<std::size_t>(c));
    return static_cast<int>(solveWheels(puzzle).size()) - 1;
}

} // namespace

TEST(Wheels, KnownPuzzles) {
    EXPECT_EQ(presses(1234, 1234, {}), 0);
    EXPECT_EQ(presses(99, 110, {}), 4);
    EXPECT_EQ(presses(0, 3, {1}), 5);
    EXPECT_EQ(presses(7777, 2222, {}), 20);
    EXPECT_EQ(presses(986, 9070, {9079}), 7);
    EXPECT_EQ(presses(3000, 0, {1000, 100, 900, 10, 90, 1, 9}), 7);
    EXPECT_EQ(presses(3000, 0, {1000, 9000, 100, 900, 10, 90, 1, 9}), -1);
    EXPECT_EQ(presses(4711, 4713, {4712, 4711}), -1);
    EXPECT_EQ(presses(5, 5, {5}), -1);
}

TEST(Wheels, AgreeWithBreadthFirstSearch) {
    Random random(49);
    int unreachable = 0;
    for (int i = 0; i < 700; ++i) {
        WheelsPuzzle puzzle;
        puzzle.start = random.integer(0, 9999);
        puzzle.target = random.integer(0, 9999);
        const int percent = i % 10 * 9; // up to 81 % of all combinations
        for (std::size_t c = 0; c < 10000; ++c) puzzle.forbidden[c] = random.integer(0, 99) < percent;
        if (i % 7 != 0) {
            puzzle.forbidden.reset(static_cast<std::size_t>(puzzle.start));
            puzzle.forbidden.reset(static_cast<std::size_t>(puzzle.target));
        }
        int done = 0;
        const auto way = solveWheels(puzzle, [&](const WheelsProgress& now) {
            ASSERT_EQ(now.done, ++done);
            ASSERT_GE(now.waiting, 0);
        });
        ASSERT_EQ(static_cast<int>(way.size()) - 1, pressesByBreadth(puzzle));
        if (way.empty()) {
            ++unreachable;
            continue;
        }
        ASSERT_EQ(way.front(), puzzle.start);
        ASSERT_EQ(way.back(), puzzle.target);
        for (std::size_t k = 0; k < way.size(); ++k) {
            ASSERT_FALSE(puzzle.forbidden[static_cast<std::size_t>(way[k])]);
            if (k > 0) {
                ASSERT_EQ(pressesWithoutObstacles(way[k - 1], way[k]), 1);
            }
        }
    }
    EXPECT_GT(unreachable, 50);
    EXPECT_LT(unreachable, 500);
}

TEST(Wheels, Notation) {
    Combination c = 0;
    EXPECT_TRUE(parseCombination("0099", c));
    EXPECT_EQ(c, 99);
    EXPECT_EQ(combinationText(7), "0007");
    for (const char* text : {"", "123", "12345", "12a4", "-123", " 123"}) EXPECT_FALSE(parseCombination(text, c)) << text;
    EXPECT_EQ(turned(9, 3, 1), 0);
    EXPECT_EQ(turned(0, 0, -1), 9000);
    EXPECT_EQ(turned(1999, 1, 1), 1099);
}
