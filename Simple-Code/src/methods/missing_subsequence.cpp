// Shortest subsequence of a that is not a subsequence of b.
//
// Idea: to test whether a text is a subsequence of b, one takes for each character
// the next place in b where it occurs. Let S(i, j) be the length of a shortest
// answer that uses a from position i on, when b is already used up to position j.
//   - a[i] is not used:   S(i+1, j)
//   - a[i] is used:       1, if a[i] does not occur in b from j on. Then we are done.
//                         1 + S(i+1, k+1) otherwise, where k is its next place in b.
// The smaller one is S(i, j). Behind the end of a there is no answer.
//
// The table is filled from the end. For the first text in order, the walk starts at
// S(0, 0) and takes in each step the smallest character that keeps the length.
//
// Time O(n * m), memory O(n * m) for the table.
#include "methods/texts.hpp"

#include <algorithm>
#include <cstdint>
#include <map>
#include <vector>

#include "core/utf8.hpp"
#include "methods/limit.hpp"

namespace algo {

std::optional<std::u32string> shortestMissingSubsequence(const std::u32string& a, const std::u32string& b,
                                                         const Steps& steps) {
    const std::size_t n = a.size();
    const std::size_t m = b.size();
    using Length = std::uint16_t; // an answer is never longer than n and never longer than m + 1
    const Length none = 65535;
    if (std::min(n, m) > 65533) throw LimitError("both texts have more than 65533 characters");

    std::vector<Length> table((n + 1) * (m + 1), none);
    const auto length = [&](std::size_t i, std::size_t j) -> Length& { return table[i * (m + 1) + j]; };

    for (std::size_t i = n; i-- > 0;) {
        std::size_t next = m; // place of a[i] in b at or behind j, m if there is none
        for (std::size_t j = m + 1; j-- > 0;) {
            if (j < m && b[j] == a[i]) next = j;
            Length used = 1;
            if (next < m) {
                const Length rest = length(i + 1, next + 1);
                used = rest == none ? none : static_cast<Length>(rest + 1);
            }
            length(i, j) = std::min(length(i + 1, j), used);
        }
        if (steps) {
            std::string line = encodeUtf8(a[i]) + " :";
            for (std::size_t j = 0; j <= m; ++j)
                line += length(i, j) == none ? " -" : " " + std::to_string(length(i, j));
            steps(line);
        }
    }
    if (length(0, 0) == none) return std::nullopt;

    std::u32string answer;
    std::size_t i = 0;
    std::size_t j = 0;
    for (Length left = length(0, 0); left > 0; --left) {
        // The first place of a character in a leaves the most for the rest.
        std::map<char32_t, std::size_t> firstPlace;
        for (std::size_t k = i; k < n; ++k) firstPlace.emplace(a[k], k);
        for (const auto& [character, place] : firstPlace) {
            const std::size_t found = b.find(character, j);
            const bool missing = found == std::u32string::npos;
            if (missing ? left == 1 : length(place + 1, found + 1) == left - 1) {
                answer += character;
                i = place + 1;
                j = missing ? m : found + 1;
                break;
            }
        }
    }
    return answer;
}

} // namespace algo
