// Number of ways to give change.
//
// Idea: allow the coins one after the other. With no coin there is one way for the
// amount 0 and none for the others. When coin c is added, a way for x either does
// not use it (counted already), or it uses it at least once and is a way for x - c:
//     ways(x) = ways(x) + ways(x - c), for x = c, c + 1, ...
// Taking the coins in the outer loop is what makes 1 + 2 and 2 + 1 the same way.
//
// The numbers may get very large. For the amount n and the coins c1, c2, ... there
// are at most (n/c1 + 1) * (n/c2 + 1) * ... ways, so the number of 64 bit groups for
// each entry is known in advance and the table is one flat array.
//
// Time O(amount * coins * groups), memory O(amount * groups).
#include "methods/amounts.hpp"

#include <algorithm>
#include <cmath>
#include <numeric>

#include "methods/limit.hpp"

namespace algo {

Big waysToChange(std::int64_t amount, std::vector<std::int64_t> coins, std::uint64_t memory, const Steps& steps) {
    std::sort(coins.begin(), coins.end());
    coins.erase(std::unique(coins.begin(), coins.end()), coins.end());

    // Only multiples of the common divisor can be paid.
    std::int64_t divisor = 0;
    for (const std::int64_t coin : coins) divisor = std::gcd(divisor, coin);
    if (divisor == 0) return Big(amount == 0 ? 1 : 0); // no coins
    if (amount % divisor != 0) return Big(0);

    const std::uint64_t entries = static_cast<std::uint64_t>(amount / divisor) + 1;
    double bits = 1;
    for (const std::int64_t coin : coins) bits += std::log2(static_cast<double>(amount / coin) + 1.0) + 1e-6;
    const std::size_t groups = static_cast<std::size_t>(bits / 64) + 1;
    if (entries > memory / 8 / groups)
        throw LimitError("the table would need " + std::to_string(entries) + " entries of " +
                         std::to_string(groups * 8) + " bytes");

    std::vector<std::uint64_t> ways(entries * groups, 0);
    ways[0] = 1;
    for (const std::int64_t coin : coins) {
        const std::uint64_t c = static_cast<std::uint64_t>(coin / divisor);
        for (std::uint64_t x = c; x < entries; ++x) {
            std::uint64_t* target = &ways[x * groups];
            const std::uint64_t* source = &ways[(x - c) * groups];
            std::uint64_t carry = 0;
            for (std::size_t g = 0; g < groups; ++g) {
                const std::uint64_t sum = target[g] + carry;
                carry = sum < carry ? 1 : 0;
                target[g] = sum + source[g];
                carry += target[g] < sum ? 1 : 0;
            }
        }
        if (steps) {
            std::vector<Big> row;
            for (std::uint64_t x = 0; x < entries; ++x)
                row.push_back(Big::fromBinary({ways.begin() + static_cast<std::ptrdiff_t>(x * groups),
                                               ways.begin() + static_cast<std::ptrdiff_t>((x + 1) * groups)}));
            steps("with coin " + std::to_string(coin) + ": " + joinText(row));
        }
    }
    return Big::fromBinary({ways.end() - static_cast<std::ptrdiff_t>(groups), ways.end()});
}

} // namespace algo
