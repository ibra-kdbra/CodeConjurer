#pragma once

#include "regauto/automaton.hpp"
#include "regauto/limits.hpp"
#include "regauto/pattern.hpp"

namespace regauto {

// All results are numbered from 0 in breadth-first order from the start state, taking epsilon moves first and then
// classes in ascending order. The same input gives the same automaton on every machine.

/// Thompson's construction: one accepting state, nothing enters the start, nothing leaves the accepting state.
Automaton to_epsilon_nfa(const Pattern& pattern, const Limits& limits = {});

/// Epsilon elimination. Keeps the start and the states that are entered by a symbol, and of these only those that lie
/// on a way to acceptance.
Automaton remove_epsilon(const Automaton& automaton, const Limits& limits = {});

/// Subset construction for any kind of automaton. The dead state is left out, see complete().
Automaton determinize(const Automaton& automaton, const Limits& limits = {});

/// The deterministic automaton with the fewest states, by Hopcroft's partition refinement. The dead state is left
/// out. Symbol classes that the language does not distinguish are joined, so two automata for the same language over
/// the same symbols give equal results. Throws Error (unsuitable_automaton) if the argument is not deterministic.
Automaton minimize(const Automaton& dfa);

/// Adds the dead state, if one is needed, and all missing transitions of a deterministic automaton.
Automaton complete(const Automaton& dfa, const Limits& limits = {});

/// The state of a deterministic automaton from which no word is accepted, if there is one.
std::optional<StateId> dead_state(const Automaton& dfa);

/// Runs the conversions that lead to the wanted kind and no others.
Automaton convert(const Pattern& pattern, AutomatonKind kind, const Limits& limits = {});

} // namespace regauto
