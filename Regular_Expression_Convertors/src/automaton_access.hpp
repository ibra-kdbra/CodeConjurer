#pragma once

#include <algorithm>
#include <cstddef>
#include <string>
#include <utility>
#include <vector>

#include "regauto/automaton.hpp"
#include "regauto/limits.hpp"

namespace regauto {

/// Lets the conversions build automata whose correctness follows from the construction.
struct AutomatonAccess {
    static Automaton make(AutomatonKind kind, Alphabet alphabet, StateId start, std::vector<bool> accepting,
                          std::vector<Transition> transitions);

    /// The same, after numbering the states in breadth-first order from the start. States that cannot be reached
    /// follow in their old order.
    static Automaton make_numbered(AutomatonKind kind, Alphabet alphabet, StateId start,
                                   const std::vector<bool>& accepting, std::vector<Transition> transitions);
};

/// For each state whether an accepting state can be reached from it.
std::vector<bool> productive_states(const Automaton& automaton);

/// The limit of states, but never more than state numbers can count.
inline std::size_t state_cap(const Limits& limits) { return std::min<std::size_t>(limits.max_states, epsilon); }

[[noreturn]] void states_exceeded(std::string_view what, const Limits& limits);
[[noreturn]] void transitions_exceeded(std::string_view what, const Limits& limits);
void require_deterministic(const Automaton& automaton, std::string_view operation);

} // namespace regauto
