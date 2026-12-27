// Tests of the internals below the solver: long arithmetic and the decomposition of sparse matrices.

#include <random>

#include "exact.hpp"
#include "sparse_lu.hpp"
#include "support.hpp"

namespace nodewise::detail {
namespace {

TEST(Wide, KeepsThirtyDigits) {
    const Wide third = Wide(1) / Wide(3);
    EXPECT_LT(magnitude(third * Wide(3) - Wide(1)), 1e-31);
    EXPECT_EQ((Wide(1e18) + Wide(1e-12) - Wide(1e18)).hi, 1e-12);
    EXPECT_EQ((Wide(0.1) * Wide(0.1) - Wide(0.1 * 0.1)).hi, std::fma(0.1, 0.1, -(0.1 * 0.1)));
    Wide sum;
    for (int i = 1; i <= 1000; ++i) sum += Wide(1) / (Wide(i) * Wide(i + 1));  // 1 - 1/1001
    EXPECT_LT(magnitude(sum - Wide(1000) / Wide(1001)), 1e-29);
}

TEST(Wide, ComplexNumbers) {
    const WideComplex a(Wide(1) / Wide(3), Wide(-7));
    const WideComplex b(Wide(2), Wide(1) / Wide(7));
    EXPECT_LT(magnitude(a * b / b - a), 1e-30);
    EXPECT_LT(magnitude(b * a / a - b), 1e-30);
    const WideComplex square = WideComplex(Wide(0), Wide(1)) * WideComplex(Wide(0), Wide(1));
    EXPECT_EQ(square.re.hi, -1);
    EXPECT_EQ(square.im.hi, 0);
}

std::vector<Wide> solve(int size, const std::vector<std::pair<int, int>>& places, const std::vector<Wide>& values, std::vector<Wide> right) {
    SparseLu<Wide> lu(size, places);
    if (!lu.factor(values)) return {};
    lu.solve(right);
    return right;
}

TEST(SparseLu, NeedsPivots) {
    // Zeros on the whole diagonal.
    const auto x = solve(3, {{0, 1}, {1, 2}, {2, 0}}, {2, 4, 8}, {2, 8, 24});
    ASSERT_EQ(x.size(), 3U);
    EXPECT_EQ(x[0].hi, 3);
    EXPECT_EQ(x[1].hi, 1);
    EXPECT_EQ(x[2].hi, 2);
}

TEST(SparseLu, ReportsAnUndeterminedUnknown) {
    SparseLu<Wide> dependent(2, {{0, 0}, {0, 1}, {1, 0}, {1, 1}});
    EXPECT_FALSE(dependent.factor({1, 2, 3, 6}));
    EXPECT_GE(dependent.failed_column(), 0);
    EXPECT_LT(dependent.failed_column(), 2);
    EXPECT_TRUE(dependent.factor({1, 2, 3, 5}));
    SparseLu<Wide> empty_column(2, {{0, 0}, {1, 0}});
    EXPECT_FALSE(empty_column.factor({1, 1}));
    EXPECT_EQ(empty_column.failed_column(), 1);
    SparseLu<Wide> zeros(1, {{0, 0}});
    EXPECT_FALSE(zeros.factor({0}));
}

TEST(SparseLu, SolutionsFitTheEquations) {
    std::mt19937 engine(3);
    int solved[3] = {};
    for (int round = 0; round < 200; ++round) {
        const int size = 1 + static_cast<int>(engine() % 40);
        std::vector<std::pair<int, int>> places;
        std::vector<Wide> values;
        for (int row = 0; row < size; ++row) {
            for (int column = 0; column < size; ++column) {
                if (row != column && engine() % 6 != 0) continue;
                places.emplace_back(row, column);
                values.emplace_back(static_cast<double>(engine() % 2000) / 1000 - 1 + (row == column ? 3 : 0));
            }
        }
        SparseLu<Wide> lu(size, places);
        // The second and third factorization use the order of the first; the third has to give it up.
        for (int turn = 0; turn < 3; ++turn) {
            std::vector<Wide> changed = values;
            for (std::size_t i = 0; i < places.size(); ++i) {
                if (turn == 1) changed[i] = changed[i] * Wide(1.25) + Wide(0.001);
                if (turn == 2 && places[i].first == places[i].second && places[i].first % 3 == 0) changed[i] = 1e-9;
            }
            if (!lu.factor(changed)) continue;
            std::vector<Wide> right(static_cast<std::size_t>(size));
            for (Wide& entry : right) entry = static_cast<double>(engine() % 1000);
            std::vector<Wide> x = right;
            lu.solve(x);
            // Put into the equations, the solution has to fit to nearly all digits of the terms.
            std::vector<double> largest(static_cast<std::size_t>(size), 1e-10);
            for (std::size_t i = 0; i < places.size(); ++i) {
                const auto row = static_cast<std::size_t>(places[i].first);
                const Wide term = changed[i] * x[static_cast<std::size_t>(places[i].second)];
                right[row] -= term;
                largest[row] = std::max(largest[row], magnitude(term));
            }
            for (std::size_t i = 0; i < right.size(); ++i) EXPECT_LE(magnitude(right[i]), 1e-22 * largest[i]) << round << " " << turn;
            ++solved[turn];
        }
    }
    for (const int count : solved) EXPECT_GT(count, 150);
}

TEST(ExactFractions, CheckTheChecker) {
    const auto solution = test::solve_exactly(test::read("V1 a 0 10\nR1 a x 1\nR2 a y 2\nR3 x 0 3\nR4 y 0 4\nR5 x y 5\n"));
    ASSERT_TRUE(solution);
    EXPECT_EQ(solution->voltages, (std::vector<double>{10, 126.0 / 17, 116.0 / 17}));
    EXPECT_EQ(solution->currents[0], -71.0 / 17);
    EXPECT_FALSE(test::solve_exactly(test::read("V1 a 0 1\nV2 a 0 1\n")));
    EXPECT_FALSE(test::solve_exactly(test::read("V1 a 0 1\nR1 x y 1\n")));
    EXPECT_THROW(test::Fraction(1, __int128(1) << 100) * test::Fraction(1, __int128(3) << 100), test::FractionOverflow);
}

}  // namespace
}  // namespace nodewise::detail
