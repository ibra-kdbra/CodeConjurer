// Problems on two texts. Texts are sequences of code points.
#pragma once

#include <cstddef>
#include <optional>
#include <string>

#include "core/steps.hpp"

namespace algo {

// Fewest insertions, deletions and replacements that turn a into b.
std::size_t editDistance(const std::u32string& a, const std::u32string& b, const Steps& steps = {});

// One longest text that is a subsequence of a and of b.
std::u32string longestCommonSubsequence(const std::u32string& a, const std::u32string& b, const Steps& steps = {});

// The shortest subsequence of a that is not a subsequence of b, and of several
// the first in code point order. Nothing if every subsequence of a is one of b.
std::optional<std::u32string> shortestMissingSubsequence(const std::u32string& a, const std::u32string& b,
                                                         const Steps& steps = {});

} // namespace algo
