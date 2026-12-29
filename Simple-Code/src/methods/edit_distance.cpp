// Edit distance (Levenshtein distance).
//
// Idea: let D(i, j) be the distance of the first i characters of a and the first
// j characters of b. Look at the last step of a cheapest way:
//   - delete a[i-1]:                 D(i-1, j) + 1
//   - insert b[j-1]:                 D(i, j-1) + 1
//   - replace a[i-1] by b[j-1]:      D(i-1, j-1) + 1, or + 0 if they are equal
// The smallest of the three is D(i, j). The first row and column are 0, 1, 2, ...
// because an empty text needs one insertion for each character.
//
// Only the row before the current one is ever read, so one row is enough.
// Time O(n * m), memory O(min(n, m)).
#include "methods/texts.hpp"

#include "core/utf8.hpp"

#include <algorithm>
#include <vector>

namespace algo {

std::size_t editDistance(const std::u32string& a, const std::u32string& b, const Steps& steps) {
    if (b.size() > a.size()) return editDistance(b, a, steps); // the distance is symmetric

    std::vector<std::size_t> row(b.size() + 1);
    for (std::size_t j = 0; j <= b.size(); ++j) row[j] = j;
    if (steps) steps("  : " + joinText(row));

    for (std::size_t i = 1; i <= a.size(); ++i) {
        std::size_t diagonal = row[0]; // D(i-1, j-1)
        row[0] = i;
        for (std::size_t j = 1; j <= b.size(); ++j) {
            const std::size_t above = row[j]; // D(i-1, j)
            const std::size_t replaced = diagonal + (a[i - 1] == b[j - 1] ? 0 : 1);
            row[j] = std::min({replaced, above + 1, row[j - 1] + 1});
            diagonal = above;
        }
        if (steps) steps(encodeUtf8(a[i - 1]) + " : " + joinText(row));
    }
    return row[b.size()];
}

} // namespace algo
