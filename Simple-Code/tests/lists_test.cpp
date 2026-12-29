// The problems on lists, the searches and the sorts, compared with simple methods.
#include <gtest/gtest.h>

#include <algorithm>
#include <functional>
#include <limits>
#include <map>
#include <set>

#include "methods/limit.hpp"
#include "methods/lists.hpp"
#include "methods/sorting.hpp"
#include "random.hpp"

using namespace algo;

namespace {

constexpr std::int64_t kMin = std::numeric_limits<std::int64_t>::min();
constexpr std::int64_t kMax = std::numeric_limits<std::int64_t>::max();
constexpr std::uint64_t kMemory = std::uint64_t{1} << 28;

} // namespace

TEST(MinJumps, AgreesWithBreadthFirstSearch) {
    Random random(20);
    int unsolvable = 0;
    for (int i = 0; i < 3000; ++i) {
        const List jumps = random.list(random.size(1, 10), 0, 3);
        std::vector<int> distance(jumps.size(), -1);
        distance[0] = 0;
        std::vector<std::size_t> queue{0};
        for (std::size_t front = 0; front < queue.size(); ++front)
            for (std::size_t to = queue[front] + 1;
                 to < jumps.size() && to <= queue[front] + static_cast<std::size_t>(jumps[queue[front]]); ++to)
                if (distance[to] < 0) {
                    distance[to] = distance[queue[front]] + 1;
                    queue.push_back(to);
                }
        const auto way = fewestJumps(jumps);
        ASSERT_EQ(way.has_value(), distance.back() >= 0);
        if (!way) {
            ++unsolvable;
            continue;
        }
        ASSERT_EQ(way->size(), static_cast<std::size_t>(distance.back()) + 1);
        ASSERT_EQ(way->front(), 0u);
        ASSERT_EQ(way->back(), jumps.size() - 1);
        for (std::size_t k = 1; k < way->size(); ++k) {
            ASSERT_GT((*way)[k], (*way)[k - 1]);
            ASSERT_LE((*way)[k] - (*way)[k - 1], static_cast<std::size_t>(jumps[(*way)[k - 1]]));
        }
    }
    EXPECT_GT(unsolvable, 100);
    EXPECT_EQ(fewestJumps({kMax, 0, 0})->size(), 2u);
    EXPECT_EQ(fewestJumps({0})->size(), 1u);
}

TEST(MaxSubarray, AgreesWithAllParts) {
    Random random(21);
    for (int i = 0; i < 3000; ++i) {
        const List list = random.list(random.size(1, 10), -4, 4);
        std::int64_t best = kMin;
        std::size_t first = 0;
        std::size_t last = 0;
        for (std::size_t from = 0; from < list.size(); ++from) {
            std::int64_t sum = 0;
            for (std::size_t to = from; to < list.size(); ++to) {
                sum += list[to];
                if (sum > best) best = sum, first = from, last = to; // first beginning, then shortest
            }
        }
        const Part part = largestPart(list);
        ASSERT_EQ(part.sum, Wide(best));
        ASSERT_EQ(part.first, first);
        ASSERT_EQ(part.last, last);
    }
    EXPECT_EQ(largestPart({kMax, kMax, kMax}).sum.toString(), "27670116110564327421");
    EXPECT_EQ(largestPart({kMin}).sum.toString(), "-9223372036854775808");
}

TEST(WindowMax, AgreesWithLookingAtEachWindow) {
    Random random(22);
    for (int i = 0; i < 3000; ++i) {
        const List list = random.list(random.size(1, 12), -3, 3);
        const std::size_t width = random.size(1, list.size());
        List expected;
        for (std::size_t from = 0; from + width <= list.size(); ++from)
            expected.push_back(*std::max_element(list.begin() + static_cast<std::ptrdiff_t>(from),
                                                 list.begin() + static_cast<std::ptrdiff_t>(from + width)));
        ASSERT_EQ(windowMaxima(list, width), expected);
    }
}

TEST(Inversions, AgreeWithAllPairs) {
    Random random(23);
    for (int i = 0; i < 3000; ++i) {
        List list = random.list(random.size(0, 12), -3, 3);
        std::uint64_t expected = 0;
        for (std::size_t a = 0; a < list.size(); ++a)
            for (std::size_t b = a + 1; b < list.size(); ++b) expected += list[a] > list[b] ? 1 : 0;
        List sorted = list;
        std::sort(sorted.begin(), sorted.end());
        ASSERT_EQ(countInversions(list), expected);
        ASSERT_EQ(list, sorted);
    }
    List descending(200000);
    for (std::size_t i = 0; i < descending.size(); ++i) descending[i] = -static_cast<std::int64_t>(i);
    EXPECT_EQ(countInversions(descending), 19999900000u);
}

TEST(Ropes, AgreeWithAllOrders) {
    Random random(24);
    const std::function<std::int64_t(List)> cheapest = [&](List ropes) -> std::int64_t {
        if (ropes.size() < 2) return 0;
        std::int64_t best = kMax;
        for (std::size_t a = 0; a < ropes.size(); ++a)
            for (std::size_t b = a + 1; b < ropes.size(); ++b) {
                List rest = ropes;
                rest[a] += rest[b];
                const std::int64_t joined = rest[a];
                rest.erase(rest.begin() + static_cast<std::ptrdiff_t>(b));
                best = std::min(best, joined + cheapest(rest));
            }
        return best;
    };
    for (int i = 0; i < 1000; ++i) {
        const List ropes = random.list(random.size(0, 5), 0, 9);
        ASSERT_EQ(joinRopes(ropes), Wide(cheapest(ropes)));
    }
    EXPECT_EQ(joinRopes({kMax, kMax, kMax}).toString(), "46116860184273879035");
}

TEST(Balance, AgreesWithTryingAllRounds) {
    // In a round every machine passes 0 or 1 item to each side, if it has them at that moment.
    const auto next = [](const List& state) {
        std::set<List> results;
        const std::size_t choices = std::size_t{1} << (2 * state.size());
        for (std::size_t choice = 0; choice < choices; ++choice) {
            List after = state;
            bool good = true;
            for (std::size_t m = 0; m < state.size() && good; ++m) {
                const bool left = ((choice >> (2 * m)) & 1u) != 0;
                const bool right = ((choice >> (2 * m + 1)) & 1u) != 0;
                if ((left && m == 0) || (right && m + 1 == state.size()) || state[m] < (left ? 1 : 0) + (right ? 1 : 0)) {
                    good = false;
                    break;
                }
                after[m] -= (left ? 1 : 0) + (right ? 1 : 0);
                if (left) ++after[m - 1];
                if (right) ++after[m + 1];
            }
            if (good) results.insert(after);
        }
        return results;
    };
    Random random(25);
    int solved = 0;
    for (int i = 0; i < 1000; ++i) {
        List items = random.list(random.size(1, 4), 0, 4);
        std::int64_t sum = 0;
        for (const std::int64_t count : items) sum += count;
        const std::int64_t size = static_cast<std::int64_t>(items.size());
        const auto rounds = roundsToBalance(items);
        ASSERT_EQ(rounds.has_value(), sum % size == 0);
        if (!rounds) continue;
        ++solved;
        const List goal(items.size(), sum / size);
        std::set<List> seen{items};
        std::set<List> layer{items};
        std::int64_t count = 0;
        while (layer.count(goal) == 0) {
            std::set<List> following;
            for (const List& state : layer)
                for (const List& after : next(state))
                    if (seen.insert(after).second) following.insert(after);
            layer = std::move(following);
            ++count;
        }
        ASSERT_EQ(*rounds, Wide(count)) << ::testing::PrintToString(items);
    }
    EXPECT_GT(solved, 300);
    EXPECT_EQ(roundsToBalance({kMax, kMax, kMax}), Wide(0));
    EXPECT_EQ(roundsToBalance({}), Wide(0));
}

TEST(Refuel, AgreesWithAllSelections) {
    Random random(26);
    int solved = 0;
    for (int i = 0; i < 3000; ++i) {
        const std::int64_t distance = random.between(0, 30);
        const std::int64_t fuel = random.between(0, 12);
        std::vector<Stop> stops(random.size(0, 7));
        for (Stop& stop : stops) stop = {random.between(0, 35), random.between(0, 10)};

        // Can one get to the destination with exactly the stops of this selection?
        const auto works = [&](std::size_t selection) {
            std::vector<Stop> chosen;
            for (std::size_t k = 0; k < stops.size(); ++k)
                if (((selection >> k) & 1u) != 0) chosen.push_back(stops[k]);
            std::sort(chosen.begin(), chosen.end(), [](const Stop& a, const Stop& b) { return a.position < b.position; });
            std::int64_t reach = fuel;
            for (const Stop& stop : chosen) {
                if (stop.position > reach) return false;
                reach += stop.amount;
            }
            return reach >= distance;
        };
        int fewest = -1;
        for (std::size_t selection = 0; selection < (std::size_t{1} << stops.size()); ++selection) {
            int size = 0;
            for (std::size_t k = 0; k < stops.size(); ++k) size += static_cast<int>((selection >> k) & 1u);
            if ((fewest < 0 || size < fewest) && works(selection)) fewest = size;
        }
        const auto used = fewestStops(distance, fuel, stops);
        ASSERT_EQ(used.has_value(), fewest >= 0);
        if (!used) continue;
        ++solved;
        ASSERT_EQ(used->size(), static_cast<std::size_t>(fewest));
        // The positions belong to a selection that works.
        bool found = false;
        for (std::size_t selection = 0; selection < (std::size_t{1} << stops.size()) && !found; ++selection) {
            std::vector<std::int64_t> positions;
            for (std::size_t k = 0; k < stops.size(); ++k)
                if (((selection >> k) & 1u) != 0) positions.push_back(stops[k].position);
            std::sort(positions.begin(), positions.end());
            found = positions == *used && works(selection);
        }
        ASSERT_TRUE(found);
    }
    EXPECT_GT(solved, 500);
    EXPECT_LT(solved, 2900);
    EXPECT_EQ(fewestStops(kMax, kMax - 1, {{0, kMax}})->size(), 1u); // the sum has more than 64 bits
}

TEST(Knapsack, BothMethodsAgreeWithAllSelections) {
    Random random(27);
    int searched = 0;
    int tables = 0;
    for (int i = 0; i < 3000; ++i) {
        std::vector<Item> items(random.size(0, 10));
        // Large weights make the search necessary, small ones the table.
        const std::int64_t scale = i % 2 == 0 ? 1 : 1000000000000;
        for (Item& item : items) item = {random.between(0, 9) * scale + (i % 2 == 0 ? 0 : random.between(0, 9)), random.between(0, 9)};
        const std::int64_t capacity = random.between(0, 25) * scale;
        std::int64_t best = 0;
        for (std::size_t selection = 0; selection < (std::size_t{1} << items.size()); ++selection) {
            std::int64_t weight = 0;
            std::int64_t value = 0;
            for (std::size_t k = 0; k < items.size(); ++k)
                if (((selection >> k) & 1u) != 0) weight += items[k].weight, value += items[k].value;
            if (weight <= capacity) best = std::max(best, value);
        }
        const PackingMethod method = planPacking(items, capacity, kMemory).method;
        searched += method == PackingMethod::Search ? 1 : 0;
        tables += method == PackingMethod::Table ? 1 : 0;
        const Packing packing = packItems(items, capacity, kMemory);
        ASSERT_EQ(packing.value, Wide(best));
        std::int64_t weight = 0;
        std::int64_t value = 0;
        for (std::size_t k = 0; k < packing.items.size(); ++k) {
            ASSERT_LT(packing.items[k], items.size());
            if (k > 0) {
                ASSERT_LT(packing.items[k - 1], packing.items[k]);
            }
            weight += items[packing.items[k]].weight;
            value += items[packing.items[k]].value;
        }
        ASSERT_LE(weight, capacity);
        ASSERT_EQ(value, best);
    }
    EXPECT_GT(searched, 500);
    EXPECT_GT(tables, 100);
}

TEST(Knapsack, TableAndSearchAgreeOnLargerTasks) {
    Random random(28);
    for (int i = 0; i < 40; ++i) {
        std::vector<Item> small(30);
        for (Item& item : small) item = {random.between(0, 40), random.between(0, 1000)};
        std::vector<Item> large = small; // the same task with a factor
        for (Item& item : large) item.weight *= 10000000000;
        const std::int64_t capacity = random.between(50, 300);
        ASSERT_EQ(planPacking(small, capacity, kMemory).method, PackingMethod::Table);
        ASSERT_EQ(planPacking(large, capacity * 10000000000, kMemory).method, PackingMethod::Search);
        ASSERT_EQ(packItems(small, capacity, kMemory).value, packItems(large, capacity * 10000000000, kMemory).value);
    }
}

TEST(Knapsack, Limits) {
    Random random(29);
    std::vector<Item> items(500);
    for (Item& item : items) item = {random.between(1, 1000000000000), random.between(1, 1000000000000)};
    EXPECT_THROW(packItems(items, 100000000000000, kMemory), LimitError);
    EXPECT_EQ(packItems({{kMax, kMax}, {0, kMax}}, kMax, kMemory).value.toString(), "18446744073709551614");
    EXPECT_EQ(packItems({{kMax, 5}, {kMax, 7}, {1, 1}}, kMax, kMemory).value.toString(), "7");
}

TEST(SearchTreeAncestor, AgreesWithABuiltTree) {
    struct Node {
        std::int64_t value;
        int left = -1, right = -1;
    };
    Random random(30);
    for (int i = 0; i < 3000; ++i) {
        const List inserted = random.list(random.size(1, 12), -9, 9);
        std::vector<Node> tree{{inserted[0]}};
        for (const std::int64_t value : inserted) {
            int at = 0;
            while (tree[static_cast<std::size_t>(at)].value != value) {
                Node& node = tree[static_cast<std::size_t>(at)];
                int& child = value < node.value ? node.left : node.right;
                if (child < 0) {
                    child = static_cast<int>(tree.size());
                    at = child;
                    tree.push_back({value});
                } else {
                    at = child;
                }
            }
        }
        const auto wayTo = [&](std::int64_t value) {
            List way;
            for (int at = 0;;) {
                const Node& node = tree[static_cast<std::size_t>(at)];
                way.push_back(node.value);
                if (node.value == value) return way;
                at = value < node.value ? node.left : node.right;
            }
        };
        const std::int64_t a = inserted[random.size(0, inserted.size() - 1)];
        const std::int64_t b = inserted[random.size(0, inserted.size() - 1)];
        const List wayA = wayTo(a);
        const List wayB = wayTo(b);
        std::size_t common = 0;
        while (common < wayA.size() && common < wayB.size() && wayA[common] == wayB[common]) ++common;
        ASSERT_EQ(commonAncestorInSearchTree(inserted, a, b), wayA[common - 1]);
    }
}

TEST(Searching, AllMethodsFindTheFirstPosition) {
    Random random(31);
    for (int i = 0; i < 4000; ++i) {
        List list = random.list(random.size(0, 14), -4, 4);
        const std::int64_t value = random.between(-5, 5);
        std::vector<std::size_t> expected;
        for (std::size_t k = 0; k < list.size(); ++k)
            if (list[k] == value) expected.push_back(k);
        ASSERT_EQ(findAll(list, value), expected);
        const auto first = expected.empty() ? std::nullopt : std::optional<std::size_t>(expected[0]);
        ASSERT_EQ(linearSearch(list, value), first);
        std::sort(list.begin(), list.end());
        const auto sorted = linearSearch(list, value);
        ASSERT_EQ(binarySearch(list, value), sorted);
        ASSERT_EQ(jumpSearch(list, value), sorted);
    }
}

TEST(Searching, NumberOfComparisons) {
    List list(1000000);
    for (std::size_t i = 0; i < list.size(); ++i) list[i] = static_cast<std::int64_t>(2 * i);
    int looks = 0;
    const Steps count([&](const std::string&) { ++looks; });
    EXPECT_EQ(binarySearch(list, 1234566, count), 617283u);
    EXPECT_LE(looks, 20);
    looks = 0;
    EXPECT_EQ(jumpSearch(list, 1999998, count), 999999u);
    EXPECT_LE(looks, 2002);
}

TEST(MatrixSearch, AgreesWithLookingEverywhere) {
    Random random(32);
    for (int i = 0; i < 3000; ++i) {
        Matrix matrix;
        matrix.rows = random.size(0, 5);
        matrix.columns = random.size(0, 5);
        matrix.cells.resize(matrix.rows * matrix.columns);
        for (std::size_t r = 0; r < matrix.rows; ++r)
            for (std::size_t c = 0; c < matrix.columns; ++c) {
                std::int64_t least = -5;
                if (r > 0) least = std::max(least, matrix.at(r - 1, c));
                if (c > 0) least = std::max(least, matrix.at(r, c - 1));
                matrix.cells[r * matrix.columns + c] = least + random.between(0, 2);
            }
        ASSERT_FALSE(firstUnsortedCell(matrix).has_value());
        const std::int64_t value = random.between(-6, 8);
        std::size_t looks = 0;
        const auto cell = searchMatrix(matrix, value, Steps([&](const std::string&) { ++looks; }));
        ASSERT_EQ(cell.has_value(), std::count(matrix.cells.begin(), matrix.cells.end(), value) > 0);
        if (cell) {
            ASSERT_EQ(matrix.at(cell->row, cell->column), value);
        }
        ASSERT_LE(looks, matrix.rows + matrix.columns);
        if (matrix.rows > 0 && matrix.columns > 0) {
            ASSERT_LE(looks, matrix.rows + matrix.columns - 1);
        }
    }
    const auto place = firstUnsortedCell({2, 2, {1, 2, 0, 3}});
    ASSERT_TRUE(place.has_value());
    EXPECT_EQ(place->row, 1u);
    EXPECT_EQ(place->column, 0u);
}

// -- Sorting -----------------------------------------------------------------------------

namespace {

using SortFunction = std::function<void(List&, Order&)>;

const std::map<std::string, SortFunction>& sorts() {
    static const std::map<std::string, SortFunction> all{
        {"bubble", [](List& list, Order& order) { bubbleSort(list, order); }},
        {"selection", [](List& list, Order& order) { selectionSort(list, order); }},
        {"insertion", [](List& list, Order& order) { insertionSort(list, order); }},
        {"merge", [](List& list, Order& order) { mergeSort(list, order); }},
        {"quick", [](List& list, Order& order) { quickSort(list, order); }},
        {"heap", [](List& list, Order& order) { heapSort(list, order); }},
        {"counting", [](List& list, Order& order) { countingSort(list, order, kMemory); }}};
    return all;
}

} // namespace

TEST(Sorting, AllMethodsGiveTheSameResult) {
    Random random(33);
    for (const auto& [name, sort] : sorts()) {
        for (int i = 0; i < 2000; ++i) {
            List list = random.list(random.size(0, 20), i % 2 == 0 ? -3 : -100000, i % 2 == 0 ? 3 : 100000);
            if (i % 5 == 0) std::sort(list.begin(), list.end());
            if (i % 7 == 0) std::sort(list.rbegin(), list.rend());
            List expected = list;
            std::sort(expected.begin(), expected.end());
            if (i % 3 == 0) std::reverse(expected.begin(), expected.end());
            Order order(i % 3 == 0);
            sort(list, order);
            ASSERT_EQ(list, expected) << name;
        }
        if (name == "counting") continue;
        List extremes{kMax, 0, kMin, -1, kMax, kMin, 1};
        Order order;
        sort(extremes, order);
        EXPECT_EQ(extremes, (List{kMin, kMin, -1, 0, 1, kMax, kMax})) << name;
    }
}

TEST(Sorting, CountingAtTheEndsOfTheRange) {
    Order order;
    List low{kMin + 2, kMin, kMin + 1};
    countingSort(low, order, kMemory);
    EXPECT_EQ(low, (List{kMin, kMin + 1, kMin + 2}));
    List high{kMax, kMax - 3};
    countingSort(high, order, kMemory);
    EXPECT_EQ(high, (List{kMax - 3, kMax}));
    List wide{kMin, kMax};
    EXPECT_THROW(countingSort(wide, order, kMemory), LimitError);
    EXPECT_EQ(wide, (List{kMin, kMax}));
}

TEST(Sorting, TheCountersShowTheDifferences) {
    constexpr std::uint64_t n = 1000;
    List sorted(n);
    for (std::size_t i = 0; i < n; ++i) sorted[i] = static_cast<std::int64_t>(i);
    const auto comparisons = [&](const std::string& name, List list) {
        Order order;
        sorts().at(name)(list, order);
        return order.comparisons();
    };
    EXPECT_EQ(comparisons("bubble", sorted), n - 1);
    EXPECT_EQ(comparisons("insertion", sorted), n - 1);
    EXPECT_EQ(comparisons("selection", sorted), n * (n - 1) / 2);
    EXPECT_EQ(comparisons("counting", sorted), 0u);
    const List reversed(sorted.rbegin(), sorted.rend());
    EXPECT_EQ(comparisons("bubble", reversed), n * (n - 1) / 2);
    for (const List& list : {sorted, reversed, List(n, 7)}) {
        EXPECT_LT(comparisons("quick", list), 40 * n);
        EXPECT_LT(comparisons("merge", list), 11 * n);
        EXPECT_LT(comparisons("heap", list), 25 * n);
    }
    Order order;
    List nothing{1, 2, 3};
    selectionSort(nothing, order);
    EXPECT_EQ(order.moves(), 0u);
}

TEST(Sorting, OneMillionNumbers) {
    constexpr std::size_t n = 1000000;
    List ascending(n);
    for (std::size_t i = 0; i < n; ++i) ascending[i] = static_cast<std::int64_t>(i);
    for (const std::string name : {"merge", "quick", "heap", "counting"}) {
        for (List list : {ascending, List(ascending.rbegin(), ascending.rend()), List(n, 3)}) {
            Order order;
            sorts().at(name)(list, order);
            ASSERT_TRUE(std::is_sorted(list.begin(), list.end())) << name;
            ASSERT_LT(order.comparisons(), 100 * n) << name;
        }
    }
}
