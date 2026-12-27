#include <vector>

#include "automaton_access.hpp"
#include "regauto/convert.hpp"

namespace regauto {

Automaton remove_epsilon(const Automaton& automaton, const Limits& limits) {
    const std::size_t count = automaton.state_count();
    const std::vector<bool> productive = productive_states(automaton);

    constexpr StateId unknown = 0xFFFFFFFF;
    std::vector<StateId> number(count, unknown); // in the new automaton
    std::vector<StateId> kept;                   // old numbers in the order of the new ones
    const auto visit = [&](StateId state) {
        if (number[state] != unknown) return number[state];
        if (kept.size() >= state_cap(limits)) states_exceeded("NFA", limits);
        kept.push_back(state);
        return number[state] = static_cast<StateId>(kept.size() - 1);
    };
    visit(automaton.start());

    std::vector<bool> accepting;
    std::vector<Transition> transitions;
    std::vector<StateId> closure;
    std::vector<StateId> reached_from(count, unknown); // the kept state whose closure was the last to contain it
    for (StateId from = 0; from < kept.size(); ++from) {
        // Whatever can be done after silent moves, the state can now do itself.
        closure.assign(1, kept[from]);
        reached_from[kept[from]] = from;
        bool accepts = false;
        for (std::size_t i = 0; i < closure.size(); ++i) {
            accepts = accepts || automaton.accepting(closure[i]);
            for (Edge edge : automaton.edges(closure[i])) {
                if (!productive[edge.to]) continue;
                if (edge.on != epsilon) {
                    if (transitions.size() >= limits.max_transitions) transitions_exceeded("NFA", limits);
                    transitions.push_back({from, edge.on, visit(edge.to)});
                } else if (reached_from[edge.to] != from) {
                    reached_from[edge.to] = from;
                    closure.push_back(edge.to);
                }
            }
        }
        accepting.push_back(accepts);
    }
    return AutomatonAccess::make_numbered(AutomatonKind::nfa, automaton.alphabet(), 0, accepting,
                                          std::move(transitions));
}

} // namespace regauto
