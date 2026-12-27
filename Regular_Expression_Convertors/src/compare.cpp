#include "regauto/compare.hpp"

#include <algorithm>
#include <numeric>
#include <vector>

#include "automaton_access.hpp"
#include "regauto/convert.hpp"
#include "regauto/error.hpp"

namespace regauto {
namespace {

/// Groups of numbers that can only grow together.
class DisjointGroups {
public:
    explicit DisjointGroups(std::size_t count) : parent_(count) {
        std::iota(parent_.begin(), parent_.end(), std::size_t{0});
    }

    /// Returns false if both belonged to the same group already.
    bool join(std::size_t a, std::size_t b) {
        a = root(a);
        b = root(b);
        if (a == b) return false;
        parent_[a] = b;
        return true;
    }

private:
    std::size_t root(std::size_t item) {
        while (parent_[item] != item) item = parent_[item] = parent_[parent_[item]];
        return item;
    }

    std::vector<std::size_t> parent_;
};

/// Explores pairs of states that both automata are in after the same word, shorter words first and words of the same
/// length in the order of symbols. The first pair of which only one side accepts gives the answer.
///
/// There can be as many pairs as the product of the two sizes, but most of them follow from others (Hopcroft and
/// Karp): if p goes with x, q with x and q with y, a word that tells p from y tells one of these three pairs apart,
/// too. They were met before, after a word that comes first in the order, so they give the better answer, and the pair
/// of p and y can be skipped. What is left are at most as many pairs as both automata have states together.
class PairSearch {
public:
    PairSearch(const Automaton& first, const Automaton& second, const Limits& limits)
        : first_(first), second_(second), limits_(limits), alphabet_(joint_alphabet(first, second)),
          groups_(first.state_count() + second.state_count() + 1) {
        const std::size_t count = alphabet_.size();
        std::vector<ClassId> order(count);
        for (ClassId id = 0; id < count; ++id) {
            order[id] = id;
            symbol_.push_back(alphabet_.representative(id));
        }
        std::sort(order.begin(), order.end(), [this](ClassId a, ClassId b) { return symbol_[a] < symbol_[b]; });
        parts_of_first_.resize(first.alphabet().size());
        parts_of_second_.resize(second.alphabet().size());
        // Classes of the joint alphabet are renamed to their rank in the order of representatives.
        std::vector<char32_t> sorted;
        for (std::uint32_t rank = 0; rank < count; ++rank) {
            const char32_t symbol = alphabet_[order[rank]].smallest();
            sorted.push_back(symbol_[order[rank]]);
            parts_of_first_[*first.alphabet().find(symbol)].push_back(rank);
            parts_of_second_[*second.alphabet().find(symbol)].push_back(rank);
        }
        symbol_ = std::move(sorted);
        next_.assign(count, {dead, dead});
    }

    /// Only called for automata of different languages.
    Comparison run() {
        visit({first_.start(), second_.start()}, 0, 0);
        std::size_t steps = 0;
        for (std::size_t i = 0; i < visited_.size(); ++i) {
            const Pair pair = visited_[i].pair;
            const bool in_first = pair.first != dead && first_.accepting(pair.first);
            const bool in_second = pair.second != dead && second_.accepting(pair.second);
            if (in_first != in_second)
                return {false, word_to(i), in_first ? Comparison::Side::first : Comparison::Side::second};

            touched_.clear();
            if (pair.first != dead)
                for (Edge edge : first_.edges(pair.first))
                    for (std::uint32_t rank : parts_of_first_[edge.on]) {
                        next_[rank].first = edge.to;
                        touched_.push_back(rank);
                    }
            if (pair.second != dead)
                for (Edge edge : second_.edges(pair.second))
                    for (std::uint32_t rank : parts_of_second_[edge.on]) {
                        if (next_[rank].first == dead) touched_.push_back(rank);
                        next_[rank].second = edge.to;
                    }
            steps += touched_.size();
            if (steps > limits_.max_transitions) transitions_exceeded("search for a shortest counterexample", limits_);
            std::sort(touched_.begin(), touched_.end());
            for (std::uint32_t rank : touched_) {
                visit(next_[rank], i, rank);
                next_[rank] = {dead, dead};
            }
        }
        // Not reached: two different minimal automata accept different languages.
        return {true, {}, Comparison::Side::first};
    }

private:
    static constexpr StateId dead = 0xFFFFFFFF;

    struct Pair {
        StateId first;
        StateId second;
    };
    struct Visit {
        Pair pair;
        std::uint32_t before; // index of the visit that led here
        std::uint32_t rank;   // and the symbol it was done with
    };

    static Alphabet joint_alphabet(const Automaton& first, const Automaton& second) {
        std::vector<SymbolSet> sets;
        for (const Automaton* automaton : {&first, &second})
            for (ClassId id = 0; id < automaton->alphabet().size(); ++id) sets.push_back(automaton->alphabet()[id]);
        return Alphabet(first.alphabet().symbols(), sets);
    }

    void visit(Pair pair, std::size_t before, std::uint32_t rank) {
        // States of the first automaton, states of the second one, and one number for "no state" on either side.
        const std::size_t nowhere = first_.state_count() + second_.state_count();
        const std::size_t a = pair.first == dead ? nowhere : pair.first;
        const std::size_t b = pair.second == dead ? nowhere : first_.state_count() + pair.second;
        if (groups_.join(a, b)) visited_.push_back({pair, static_cast<std::uint32_t>(before), rank});
    }

    std::u32string word_to(std::size_t index) const {
        std::u32string word;
        for (; index != 0; index = visited_[index].before) word.push_back(symbol_[visited_[index].rank]);
        std::reverse(word.begin(), word.end());
        return word;
    }

    const Automaton& first_;
    const Automaton& second_;
    const Limits& limits_;
    Alphabet alphabet_;
    std::vector<char32_t> symbol_;                            // by rank
    std::vector<std::vector<std::uint32_t>> parts_of_first_;  // ranks inside each class of the first alphabet
    std::vector<std::vector<std::uint32_t>> parts_of_second_;
    std::vector<Pair> next_;
    std::vector<std::uint32_t> touched_;
    std::vector<Visit> visited_;
    DisjointGroups groups_;
};

Automaton minimal(const Automaton& automaton, const Limits& limits) {
    if (automaton.kind() == AutomatonKind::minimal_dfa) return automaton;
    return minimize(automaton.deterministic() ? automaton : determinize(automaton, limits));
}

} // namespace

Comparison compare(const Automaton& first, const Automaton& second, const Limits& limits) {
    if (first.alphabet().symbols() != second.alphabet().symbols())
        throw Error(ErrorKind::alphabet_mismatch, "only automata over the same alphabet can be compared");
    const Automaton a = minimal(first, limits);
    const Automaton b = minimal(second, limits);
    // The minimal automaton is unique, so equality decides the question. The search is only needed for the word.
    if (a == b) return {true, {}, Comparison::Side::first};
    return PairSearch(a, b, limits).run();
}

Comparison compare(const Pattern& first, const Pattern& second, const Limits& limits) {
    if (first.alphabet() != second.alphabet())
        throw Error(ErrorKind::alphabet_mismatch, "only expressions over the same alphabet can be compared");
    return compare(to_epsilon_nfa(first, limits), to_epsilon_nfa(second, limits), limits);
}

} // namespace regauto
