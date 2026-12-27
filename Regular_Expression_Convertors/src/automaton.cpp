#include "regauto/automaton.hpp"

#include <algorithm>
#include <string>

#include "automaton_access.hpp"
#include "regauto/error.hpp"

namespace regauto {

std::string_view name(AutomatonKind kind) noexcept {
    switch (kind) {
    case AutomatonKind::epsilon_nfa: return "epsilon-NFA";
    case AutomatonKind::nfa: return "NFA";
    case AutomatonKind::dfa: return "DFA";
    case AutomatonKind::minimal_dfa: return "minimal DFA";
    }
    return "automaton";
}

Automaton::Automaton(AutomatonKind kind, Alphabet alphabet, std::size_t state_count, StateId start,
                     const std::vector<StateId>& accepting, std::vector<Transition> transitions)
    : kind_(kind), alphabet_(std::move(alphabet)), start_(start) {
    const auto require = [](bool condition, const char* message) {
        if (!condition) throw Error(ErrorKind::invalid_automaton, message);
    };
    require(kind != AutomatonKind::minimal_dfa, "only minimize() makes a minimal DFA");
    require(state_count < epsilon, "too many states");
    require(start < state_count, "the start state does not exist");
    accepting_.assign(state_count, false);
    for (StateId state : accepting) {
        require(state < state_count, "an accepting state does not exist");
        accepting_[state] = true;
    }
    for (const Transition& t : transitions) {
        require(t.from < state_count && t.to < state_count, "a transition uses a state that does not exist");
        require(t.on < alphabet_.size() || t.on == epsilon, "a transition uses a symbol class that does not exist");
        require(t.on != epsilon || kind == AutomatonKind::epsilon_nfa, "only an epsilon-NFA has epsilon moves");
    }
    fill(std::move(transitions));
    if (deterministic())
        for (StateId state = 0; state < state_count; ++state) {
            const EdgeList list = edges(state);
            require(std::adjacent_find(list.begin(), list.end(), [](Edge a, Edge b) { return a.on == b.on; }) ==
                        list.end(),
                    "a DFA has at most one transition for a state and a symbol class");
        }
}

/// Groups the transitions by their origin and sorts each group. Needs accepting_ for the number of states.
void Automaton::fill(std::vector<Transition> transitions) {
    offsets_.assign(accepting_.size() + 1, 0);
    for (const Transition& t : transitions) ++offsets_[t.from + 1];
    for (std::size_t i = 1; i < offsets_.size(); ++i) offsets_[i] += offsets_[i - 1];

    edges_.resize(transitions.size());
    std::vector<std::size_t> place(offsets_.begin(), offsets_.end() - 1);
    for (const Transition& t : transitions) edges_[place[t.from]++] = {t.on, t.to};
    std::vector<Transition>().swap(transitions);

    // Sort every group and close the gaps that repeated transitions leave.
    std::size_t kept = 0;
    for (std::size_t state = 0; state < accepting_.size(); ++state) {
        const auto first = edges_.begin() + static_cast<std::ptrdiff_t>(offsets_[state]);
        const auto last = edges_.begin() + static_cast<std::ptrdiff_t>(offsets_[state + 1]);
        if (!std::is_sorted(first, last)) std::sort(first, last);
        offsets_[state] = kept;
        for (auto edge = first; edge != last; ++edge)
            if (edge == first || !(*edge == edges_[kept - 1])) edges_[kept++] = *edge;
    }
    offsets_.back() = kept;
    edges_.resize(kept);
}

std::vector<StateId> Automaton::accepting_states() const {
    std::vector<StateId> result;
    for (StateId state = 0; state < state_count(); ++state)
        if (accepting_[state]) result.push_back(state);
    return result;
}

std::optional<StateId> Automaton::next(StateId state, ClassId on) const {
    const EdgeList list = edges(state);
    const Edge* edge = std::lower_bound(list.begin(), list.end(), Edge{on, 0});
    if (edge == list.end() || edge->on != on) return std::nullopt;
    return edge->to;
}

bool Automaton::complete() const noexcept {
    return deterministic() && edges_.size() == state_count() * alphabet_.size();
}

bool operator==(const Automaton& a, const Automaton& b) {
    return a.kind_ == b.kind_ && a.start_ == b.start_ && a.accepting_ == b.accepting_ && a.offsets_ == b.offsets_ &&
           a.edges_ == b.edges_ && a.alphabet_ == b.alphabet_;
}

Automaton AutomatonAccess::make(AutomatonKind kind, Alphabet alphabet, StateId start, std::vector<bool> accepting,
                                std::vector<Transition> transitions) {
    Automaton result;
    result.kind_ = kind;
    result.alphabet_ = std::move(alphabet);
    result.start_ = start;
    result.accepting_ = std::move(accepting);
    result.fill(std::move(transitions));
    return result;
}

Automaton AutomatonAccess::make_numbered(AutomatonKind kind, Alphabet alphabet, StateId start,
                                         const std::vector<bool>& accepting, std::vector<Transition> transitions) {
    const std::size_t count = accepting.size();
    const Automaton draft = make(kind, std::move(alphabet), start, accepting, std::move(transitions));

    constexpr StateId unnumbered = 0xFFFFFFFF;
    std::vector<StateId> number(count, unnumbered);
    std::vector<StateId> order;
    order.reserve(count);
    const auto visit = [&](StateId state) {
        if (number[state] != unnumbered) return;
        number[state] = static_cast<StateId>(order.size());
        order.push_back(state);
    };
    visit(start);
    for (std::size_t i = 0; i < order.size(); ++i)
        for (Edge edge : draft.edges(order[i])) visit(edge.to);
    for (StateId state = 0; state < count; ++state) visit(state);

    std::vector<bool> renumbered_accepting(count);
    std::vector<Transition> renumbered;
    renumbered.reserve(draft.transition_count());
    for (StateId state = 0; state < count; ++state) {
        renumbered_accepting[state] = accepting[order[state]];
        for (Edge edge : draft.edges(order[state])) renumbered.push_back({state, edge.on, number[edge.to]});
    }
    return make(kind, draft.alphabet_, 0, std::move(renumbered_accepting), std::move(renumbered));
}

std::vector<bool> productive_states(const Automaton& automaton) {
    const std::size_t count = automaton.state_count();
    std::vector<std::size_t> offsets(count + 1, 0);
    for (StateId state = 0; state < count; ++state)
        for (Edge edge : automaton.edges(state)) ++offsets[edge.to + 1];
    for (std::size_t i = 1; i <= count; ++i) offsets[i] += offsets[i - 1];
    std::vector<StateId> origins(automaton.transition_count());
    std::vector<std::size_t> place(offsets.begin(), offsets.end() - 1);
    for (StateId state = 0; state < count; ++state)
        for (Edge edge : automaton.edges(state)) origins[place[edge.to]++] = state;

    std::vector<StateId> todo = automaton.accepting_states();
    std::vector<bool> productive(count, false);
    for (StateId state : todo) productive[state] = true;
    while (!todo.empty()) {
        const StateId state = todo.back();
        todo.pop_back();
        for (std::size_t i = offsets[state]; i < offsets[state + 1]; ++i) {
            if (productive[origins[i]]) continue;
            productive[origins[i]] = true;
            todo.push_back(origins[i]);
        }
    }
    return productive;
}

void states_exceeded(std::string_view what, const Limits& limits) {
    throw Error(ErrorKind::state_limit, "the " + std::string(what) + " has more states than the limit of " +
                                            std::to_string(limits.max_states));
}

void transitions_exceeded(std::string_view what, const Limits& limits) {
    throw Error(ErrorKind::transition_limit, "the " + std::string(what) + " has more transitions than the limit of " +
                                                 std::to_string(limits.max_transitions));
}

void require_deterministic(const Automaton& automaton, std::string_view operation) {
    if (!automaton.deterministic())
        throw Error(ErrorKind::unsuitable_automaton,
                    std::string(operation) + " needs a DFA, not an " + std::string(name(automaton.kind())));
}

} // namespace regauto
