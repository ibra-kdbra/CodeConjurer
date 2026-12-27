#pragma once

#include <cstddef>
#include <utility>
#include <vector>

#include "wide.hpp"

namespace nodewise::detail {

// Solves systems of linear equations whose matrix is mostly zero, by LU decomposition.
//
// The positions of the entries are fixed when the object is made; the values come with every factorization. The first
// one chooses an order of elimination that keeps new entries rare (H. M. Markowitz, 1957) among pivots that are not too
// small compared with their row. Later ones reuse that order, which is much faster, until a pivot becomes small.
template <class Number>
class SparseLu {
public:
    using Position = std::pair<int, int>;  // row, column

    SparseLu(int size, std::vector<Position> positions);

    // values[i] belongs to positions[i]; every position occurs only once. False when the matrix is singular to working
    // precision; failed_column() is then an unknown that the equations do not determine.
    bool factor(const std::vector<Number>& values);
    int failed_column() const { return failed_column_; }

    // Replaces the right-hand side by the solution. Only after factor() has returned true.
    void solve(std::vector<Number>& vector);

    // How far each entry of a solution can be from the exact one because of rounding.
    std::vector<double> rounding_errors(const std::vector<Number>& solution) const;

private:
    struct Entry {
        int column;
        Number value;
        double largest;  // of the numbers that value was calculated from
    };

    bool choose_order(const std::vector<Number>& values);
    void find_fill();
    bool eliminate(const std::vector<Number>& values, bool order_is_fresh);
    Number reduced(Number value, int begin, int end) const;

    int size_;
    std::vector<Position> positions_;
    int failed_column_ = -1;
    bool has_order_ = false;

    std::vector<int> pivot_row_;     // step -> row of the matrix
    std::vector<int> pivot_column_;  // step -> column of the matrix

    // Everything below counts rows and columns by step. Row k of the factors holds first the entries of L, then those
    // of U right of the diagonal, both in ascending order.
    std::vector<std::vector<std::pair<int, int>>> sources_;  // step of the row -> (step of the column, index of the value)
    std::vector<int> lower_begin_;
    std::vector<int> upper_begin_;
    std::vector<int> column_;
    std::vector<char> eliminates_;  // whether other rows are reduced with this one, so that its pivot matters to them
    std::vector<Number> value_;
    std::vector<Number> inverse_pivot_;
    std::vector<Number> work_;
    std::vector<double> largest_;  // of the numbers that work_ was calculated from
};

extern template class SparseLu<Wide>;
extern template class SparseLu<WideComplex>;

}  // namespace nodewise::detail
