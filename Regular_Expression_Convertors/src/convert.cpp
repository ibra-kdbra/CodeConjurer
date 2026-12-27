#include "regauto/convert.hpp"

#include <algorithm>

#include "automaton_access.hpp"
#include "regauto/error.hpp"

namespace regauto {

std::optional<StateId> dead_state(const Automaton& dfa) {
    require_deterministic(dfa, "the search for the dead state");
    const std::vector<bool> productive = productive_states(dfa);
    const auto found = std::find(productive.begin(), productive.end(), false);
    if (found == productive.end()) return std::nullopt;
    return static_cast<StateId>(found - productive.begin());
}

Automaton complete(const Automaton& dfa, const Limits& limits) {
    require_deterministic(dfa, "completion");
    const std::size_t classes = dfa.alphabet().size();

    std::vector<bool> accepting(dfa.state_count());
    for (StateId state = 0; state < dfa.state_count(); ++state) accepting[state] = dfa.accepting(state);
    // The automaton may already have a state without a future, for example the start if nothing is accepted.
    std::optional<StateId> dead = dead_state(dfa);
    if (!dead && !dfa.complete()) {
        dead = static_cast<StateId>(accepting.size());
        accepting.push_back(false);
    }
    if (accepting.size() > state_cap(limits)) states_exceeded(name(dfa.kind()), limits);
    if (classes > limits.max_transitions / accepting.size()) transitions_exceeded(name(dfa.kind()), limits);

    std::vector<Transition> transitions;
    transitions.reserve(classes * accepting.size());
    for (StateId state = 0; state < accepting.size(); ++state) {
        ClassId next = 0; // the first class that has no transition yet
        const auto fill_up_to = [&](ClassId end) {
            for (; next < end; ++next) transitions.push_back({state, next, *dead});
        };
        if (state < dfa.state_count()) {
            for (Edge edge : dfa.edges(state)) {
                fill_up_to(edge.on);
                transitions.push_back({state, edge.on, edge.to});
                ++next;
            }
        }
        fill_up_to(static_cast<ClassId>(classes));
    }
    return AutomatonAccess::make_numbered(dfa.kind(), dfa.alphabet(), dfa.start(), accepting, std::move(transitions));
}

Automaton convert(const Pattern& pattern, AutomatonKind kind, const Limits& limits) {
    Automaton result = to_epsilon_nfa(pattern, limits);
    switch (kind) {
    case AutomatonKind::epsilon_nfa: break;
    case AutomatonKind::nfa: result = remove_epsilon(result, limits); break;
    case AutomatonKind::dfa: result = determinize(result, limits); break;
    case AutomatonKind::minimal_dfa: result = minimize(determinize(result, limits)); break;
    }
    return result;
}

} // namespace regauto
