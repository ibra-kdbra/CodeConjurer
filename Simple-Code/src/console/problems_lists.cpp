// Commands for the problems on lists.
#include <algorithm>

#include "console/memory_guard.hpp"
#include "console/problem.hpp"
#include "methods/limit.hpp"
#include "methods/lists.hpp"
#include "methods/sorting.hpp"

namespace algo {
namespace {

void runMinJumps(Call& call) {
    const List jumps = call.input.list("numbers", kNotNegative);
    if (jumps.empty()) throw InputError("the list is empty, so there is no first position");
    const auto way = fewestJumps(jumps, call.steps);
    if (!way) return call.answer.none();
    call.answer.result(static_cast<std::uint64_t>(way->size() - 1));
    call.answer.detail("positions", std::vector<std::uint64_t>(way->begin(), way->end()));
}

void runMaxSubarray(Call& call) {
    const List list = call.input.list("numbers");
    if (list.empty()) throw InputError("the list is empty, so it has no part");
    const Part part = largestPart(list, call.steps);
    call.answer.result(part.sum);
    call.answer.detail("positions",
                       std::vector<std::uint64_t>{std::uint64_t{part.first}, std::uint64_t{part.last}});
}

void runWindowMax(Call& call) {
    std::int64_t count = -1;
    if (call.input.counted()) count = call.input.number("the number of values", kNotNegative);
    const std::int64_t width = call.input.number("the width of the window", {1, kNotNegative.largest});
    const List list = call.input.groups(count, 1, "values", {Limits{}});
    if (static_cast<std::uint64_t>(width) > list.size())
        throw InputError("the window has the width " + std::to_string(width) + ", but there are only " +
                         std::to_string(list.size()) + " values");
    call.answer.result(windowMaxima(list, static_cast<std::size_t>(width), call.steps));
}

void runInversions(Call& call) {
    List list = call.input.list("numbers");
    call.answer.result(countInversions(list, call.steps));
    call.answer.detail("sorted", list);
}

void runRopes(Call& call) { call.answer.result(joinRopes(call.input.list("lengths", kNotNegative), call.steps)); }

void runBalance(Call& call) {
    const auto rounds = roundsToBalance(call.input.list("machines", kNotNegative), call.steps);
    if (!rounds) return call.answer.none();
    call.answer.result(*rounds);
}

void runRefuel(Call& call) {
    const std::int64_t distance = call.input.number("the distance", kNotNegative);
    const std::int64_t fuel = call.input.number("the fuel at the start", kNotNegative);
    const std::int64_t count = call.input.counted() ? call.input.number("the number of stops", kNotNegative) : -1;
    const List numbers = call.input.groups(count, 2, "stops", {kNotNegative, kNotNegative});
    std::vector<Stop> stops;
    for (std::size_t i = 0; i < numbers.size(); i += 2) stops.push_back({numbers[i], numbers[i + 1]});
    const auto used = fewestStops(distance, fuel, std::move(stops), call.steps);
    if (!used) return call.answer.none();
    call.answer.result(static_cast<std::uint64_t>(used->size()));
    call.answer.detail("positions", *used);
}

void runKnapsack(Call& call) {
    const std::int64_t count = call.input.counted() ? call.input.number("the number of items", {0, 1000000000}) : -1;
    const std::int64_t capacity = call.input.number("the capacity", kNotNegative);
    // First all weights, then all values: twice as many numbers as items.
    const List numbers = call.input.groups(count, 2, "items", {kNotNegative, kNotNegative});
    const std::size_t half = numbers.size() / 2;
    std::vector<Item> items;
    for (std::size_t i = 0; i < half; ++i) items.push_back({numbers[i], numbers[half + i]});

    const std::uint64_t memory = memoryLeft();
    call.announceWork(planPacking(items, capacity, memory).cost, 6e8);
    const Packing packing = packItems(items, capacity, memory, call.steps);
    call.answer.result(packing.value);
    call.answer.detail("items", std::vector<std::uint64_t>(packing.items.begin(), packing.items.end()));
}

void runAncestor(Call& call) {
    List list = call.input.list("numbers", {}, 2);
    const std::int64_t a = call.input.number("the first value");
    const std::int64_t b = call.input.number("the second value");
    for (const std::int64_t value : {a, b})
        if (std::find(list.begin(), list.end(), value) == list.end())
            throw InputError(std::to_string(value) + " is not in the tree");
    call.answer.result(commonAncestorInSearchTree(list, a, b, call.steps));
}

void runSort(Call& call) {
    const std::string method = call.has("--method") ? call.options.at("--method") : "merge";
    using Simple = void (*)(List&, Order&, const Steps&);
    Simple sort = nullptr;
    double perPair = 0; // how many pairs of values a slow method can deal with in a second
    if (method == "merge") sort = mergeSort;
    else if (method == "quick") sort = quickSort;
    else if (method == "heap") sort = heapSort;
    else if (method == "bubble") sort = bubbleSort, perPair = 4.5e8;
    else if (method == "selection") sort = selectionSort, perPair = 7e8;
    else if (method == "insertion") sort = insertionSort, perPair = 5e9;
    else if (method != "counting")
        throw InputError("there is no method " + quoted(method) +
                         "; use bubble, selection, insertion, merge, quick, heap or counting");

    List list = call.input.list("numbers");
    call.input.finish();
    Order order(call.has("--descending"));
    const double n = static_cast<double>(list.size());
    // The two methods that stop early do nothing for a list that is in order already.
    const bool sorted = method != "selection" && std::is_sorted(list.begin(), list.end()) && !order.descending();
    if (perPair > 0 && !sorted) call.announceWork(n * n, perPair);
    if (sort != nullptr) sort(list, order, call.steps);
    else countingSort(list, order, memoryLeft(), call.steps);

    if (call.has("--one-per-line")) call.answer.column(list);
    else call.answer.result(list);
    if (!call.has("--stats")) return;
    call.answer.hidden("comparisons", order.comparisons());
    call.answer.hidden("moves", order.moves());
    call.note(method + ": " + std::to_string(order.comparisons()) + " comparisons, " + std::to_string(order.moves()) +
              " moves");
}

} // namespace

std::vector<Problem> listProblems() {
    const std::string group = "Lists";
    return {
        {"min-jumps", group, "fewest jumps to the end of a list", true, {}, runMinJumps},
        {"max-subarray", group, "largest sum of a contiguous part", true, {}, runMaxSubarray},
        {"window-max", group, "maximum of a sliding window", true, {}, runWindowMax},
        {"inversions", group, "number of pairs in the wrong order", true, {}, runInversions},
        {"ropes", group, "lowest cost of joining ropes", true, {}, runRopes},
        {"balance", group, "fewest rounds to balance a row of machines", true, {}, runBalance},
        {"refuel", group, "fewest fuel stops on the way", true, {}, runRefuel},
        {"knapsack", group, "most valuable items within a capacity", true, {}, runKnapsack},
        {"lca-bst", group, "lowest common ancestor in a search tree", true, {}, runAncestor},
        {"sort", group, "sort a list with one of seven methods", true,
         {{"--method", "M", "bubble, selection, insertion, merge (default), quick, heap or counting"},
          {"--descending", "", "largest number first"},
          {"--one-per-line", "", "print each number in a line of its own"},
          {"--stats", "", "print the number of comparisons and moves on standard error"}},
         runSort},
    };
}

} // namespace algo
