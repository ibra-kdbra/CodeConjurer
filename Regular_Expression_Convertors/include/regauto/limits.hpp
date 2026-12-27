#pragma once

#include <cstddef>
#include <cstdint>

namespace regauto {

/// Upper bounds that keep a small expression from using up the machine. Exceeding one throws an Error whose kind says
/// which one it was; no partial result is ever returned.
struct Limits {
    /// States of any single automaton.
    std::size_t max_states = 100'000;
    /// Transitions of any single automaton, counted per state and symbol class; also steps of a comparison and
    /// cells of a printed table, in which a state with many targets takes several lines.
    std::size_t max_transitions = 10'000'000;
    /// Largest number that may appear in {m,n}.
    std::uint32_t max_repetition = 10'000;
    /// Symbols and operators of the expression after counted repetitions are written out; also open parentheses.
    std::size_t max_expression = 1'000'000;
    /// Bytes for the sets of states that the subset construction has to remember.
    std::size_t max_set_memory = std::size_t{256} * 1024 * 1024;
};

} // namespace regauto
