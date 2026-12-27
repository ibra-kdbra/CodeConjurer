#include <algorithm>
#include <unordered_map>
#include <utility>
#include <vector>

#include "automaton_access.hpp"
#include "regauto/convert.hpp"
#include "regauto/error.hpp"

namespace regauto {
namespace {

/// States 0..count-1 divided into blocks. The states of a block lie next to each other in `order_`; marking a state
/// moves it to the front part of its block, and splitting a block turns that part into a block of its own.
class Partition {
public:
    explicit Partition(std::size_t count) : order_(count), place_(count), block_of_(count, 0) {
        for (std::size_t i = 0; i < count; ++i) order_[i] = place_[i] = static_cast<StateId>(i);
        blocks_.push_back({0, count, 0});
    }

    std::size_t block_count() const { return blocks_.size(); }
    std::uint32_t block_of(StateId state) const { return block_of_[state]; }
    std::size_t size(std::uint32_t block) const { return blocks_[block].end - blocks_[block].begin; }
    StateId member(std::uint32_t block, std::size_t index) const { return order_[blocks_[block].begin + index]; }

    /// Returns true if this is the first marked state of its block.
    bool mark(StateId state) {
        Block& block = blocks_[block_of_[state]];
        const std::size_t target = block.begin + block.marked;
        if (place_[state] < target) return false; // marked before
        std::swap(order_[place_[state]], order_[target]);
        place_[order_[place_[state]]] = place_[state];
        place_[state] = static_cast<StateId>(target);
        return block.marked++ == 0;
    }

    /// Separates the marked states and forgets the marks. Returns false if the block stays as it is, otherwise the
    /// new block is the last one.
    bool split(std::uint32_t block) {
        const std::size_t marked = std::exchange(blocks_[block].marked, 0);
        if (marked == size(block)) return false;
        const std::size_t begin = blocks_[block].begin;
        blocks_[block].begin += marked;
        for (std::size_t i = begin; i < begin + marked; ++i)
            block_of_[order_[i]] = static_cast<std::uint32_t>(blocks_.size());
        blocks_.push_back({begin, begin + marked, 0});
        return true;
    }

private:
    struct Block {
        std::size_t begin;
        std::size_t end;
        std::size_t marked;
    };

    std::vector<StateId> order_;
    std::vector<StateId> place_;
    std::vector<std::uint32_t> block_of_;
    std::vector<Block> blocks_;
};

struct Incoming {
    ClassId on;
    StateId from;
};

/// The part of a DFA that matters: states that can be reached and can still accept, with new numbers.
struct Trimmed {
    std::vector<bool> accepting;
    std::vector<Transition> transitions;
};

Trimmed trim(const Automaton& dfa) {
    constexpr StateId unknown = 0xFFFFFFFF;
    const std::vector<bool> productive = productive_states(dfa);
    std::vector<StateId> number(dfa.state_count(), unknown);
    std::vector<StateId> kept{dfa.start()}; // even if it cannot accept: an automaton needs a start
    number[dfa.start()] = 0;
    Trimmed result;
    for (StateId from = 0; from < kept.size(); ++from) {
        result.accepting.push_back(dfa.accepting(kept[from]));
        for (Edge edge : dfa.edges(kept[from])) {
            if (!productive[edge.to]) continue;
            if (number[edge.to] == unknown) {
                number[edge.to] = static_cast<StateId>(kept.size());
                kept.push_back(edge.to);
            }
            result.transitions.push_back({from, edge.on, number[edge.to]});
        }
    }
    return result;
}

/// Refines until no block contains two states that a symbol leads to different blocks.
///
/// Missing transitions lead to the dead state, which is not represented. It would be a block of its own from the
/// beginning, and Hopcroft's argument allows to leave out one of the first blocks as a splitter: whoever has a
/// transition into the others is told apart from whoever has not.
Partition coarsest_partition(const Trimmed& dfa) {
    const std::size_t count = dfa.accepting.size();

    std::vector<std::size_t> offsets(count + 1, 0);
    for (const Transition& t : dfa.transitions) ++offsets[t.to + 1];
    for (std::size_t i = 1; i <= count; ++i) offsets[i] += offsets[i - 1];
    std::vector<Incoming> incoming(dfa.transitions.size());
    std::vector<std::size_t> place(offsets.begin(), offsets.end() - 1);
    for (const Transition& t : dfa.transitions) incoming[place[t.to]++] = {t.on, t.from};

    Partition partition(count);
    std::vector<std::uint32_t> waiting{0}; // blocks to split others with
    std::vector<bool> is_waiting{true};
    std::vector<std::uint32_t> touched;
    const auto split_touched = [&] {
        for (std::uint32_t block : touched) {
            if (!partition.split(block)) continue;
            const auto part = static_cast<std::uint32_t>(partition.block_count() - 1);
            is_waiting.push_back(false);
            // If the old block still waits, both halves have to. Otherwise the smaller one says enough.
            const std::uint32_t next = is_waiting[block] || partition.size(part) <= partition.size(block) ? part : block;
            is_waiting[next] = true;
            waiting.push_back(next);
        }
        touched.clear();
    };

    for (StateId state = 0; state < count; ++state)
        if (dfa.accepting[state] && partition.mark(state)) touched.push_back(partition.block_of(state));
    split_touched();

    std::vector<Incoming> arrivals;
    while (!waiting.empty()) {
        const std::uint32_t splitter = waiting.back();
        waiting.pop_back();
        is_waiting[splitter] = false;
        // The splitter may be split itself below, so everything that is needed from it is collected first.
        arrivals.clear();
        for (std::size_t i = 0; i < partition.size(splitter); ++i) {
            const StateId state = partition.member(splitter, i);
            for (std::size_t j = offsets[state]; j < offsets[state + 1]; ++j) arrivals.push_back(incoming[j]);
        }
        std::sort(arrivals.begin(), arrivals.end(), [](const Incoming& a, const Incoming& b) { return a.on < b.on; });
        for (std::size_t i = 0; i < arrivals.size();) {
            const ClassId on = arrivals[i].on;
            for (; i < arrivals.size() && arrivals[i].on == on; ++i)
                if (partition.mark(arrivals[i].from)) touched.push_back(partition.block_of(arrivals[i].from));
            split_touched();
        }
    }
    return partition;
}

struct TransitionListHash {
    std::size_t operator()(const std::vector<std::pair<StateId, StateId>>& list) const {
        std::uint64_t hash = list.size();
        for (const auto& [from, to] : list) {
            hash = (hash ^ from) * 0x9E3779B97F4A7C15u;
            hash = ((hash ^ (hash >> 32)) ^ to) * 0x9E3779B97F4A7C15u;
            hash ^= hash >> 32;
        }
        return static_cast<std::size_t>(hash);
    }
};

} // namespace

Automaton minimize(const Automaton& dfa) {
    require_deterministic(dfa, "minimization");
    const Trimmed trimmed = trim(dfa);
    const Partition partition = coarsest_partition(trimmed);

    std::vector<bool> accepting(partition.block_count());
    std::vector<bool> has_edges(partition.block_count(), false);
    for (StateId state = 0; state < trimmed.accepting.size(); ++state)
        accepting[partition.block_of(state)] = trimmed.accepting[state];

    // All states of a block have the same transitions between blocks, so those of one state per block are enough.
    // They are collected by class, because classes with the same transitions are joined afterwards.
    std::vector<StateId> speaker(partition.block_count());
    for (std::uint32_t block = 0; block < partition.block_count(); ++block) speaker[block] = partition.member(block, 0);
    std::vector<std::vector<std::pair<StateId, StateId>>> by_class(dfa.alphabet().size());
    for (const Transition& t : trimmed.transitions) {
        const std::uint32_t from = partition.block_of(t.from);
        if (speaker[from] == t.from) by_class[t.on].emplace_back(from, partition.block_of(t.to));
    }
    std::unordered_map<std::vector<std::pair<StateId, StateId>>, std::uint32_t, TransitionListHash> groups;
    std::vector<std::uint32_t> group_of(by_class.size());
    std::vector<Transition> transitions;
    for (std::size_t id = 0; id < by_class.size(); ++id) {
        std::sort(by_class[id].begin(), by_class[id].end());
        // Groups are numbered in the order of their first class, which is also how merged() numbers them.
        const auto [group, is_new] = groups.emplace(by_class[id], static_cast<std::uint32_t>(groups.size()));
        group_of[id] = group->second;
        if (!is_new) continue;
        for (const auto& [from, to] : by_class[id]) transitions.push_back({from, group->second, to});
    }
    return AutomatonAccess::make_numbered(AutomatonKind::minimal_dfa, dfa.alphabet().merged(group_of),
                                          partition.block_of(0), accepting, std::move(transitions));
}

} // namespace regauto
