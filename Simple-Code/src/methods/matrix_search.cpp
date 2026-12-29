// Search in a matrix whose rows and columns are ascending (staircase method).
//
// Idea: start in the upper right corner. If the element there is too large, everything
// below it is too large as well: go one column to the left. If it is too small, everything
// on its left is too small as well: go one row down. Each comparison removes a row or a
// column, so there are at most rows + columns - 1 of them.
//
// Time O(rows + columns), memory O(1).
#include "methods/lists.hpp"

namespace algo {

std::optional<Cell> firstUnsortedCell(const Matrix& matrix) {
    for (std::size_t r = 0; r < matrix.rows; ++r)
        for (std::size_t c = 0; c < matrix.columns; ++c)
            if ((c > 0 && matrix.at(r, c) < matrix.at(r, c - 1)) || (r > 0 && matrix.at(r, c) < matrix.at(r - 1, c)))
                return Cell{r, c};
    return std::nullopt;
}

std::optional<Cell> searchMatrix(const Matrix& matrix, std::int64_t value, const Steps& steps) {
    std::size_t row = 0;
    std::size_t end = matrix.columns; // the column that is looked at is end - 1
    while (row < matrix.rows && end > 0) {
        const std::int64_t found = matrix.at(row, end - 1);
        if (steps)
            steps("row " + std::to_string(row) + ", column " + std::to_string(end - 1) + ": " + std::to_string(found) +
                  (found == value  ? " = found"
                   : found > value ? " is too large, go left"
                                   : " is too small, go down"));
        if (found == value) return Cell{row, end - 1};
        if (found > value) --end;
        else ++row;
    }
    return std::nullopt;
}

} // namespace algo
