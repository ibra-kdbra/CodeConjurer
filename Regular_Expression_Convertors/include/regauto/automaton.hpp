#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

#include "regauto/alphabet.hpp"

namespace regauto {

using StateId = std::uint32_t;

/// Stands in the place of a class number for a move that reads nothing.
inline constexpr ClassId epsilon = 0xFFFFFFFF;

enum class AutomatonKind {
    epsilon_nfa,
    nfa,
    dfa,
    minimal_dfa,
};

/// "epsilon-NFA", "NFA", "DFA" or "minimal DFA".
std::string_view name(AutomatonKind kind) noexcept;

struct Edge {
    ClassId on;
    StateId to;

    friend bool operator==(Edge a, Edge b) { return a.on == b.on && a.to == b.to; }
    /// Epsilon first, then classes in ascending order, then targets.
    friend bool operator<(Edge a, Edge b) {
        return a.on != b.on ? a.on + 1 < b.on + 1 : a.to < b.to; // epsilon + 1 wraps to 0
    }
};

struct Transition {
    StateId from;
    ClassId on;
    StateId to;
};

/// The outgoing edges of one state, sorted.
class EdgeList {
public:
    EdgeList(const Edge* first, const Edge* last) : first_(first), last_(last) {}
    const Edge* begin() const noexcept { return first_; }
    const Edge* end() const noexcept { return last_; }
    std::size_t size() const noexcept { return static_cast<std::size_t>(last_ - first_); }
    bool empty() const noexcept { return first_ == last_; }

private:
    const Edge* first_;
    const Edge* last_;
};

/// A finite automaton that never changes after construction. All four kinds share this type; the kind promises:
/// an nfa has no epsilon move, a dfa has in addition at most one target per state and class. A missing transition
/// rejects the word.
class Automaton {
public:
    /// Builds an automaton by hand. Repeated transitions count once. Throws Error (invalid_automaton) if a number is
    /// out of range or the promise of the kind is broken. minimal_dfa cannot be claimed; use minimize().
    Automaton(AutomatonKind kind, Alphabet alphabet, std::size_t state_count, StateId start,
              const std::vector<StateId>& accepting, std::vector<Transition> transitions);

    AutomatonKind kind() const noexcept { return kind_; }
    bool deterministic() const noexcept { return kind_ == AutomatonKind::dfa || kind_ == AutomatonKind::minimal_dfa; }
    const Alphabet& alphabet() const noexcept { return alphabet_; }

    std::size_t state_count() const noexcept { return accepting_.size(); }
    std::size_t transition_count() const noexcept { return edges_.size(); }
    StateId start() const noexcept { return start_; }
    bool accepting(StateId state) const { return accepting_[state]; }
    std::vector<StateId> accepting_states() const;
    EdgeList edges(StateId state) const {
        return {edges_.data() + offsets_[state], edges_.data() + offsets_[state + 1]};
    }

    /// The target in a deterministic automaton, or nothing.
    std::optional<StateId> next(StateId state, ClassId on) const;

    /// Whether every state has a transition for every class. Only a deterministic automaton can be complete.
    bool complete() const noexcept;

    /// Same kind, alphabet, states and transitions, state by state.
    friend bool operator==(const Automaton& a, const Automaton& b);
    friend bool operator!=(const Automaton& a, const Automaton& b) { return !(a == b); }

private:
    friend struct AutomatonAccess;
    Automaton() : alphabet_(SymbolSet::all()) {}
    void fill(std::vector<Transition> transitions);

    AutomatonKind kind_ = AutomatonKind::dfa;
    Alphabet alphabet_;
    StateId start_ = 0;
    std::vector<bool> accepting_;
    std::vector<std::size_t> offsets_;
    std::vector<Edge> edges_;
};

} // namespace regauto
