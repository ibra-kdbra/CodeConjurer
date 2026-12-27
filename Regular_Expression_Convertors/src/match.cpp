#include "regauto/match.hpp"

#include <algorithm>

#include "regauto/unicode.hpp"

namespace regauto {

Run::Run(const Automaton& automaton) : automaton_(&automaton), states_{automaton.start()} {
    if (automaton.deterministic()) return;
    seen_.assign(automaton.state_count(), 0);
    ++round_;
    seen_[automaton.start()] = round_;
    close();
}

/// Adds what epsilon moves reach. Expects that all members were marked in seen_ in this round.
void Run::close() {
    if (automaton_->kind() == AutomatonKind::epsilon_nfa) {
        for (std::size_t i = 0; i < states_.size(); ++i) {
            for (Edge edge : automaton_->edges(states_[i])) {
                if (edge.on != epsilon) break; // epsilon moves come first
                if (seen_[edge.to] == round_) continue;
                seen_[edge.to] = round_;
                states_.push_back(edge.to);
            }
        }
    }
    std::sort(states_.begin(), states_.end());
}

bool Run::accepting() const {
    return std::any_of(states_.begin(), states_.end(), [this](StateId s) { return automaton_->accepting(s); });
}

Verdict Run::step(char32_t symbol) {
    const std::optional<ClassId> on = automaton_->alphabet().find(symbol);
    if (!on) {
        states_.clear();
        return Verdict::outside_alphabet;
    }
    if (automaton_->deterministic()) {
        const std::optional<StateId> next = states_.empty() ? std::nullopt : automaton_->next(states_.front(), *on);
        if (next)
            states_.front() = *next;
        else
            states_.clear();
    } else {
        ++round_;
        work_.clear();
        for (StateId state : states_) {
            const EdgeList list = automaton_->edges(state);
            for (const Edge* edge = std::lower_bound(list.begin(), list.end(), Edge{*on, 0});
                 edge != list.end() && edge->on == *on; ++edge) {
                if (seen_[edge->to] == round_) continue;
                seen_[edge->to] = round_;
                work_.push_back(edge->to);
            }
        }
        states_.swap(work_);
        close();
    }
    return states_.empty() ? Verdict::stuck : Verdict::accepted;
}

MatchResult match(const Automaton& automaton, std::u32string_view word) {
    Run run(automaton);
    for (std::size_t i = 0; i < word.size(); ++i) {
        const Verdict verdict = run.step(word[i]);
        if (verdict != Verdict::accepted) return {verdict, i};
    }
    return {run.accepting() ? Verdict::accepted : Verdict::not_accepting, word.size()};
}

MatchResult match(const Automaton& automaton, std::string_view word) { return match(automaton, decode_utf8(word)); }

} // namespace regauto
