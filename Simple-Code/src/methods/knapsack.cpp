// 0/1 knapsack: which items give the largest value without exceeding the capacity?
//
// Table. Let V(k, c) be the largest value with the first k items and the capacity c. The
// k-th item is either left out, V(k-1, c), or taken, value + V(k-1, c - weight). One row for
// V is enough if c runs downwards; one bit for each k and c notes whether the item was taken.
// Time O(n * capacity), memory O(n * capacity) bits. Good for many items and a small capacity.
//
// Search. A choice A is useless if another one weighs no more and is worth no less. So keep a
// list of useful choices, sorted by weight, and extend it item by item. This is done for two
// halves of the items; then for each choice of one half the best partner of the other half is
// found by walking through both lists in opposite directions.
// Time and memory O(2^(n/2)) at most, often much less. Good for few items of any weight.
//
// planPacking() picks one of the two. Always taking the item with the best value for its
// weight looks natural and is wrong: with capacity 10 and the items (6, 60), (5, 45), (5, 45),
// given as weight and value, it takes 60 instead of 90.
#include "methods/lists.hpp"

#include <algorithm>

#include "methods/limit.hpp"

namespace algo {
namespace {

struct Choice {
    Wide value;
    std::int64_t weight = 0;
    std::uint64_t items = 0; // one bit for each item of the half
};

struct Task {
    std::vector<std::size_t> usable; // items that fit at all
    bool allFit = true;
    std::uint64_t capacity = 0;      // not more than the weight of all usable items
};

Task prepare(const std::vector<Item>& items, std::int64_t capacity) {
    Task task;
    Wide total;
    for (std::size_t i = 0; i < items.size(); ++i) {
        if (items[i].weight > capacity) continue;
        task.usable.push_back(i);
        total += Wide(items[i].weight);
    }
    task.allFit = total <= Wide(capacity);
    task.capacity = static_cast<std::uint64_t>(task.allFit ? 0 : capacity);
    return task;
}

// The useful choices from the given items: weight and value both ascending.
std::vector<Choice> usefulChoices(const std::vector<Item>& items, const std::size_t* begin, std::size_t count,
                                  std::int64_t capacity, std::size_t limit, const Steps& steps) {
    std::vector<Choice> choices(1);
    std::vector<Choice> merged;
    for (std::size_t k = 0; k < count; ++k) {
        const Item& item = items[begin[k]];
        merged.clear();
        const auto add = [&](const Choice& choice) {
            if (!merged.empty() && choice.value <= merged.back().value) return; // useless
            if (!merged.empty() && choice.weight == merged.back().weight) merged.back() = choice;
            else merged.push_back(choice);
        };
        std::size_t without = 0;
        std::size_t with = 0;
        const auto fits = [&](std::size_t i) { return i < choices.size() && choices[i].weight <= capacity - item.weight; };
        while (without < choices.size() || fits(with)) {
            const bool takeWith =
                fits(with) && (without == choices.size() || choices[with].weight + item.weight < choices[without].weight);
            if (takeWith) {
                Choice extended = choices[with++];
                extended.weight += item.weight;
                extended.value += Wide(item.value);
                extended.items |= std::uint64_t{1} << k;
                add(extended);
            } else {
                add(choices[without++]);
            }
            if (merged.size() > limit) throw LimitError("the search would need more memory than allowed");
        }
        choices.swap(merged);
        if (steps)
            steps("item " + std::to_string(begin[k]) + ": " + std::to_string(choices.size()) + " useful choices, best " +
                  toText(choices.back().value) + " with weight " + std::to_string(choices.back().weight));
    }
    return choices;
}

Packing searchHalves(const std::vector<Item>& items, const Task& task, std::int64_t capacity, std::uint64_t memory,
                     const Steps& steps) {
    const std::size_t half = task.usable.size() / 2;
    // Two finished lists and the work space of one of them, which may have twice the room it needs.
    const std::size_t limit = static_cast<std::size_t>(memory / sizeof(Choice) / 6);
    const std::vector<Choice> first = usefulChoices(items, task.usable.data(), half, capacity, limit, steps);
    const std::vector<Choice> second =
        usefulChoices(items, task.usable.data() + half, task.usable.size() - half, capacity, limit, steps);

    Packing best;
    const Choice* bestFirst = &first[0];
    const Choice* bestSecond = &second[0];
    std::size_t partner = second.size();
    for (const Choice& choice : first) {
        while (second[partner - 1].weight > capacity - choice.weight) --partner; // second[0] weighs nothing
        const Wide value = choice.value + second[partner - 1].value;
        if (value > best.value) {
            best.value = value;
            bestFirst = &choice;
            bestSecond = &second[partner - 1];
        }
    }
    for (std::size_t k = 0; k < half; ++k)
        if ((bestFirst->items >> k) & 1u) best.items.push_back(task.usable[k]);
    for (std::size_t k = half; k < task.usable.size(); ++k)
        if ((bestSecond->items >> (k - half)) & 1u) best.items.push_back(task.usable[k]);
    return best;
}

Packing fillTable(const std::vector<Item>& items, const Task& task, const Steps& steps) {
    const std::size_t width = static_cast<std::size_t>(task.capacity) + 1;
    std::vector<Wide> value(width);
    std::vector<bool> taken(task.usable.size() * width, false);
    for (std::size_t k = 0; k < task.usable.size(); ++k) {
        const Item& item = items[task.usable[k]];
        const std::size_t weight = static_cast<std::size_t>(item.weight);
        for (std::size_t c = width; c-- > weight;) {
            const Wide with = value[c - weight] + Wide(item.value);
            if (with > value[c]) {
                value[c] = with;
                taken[k * width + c] = true;
            }
        }
        if (steps) steps("item " + std::to_string(task.usable[k]) + ": " + joinText(value));
    }
    Packing best;
    best.value = value.back();
    std::size_t c = width - 1;
    for (std::size_t k = task.usable.size(); k-- > 0;) {
        if (!taken[k * width + c]) continue;
        best.items.push_back(task.usable[k]);
        c -= static_cast<std::size_t>(items[task.usable[k]].weight);
    }
    std::reverse(best.items.begin(), best.items.end());
    return best;
}

} // namespace

PackingPlan planPacking(const std::vector<Item>& items, std::int64_t capacity, std::uint64_t memory) {
    const Task task = prepare(items, capacity);
    if (task.allFit) return {PackingMethod::TakeAll, static_cast<double>(items.size())};

    const double count = static_cast<double>(task.usable.size());
    const double width = static_cast<double>(task.capacity) + 1;
    const bool tableFits = width * sizeof(Wide) + count * width / 8 < static_cast<double>(memory) * 0.9;
    const std::size_t half = (task.usable.size() + 1) / 2;
    double searchCost = 1;
    for (std::size_t i = 0; i < half && searchCost < 1e30; ++i) searchCost *= 2;
    const bool searchFits = searchCost * sizeof(Choice) * 6 < static_cast<double>(memory);

    if (searchFits && (!tableFits || searchCost * 8 < count * width)) return {PackingMethod::Search, searchCost * 8};
    if (tableFits) return {PackingMethod::Table, count * width};
    // The number of useful choices may still be small, so the search is worth a try.
    if (half <= 64) return {PackingMethod::Search, std::min(searchCost, static_cast<double>(memory) / 100)};
    return {};
}

Packing packItems(const std::vector<Item>& items, std::int64_t capacity, std::uint64_t memory, const Steps& steps) {
    const Task task = prepare(items, capacity);
    switch (planPacking(items, capacity, memory).method) {
    case PackingMethod::TakeAll: {
        Packing all;
        all.items = task.usable;
        for (const std::size_t i : task.usable) all.value += Wide(items[i].value);
        if (steps) steps("all items that can be taken fit together");
        return all;
    }
    case PackingMethod::Table: return fillTable(items, task, steps);
    case PackingMethod::Search: return searchHalves(items, task, capacity, memory, steps);
    case PackingMethod::None: break;
    }
    throw LimitError("too many items for a search and too large a capacity for a table");
}

} // namespace algo
