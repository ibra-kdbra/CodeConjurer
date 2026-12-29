// Problems on amounts, and on numbers without a list.
#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "core/big.hpp"
#include "core/steps.hpp"
#include "core/wide.hpp"

namespace algo {

// The squares of a shortest sum for number (not negative), largest first, the
// largest possible one at each place.
std::vector<std::int64_t> fewestSquares(std::int64_t number, const Steps& steps = {});

// Coins that are used `count` times each.
struct CoinStack {
    std::int64_t coin;
    std::int64_t count;
};

// The usual coins and notes for `change`, largest first.
const std::vector<std::int64_t>& usualCoins();

// Smallest number of coins, always taking the largest one that fits. Only right
// for sets like usualCoins().
std::vector<CoinStack> changeLargestFirst(std::int64_t amount, const std::vector<std::int64_t>& coins,
                                          const Steps& steps = {});

// Smallest number of coins for any set of positive coins; nothing if the amount
// cannot be paid. The table must not need more than memory bytes.
std::optional<std::vector<CoinStack>> changeByTable(std::int64_t amount, std::vector<std::int64_t> coins,
                                                    std::uint64_t memory, const Steps& steps = {});
// Entries of the table that changeByTable() fills, times the number of coins.
double changeTableCost(std::int64_t amount, std::vector<std::int64_t> coins);

// Number of ways to pay amount with any number of each coin.
Big waysToChange(std::int64_t amount, std::vector<std::int64_t> coins, std::uint64_t memory, const Steps& steps = {});

Big factorial(std::int64_t number, const Steps& steps = {});
// Number of decimal digits of the factorial, about.
double factorialDigits(std::int64_t number);

// The product, calculated with nothing but additions.
Big multiplyByAddition(const Big& a, const Big& b, const Steps& steps = {});

// Fewest steps from number (1 or more) down to 1, if an even number is halved and
// an odd one is changed by one.
std::uint64_t stepsToOne(Big number, const Steps& steps = {});

// Calls receiver with each balanced sequence of `pairs` pairs of brackets, in order,
// until it returns false.
void balancedBrackets(std::size_t pairs, const std::function<bool(const std::string&)>& receiver);

// How many such sequences there are.
Big countBalancedBrackets(std::uint32_t pairs, const Steps& steps = {});

} // namespace algo
