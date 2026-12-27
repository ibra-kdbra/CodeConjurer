#pragma once

#include <cstddef>
#include <string_view>
#include <vector>

#include "regauto/automaton.hpp"

namespace regauto {

enum class Verdict {
    accepted,
    not_accepting,    ///< the whole word was read, but the run ended outside the accepting states
    stuck,            ///< no transition for the symbol after `consumed` symbols
    outside_alphabet, ///< the symbol after `consumed` symbols does not belong to the alphabet
};

struct MatchResult {
    Verdict verdict;
    std::size_t consumed; ///< symbols read before the run ended

    explicit operator bool() const noexcept { return verdict == Verdict::accepted; }
};

/// Reads a word symbol by symbol. The automaton has to live longer than the run.
class Run {
public:
    explicit Run(const Automaton& automaton);

    /// The states the automaton can be in, in ascending order; at most one for a deterministic automaton. Empty after
    /// the run got stuck.
    const std::vector<StateId>& states() const noexcept { return states_; }
    bool accepting() const;

    /// Reads one symbol. Returns `accepted` if the run goes on (whatever the new states are), otherwise the reason why
    /// it ended. The time does not depend on the symbols read before.
    Verdict step(char32_t symbol);

private:
    void close();

    const Automaton* automaton_;
    std::vector<StateId> states_;
    std::vector<StateId> work_;
    std::vector<std::size_t> seen_; // number of the round in which a state was last added
    std::size_t round_ = 0;
};

/// Whether the automaton accepts the whole word. The time is linear in the length of the word.
MatchResult match(const Automaton& automaton, std::u32string_view word);
/// The same for UTF-8. Throws Error (invalid_utf8).
MatchResult match(const Automaton& automaton, std::string_view word);

} // namespace regauto
