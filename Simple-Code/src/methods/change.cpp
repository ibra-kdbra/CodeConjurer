// Change with as few coins as possible.
//
// Largest first: always take the largest coin that still fits. This is right for
// the usual sets (1, 2, 5, 10, 20, ...), but not for every set: with 1, 7, 10 it pays
// 14 as 10 + 1 + 1 + 1 + 1 and not as 7 + 7, and with 4, 6 it finds no way at all for 8.
//
// Table: let C(x) be the fewest coins for x. The last coin of a best way is some
// coin c, and the rest is paid best as well: C(x) = 1 + min C(x - c) over all coins.
//
// The table would be huge for a large amount. But a best way contains fewer than
// `top` coins that are not the largest coin `top`: among `top` such coins there is
// always a group whose sum is a multiple of `top` (two of the sums 0, c1, c1+c2, ...
// have the same remainder), and paying this group with the largest coin needs fewer.
// So these other coins pay at most (top - 1) * second, and everything above this
// can be paid with the largest coin at once.
//
// Time O(table * coins), memory O(table), with table = min(amount, top * second).
#include "methods/amounts.hpp"

#include <algorithm>
#include <limits>
#include <numeric>

#include "methods/limit.hpp"

namespace algo {
namespace {

constexpr std::uint32_t kNoWay = std::numeric_limits<std::uint32_t>::max();

struct Reduced {
    std::int64_t divisor = 1;            // common divisor of all coins
    std::vector<std::int64_t> coins;     // divided by it, largest first
    std::int64_t largestCount = 0;       // largest coins that are paid at once
    std::int64_t rest = 0;               // amount that is left for the table
};

Reduced reduceAmount(std::int64_t amount, std::vector<std::int64_t> coins) {
    std::sort(coins.begin(), coins.end(), std::greater<>());
    coins.erase(std::unique(coins.begin(), coins.end()), coins.end());
    Reduced result;
    result.divisor = 0;
    for (const std::int64_t coin : coins) result.divisor = std::gcd(result.divisor, coin);
    for (const std::int64_t coin : coins) result.coins.push_back(coin / result.divisor);
    result.rest = amount / result.divisor;

    const std::int64_t top = result.coins[0];
    const std::int64_t second = result.coins.size() > 1 ? result.coins[1] : 0;
    const std::int64_t largest = std::numeric_limits<std::int64_t>::max();
    if (second == 0 || top - 1 <= largest / second) {
        const std::int64_t others = (top - 1) * second;
        if (result.rest > others) {
            const std::int64_t above = result.rest - others;
            result.largestCount = above / top + (above % top != 0 ? 1 : 0);
            // Rounding up may go below zero only if the amount itself is smaller than one coin.
            if (result.largestCount > result.rest / top) result.largestCount = result.rest / top;
            result.rest -= result.largestCount * top;
        }
    }
    return result;
}

} // namespace

const std::vector<std::int64_t>& usualCoins() {
    static const std::vector<std::int64_t> coins{2000, 500, 200, 100, 50, 20, 10, 5, 2, 1};
    return coins;
}

std::vector<CoinStack> changeLargestFirst(std::int64_t amount, const std::vector<std::int64_t>& coins,
                                          const Steps& steps) {
    std::vector<CoinStack> used;
    for (const std::int64_t coin : coins) {
        if (amount < coin) continue;
        used.push_back({coin, amount / coin});
        amount %= coin;
        if (steps)
            steps(std::to_string(used.back().count) + " x " + std::to_string(coin) + ", rest " + std::to_string(amount));
    }
    return used;
}

double changeTableCost(std::int64_t amount, std::vector<std::int64_t> coins) {
    const Reduced reduced = reduceAmount(amount, std::move(coins));
    return (static_cast<double>(reduced.rest) + 1) * static_cast<double>(reduced.coins.size());
}

std::optional<std::vector<CoinStack>> changeByTable(std::int64_t amount, std::vector<std::int64_t> coins,
                                                    std::uint64_t memory, const Steps& steps) {
    const Reduced reduced = reduceAmount(amount, std::move(coins));
    if (amount % reduced.divisor != 0) return std::nullopt;
    const std::uint64_t rest = static_cast<std::uint64_t>(reduced.rest);
    if (rest >= memory / sizeof(std::uint32_t) || rest >= kNoWay - 1)
        throw LimitError("the table for these coins would need " + std::to_string(rest) + " entries of 4 bytes");
    if (steps && reduced.largestCount > 0)
        steps(std::to_string(reduced.largestCount) + " x " + std::to_string(reduced.coins[0] * reduced.divisor) +
              " are part of a best way in any case");

    std::vector<std::uint32_t> fewest(rest + 1, kNoWay);
    fewest[0] = 0;
    for (std::uint64_t x = 1; x <= rest; ++x) {
        for (const std::int64_t coin : reduced.coins) {
            const std::uint64_t c = static_cast<std::uint64_t>(coin);
            if (c <= x && fewest[x - c] != kNoWay) fewest[x] = std::min(fewest[x], fewest[x - c] + 1);
        }
        if (steps)
            steps(std::to_string(static_cast<std::int64_t>(x) * reduced.divisor) + ": " +
                  (fewest[x] == kNoWay ? "-" : std::to_string(fewest[x])));
    }
    if (fewest[rest] == kNoWay) return std::nullopt;

    std::vector<CoinStack> used;
    if (reduced.largestCount > 0) used.push_back({reduced.coins[0] * reduced.divisor, reduced.largestCount});
    std::uint64_t x = rest;
    for (const std::int64_t coin : reduced.coins) { // the order of the coins of a way is free: largest first
        const std::uint64_t c = static_cast<std::uint64_t>(coin);
        std::int64_t count = 0;
        while (x >= c && fewest[x - c] != kNoWay && fewest[x - c] + 1 == fewest[x]) {
            x -= c;
            ++count;
        }
        if (count == 0) continue;
        if (!used.empty() && used.back().coin == coin * reduced.divisor) used.back().count += count;
        else used.push_back({coin * reduced.divisor, count});
    }
    return used;
}

} // namespace algo
