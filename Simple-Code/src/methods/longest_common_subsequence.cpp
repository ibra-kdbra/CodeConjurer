// Longest common subsequence.
//
// Idea: let L(i, j) be the length of a longest common subsequence of a from
// position i on and b from position j on.
//   - If a[i] == b[j], taking this pair is never wrong:   L(i, j) = 1 + L(i+1, j+1)
//   - otherwise one of the two characters is not used:    L(i, j) = max(L(i+1, j), L(i, j+1))
// The lengths need one row only. To find the text itself, the table keeps for each
// cell which case was used; walking along these notes from (0, 0) collects it.
//
// Time O(n * m), memory O(n * m) bytes for the notes.
#include "methods/texts.hpp"

#include <vector>

#include "core/utf8.hpp"

namespace algo {

std::u32string longestCommonSubsequence(const std::u32string& a, const std::u32string& b, const Steps& steps) {
    enum Move : unsigned char { TakeBoth, SkipA, SkipB };
    const std::size_t n = a.size();
    const std::size_t m = b.size();
    if (n == 0 || m == 0) return {};

    std::vector<unsigned char> moves(n * m);
    std::vector<std::size_t> row(m + 1, 0); // L(i+1, ...), becomes L(i, ...)
    for (std::size_t i = n; i-- > 0;) {
        std::size_t diagonal = row[m]; // L(i+1, j+1)
        for (std::size_t j = m; j-- > 0;) {
            const std::size_t below = row[j]; // L(i+1, j)
            if (a[i] == b[j]) {
                row[j] = diagonal + 1;
                moves[i * m + j] = TakeBoth;
            } else if (below >= row[j + 1]) {
                moves[i * m + j] = SkipA; // row[j] already has the right value
            } else {
                row[j] = row[j + 1];
                moves[i * m + j] = SkipB;
            }
            diagonal = below;
        }
        if (steps) steps(encodeUtf8(a[i]) + " : " + joinText(row));
    }

    std::u32string common;
    for (std::size_t i = 0, j = 0; i < n && j < m;) {
        const unsigned char move = moves[i * m + j];
        if (move == TakeBoth) common += a[i];
        if (move != SkipB) ++i;
        if (move != SkipA) ++j;
    }
    return common;
}

} // namespace algo
