// Factorial: 1 * 2 * 3 * ... * N, and 1 for N = 0.
//
// The product outgrows 64 bits at N = 21. Big keeps the digits in groups of nine, and
// multiplying it by a small number goes once over all groups.
//
// Several factors are first joined to one that still has 32 bits (for example
// 13 * 14 * 15 * 16 = 43680). This saves passes and changes nothing in the result.
//
// Time O(N * digits), memory O(digits).
#include "methods/amounts.hpp"

#include <cmath>
#include <limits>

#include "methods/limit.hpp"

namespace algo {

double factorialDigits(std::int64_t number) {
    if (number < 2) return 1;
    return std::lgamma(static_cast<double>(number) + 1) / std::log(10.0) + 1;
}

Big factorial(std::int64_t number, const Steps& steps) {
    const std::uint64_t largestFactor = std::numeric_limits<std::uint32_t>::max();
    if (number > static_cast<std::int64_t>(largestFactor)) throw LimitError("the result has too many digits");
    Big product(1);
    std::uint64_t joined = 1;
    for (std::uint64_t factor = 2; factor <= static_cast<std::uint64_t>(number); ++factor) {
        if (joined * factor > largestFactor || steps) {
            product.multiplyBy(static_cast<std::uint32_t>(joined));
            joined = 1;
        }
        joined *= factor;
        if (steps) {
            const Big next = Big(product).multiplyBy(static_cast<std::uint32_t>(joined));
            steps(std::to_string(factor) + "! = " + next.toString());
        }
    }
    return product.multiplyBy(static_cast<std::uint32_t>(joined));
}

} // namespace algo
