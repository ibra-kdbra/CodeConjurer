// Fewest squares with a given sum.
//
// A table with an entry for every number up to N is too large for N = 10^12. Two
// old theorems make it unnecessary:
//   - Lagrange: four squares are enough for every number.
//   - Legendre: three are enough unless N = 4^a * (8b + 7).
// So the number of squares is 1 if N is a square, 2 if N - x^2 is a square for some
// x, 4 if N has Legendre's form, and otherwise 3.
//
// The summands are found from the largest one down: x is tried from sqrt(N)
// downwards until the rest can be written with one square less. As x is close to
// sqrt(N), the rest is small, and the search ends soon. Only multiples of high powers
// of 4 have too few sums for that: 4^18 * 7 has three, 2^17 times the ones of 28. So
// the factor 4 is taken out first where it can be.
//
// Time O(sqrt(N)) for the test with two squares, memory O(1).
#include "methods/amounts.hpp"

#include <algorithm>

namespace algo {
namespace {

// The largest r with r * r <= number, for numbers up to 10^18, without floating point.
std::int64_t squareRoot(std::int64_t number) {
    std::int64_t low = 0;
    std::int64_t high = 1000000001;
    while (high - low > 1) {
        const std::int64_t middle = low + (high - low) / 2;
        if (middle * middle <= number) low = middle;
        else high = middle;
    }
    return low;
}

bool needsFourSquares(std::int64_t number) {
    if (number == 0) return false;
    while (number % 4 == 0) number /= 4;
    return number % 8 == 7;
}

// The larger root of number = x^2 + y^2 with x as large as possible, y > 0; 0 if there is none.
std::int64_t largerOfTwoRoots(std::int64_t number) {
    std::int64_t x = squareRoot(number);
    std::int64_t y = 1;
    while (x >= y) { // the sum grows with y and shrinks with x: each number is met once
        const std::int64_t sum = x * x + y * y;
        if (sum == number) return x;
        if (sum > number) --x;
        else ++y;
    }
    return 0;
}

bool isSquare(std::int64_t number) {
    const std::int64_t root = squareRoot(number);
    return root * root == number;
}

int countSquares(std::int64_t number) {
    if (number == 0) return 0;
    if (isSquare(number)) return 1;
    if (largerOfTwoRoots(number) != 0) return 2;
    return needsFourSquares(number) ? 4 : 3;
}

// The root of the largest summand, if number is a sum of `count` squares, 3 or 4, but not of fewer.
std::int64_t largestRoot(std::int64_t number, int count) {
    // Divided by 8, a square leaves 0, 1 or 4. So three squares whose sum is a multiple of 4 are
    // all even, and also four squares whose sum is a multiple of 8.
    std::int64_t factor = 1;
    while (number % (count == 3 ? 4 : 8) == 0) {
        number /= 4;
        factor *= 2;
    }
    // The rest cannot be a sum of too few squares, because number is none.
    std::int64_t root = squareRoot(number);
    if (count == 4) {
        while (needsFourSquares(number - root * root)) --root;
    } else {
        while (largerOfTwoRoots(number - root * root) == 0) --root;
    }
    return factor * root;
}

} // namespace

std::vector<std::int64_t> fewestSquares(std::int64_t number, const Steps& steps) {
    std::vector<std::int64_t> summands;
    int left = countSquares(number);
    if (steps) steps(std::to_string(number) + " needs " + std::to_string(left) + " squares");
    while (left > 0) {
        const std::int64_t root = left == 1   ? squareRoot(number)
                                  : left == 2 ? largerOfTwoRoots(number)
                                              : largestRoot(number, left);
        summands.push_back(root * root);
        number -= root * root;
        --left;
        if (steps) steps("take " + std::to_string(root * root) + ", rest " + std::to_string(number));
    }
    return summands;
}

} // namespace algo
