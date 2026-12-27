#include <utility>
#include <vector>

#include "automaton_access.hpp"
#include "regauto/convert.hpp"
#include "regauto/error.hpp"

namespace regauto {
namespace {

/// Builds the automaton from the outside to the inside: a part of the expression is given the two states between
/// which it has to fit, and hands states between them to its own parts. Counted repetitions are written out by
/// building the same part several times, so no copy of the tree is needed.
///
/// Two promises hold for every part and are what makes the shortcuts below correct: no edge of the part enters
/// `from`, and none leaves `to`.
class Builder {
public:
    Builder(const Pattern& pattern, const Limits& limits)
        : pattern_(pattern), limits_(limits), alphabet_(pattern.alphabet(), pattern.sets()) {
        for (const SymbolSet& set : pattern.sets()) classes_.push_back(alphabet_.classes_of(set));
    }

    Automaton build() {
        const StateId start = add_state();
        const StateId accept = add_state();
        todo_.push_back({static_cast<std::uint32_t>(pattern_.nodes().size() - 1), start, accept});
        while (!todo_.empty()) {
            const Part part = todo_.back();
            todo_.pop_back();
            expand(pattern_.nodes()[part.node], part.from, part.to);
        }
        std::vector<bool> accepting(state_count_, false);
        accepting[accept] = true;
        return AutomatonAccess::make_numbered(AutomatonKind::epsilon_nfa, std::move(alphabet_), start, accepting,
                                              std::move(transitions_));
    }

private:
    struct Part {
        std::uint32_t node;
        StateId from;
        StateId to;
    };

    void expand(const Pattern::Node& node, StateId from, StateId to) {
        switch (node.kind) {
        case Pattern::Kind::empty_word: connect(from, epsilon, to); break;
        case Pattern::Kind::symbols:
            for (const auto& [first, last] : classes_[node.set])
                for (ClassId id = first; id < last; ++id) connect(from, id, to);
            break;
        case Pattern::Kind::concatenation:
            for (std::uint32_t child = node.first_child; child != Pattern::none;) {
                const std::uint32_t next = pattern_.nodes()[child].next_sibling;
                const StateId end = next == Pattern::none ? to : add_state();
                todo_.push_back({child, from, end});
                from = end;
                child = next;
            }
            break;
        case Pattern::Kind::alternation:
            for (std::uint32_t child = node.first_child; child != Pattern::none;
                 child = pattern_.nodes()[child].next_sibling)
                enclose(child, from, to);
            break;
        case Pattern::Kind::repetition: repeat(node, from, to); break;
        }
    }

    /// `min` copies in a row, then either a loop or the optional copies. From in front of each optional copy an
    /// epsilon move leads to the end.
    void repeat(const Pattern::Node& node, StateId from, StateId to) {
        const std::uint32_t child = node.first_child;
        if (node.max == 0) {
            connect(from, epsilon, to);
            return;
        }
        if (node.max == Pattern::unlimited) {
            for (std::uint32_t copy = 1; copy < node.min; ++copy) from = follow(child, from);
            const auto [inner_from, inner_to] = enclose(child, from, to);
            connect(inner_to, epsilon, inner_from);
            if (node.min == 0) connect(from, epsilon, to);
            return;
        }
        for (std::uint32_t copy = 1; copy <= node.max; ++copy) {
            if (copy > node.min) connect(from, epsilon, to);
            if (copy == node.max)
                todo_.push_back({child, from, to});
            else
                from = follow(child, from);
        }
    }

    /// Puts a part behind `from` and returns its end, a new state.
    StateId follow(std::uint32_t node, StateId from) {
        const StateId end = add_state();
        todo_.push_back({node, from, end});
        return end;
    }

    /// Puts a part between two new states that are tied to `from` and `to` by epsilon moves.
    std::pair<StateId, StateId> enclose(std::uint32_t node, StateId from, StateId to) {
        const StateId inner_from = add_state();
        const StateId inner_to = add_state();
        connect(from, epsilon, inner_from);
        connect(inner_to, epsilon, to);
        todo_.push_back({node, inner_from, inner_to});
        return {inner_from, inner_to};
    }

    StateId add_state() {
        if (state_count_ >= state_cap(limits_)) states_exceeded("epsilon-NFA", limits_);
        return static_cast<StateId>(state_count_++);
    }

    void connect(StateId from, ClassId on, StateId to) {
        if (transitions_.size() >= limits_.max_transitions) transitions_exceeded("epsilon-NFA", limits_);
        transitions_.push_back({from, on, to});
    }

    const Pattern& pattern_;
    const Limits& limits_;
    Alphabet alphabet_;
    std::vector<std::vector<std::pair<ClassId, ClassId>>> classes_; // of each symbol set of the pattern
    std::vector<Part> todo_;
    std::vector<Transition> transitions_;
    std::size_t state_count_ = 0;
};

} // namespace

Automaton to_epsilon_nfa(const Pattern& pattern, const Limits& limits) { return Builder(pattern, limits).build(); }

} // namespace regauto
