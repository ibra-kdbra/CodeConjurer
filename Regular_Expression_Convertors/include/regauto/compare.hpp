#pragma once

#include <string>

#include "regauto/automaton.hpp"
#include "regauto/limits.hpp"
#include "regauto/pattern.hpp"

namespace regauto {

struct Comparison {
    enum class Side { first, second };

    bool equivalent;
    /// If not equivalent: a shortest word that exactly one side accepts. Among the shortest words it is the first in
    /// the order of code points, where a class of symbols is represented by Alphabet::representative.
    std::u32string word;
    /// The side that accepts `word`.
    Side accepted_by;

    explicit operator bool() const noexcept { return equivalent; }
};

/// Compares languages. Both sides need the same alphabet, otherwise Error (alphabet_mismatch) is thrown.
Comparison compare(const Pattern& first, const Pattern& second, const Limits& limits = {});
/// The same for automata of any kind.
Comparison compare(const Automaton& first, const Automaton& second, const Limits& limits = {});

} // namespace regauto
