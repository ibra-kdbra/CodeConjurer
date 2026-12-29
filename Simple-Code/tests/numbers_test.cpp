// Tests of Wide, Big, the conversions, and the problems on amounts and single numbers.
#include <gtest/gtest.h>

#include <algorithm>
#include <functional>
#include <limits>
#include <map>
#include <set>

#include "core/big.hpp"
#include "core/number.hpp"
#include "core/utf8.hpp"
#include "core/wide.hpp"
#include "methods/amounts.hpp"
#include "methods/limit.hpp"
#include "random.hpp"

using namespace algo;

namespace {

constexpr std::int64_t kMin = std::numeric_limits<std::int64_t>::min();
constexpr std::int64_t kMax = std::numeric_limits<std::int64_t>::max();
constexpr std::uint64_t kMemory = std::uint64_t{1} << 28;

Big big(const std::string& text) {
    Big value;
    EXPECT_TRUE(Big::parse(text, value)) << text;
    return value;
}

// Schoolbook product of two numbers without a sign, digit by digit.
std::string digitProduct(const std::string& a, const std::string& b) {
    std::vector<int> digits(a.size() + b.size(), 0);
    for (std::size_t i = a.size(); i-- > 0;)
        for (std::size_t j = b.size(); j-- > 0;) digits[i + j + 1] += (a[i] - '0') * (b[j] - '0');
    for (std::size_t i = digits.size() - 1; i > 0; --i) {
        digits[i - 1] += digits[i] / 10;
        digits[i] %= 10;
    }
    std::string text;
    for (const int digit : digits)
        if (digit != 0 || !text.empty()) text += static_cast<char>('0' + digit);
    return text.empty() ? "0" : text;
}

std::string randomDigits(Random& random, std::size_t size) {
    std::string text(1, static_cast<char>('0' + random.integer(1, 9)));
    while (text.size() < size) text += static_cast<char>('0' + random.integer(0, 9));
    return text;
}

} // namespace

TEST(Wide, SumsOfTheLargestNumbers) {
    Wide sum;
    for (int i = 0; i < 1000; ++i) sum += Wide(kMax);
    EXPECT_EQ(sum.toString(), "9223372036854775807000");
    for (int i = 0; i < 2000; ++i) sum += Wide(kMin);
    EXPECT_EQ(sum.toString(), "-9223372036854775809000");
    EXPECT_EQ(Wide(kMin).toString(), "-9223372036854775808");
    EXPECT_EQ((-Wide(kMin)).toString(), "9223372036854775808");
    EXPECT_EQ(Wide(0).toString(), "0");
    EXPECT_EQ((Wide(5) - Wide(5)).toString(), "0");
}

TEST(Wide, AgreesWithBig) {
    Random random(1);
    for (int i = 0; i < 20000; ++i) {
        const std::int64_t a = random.between(kMin, kMax);
        const std::int64_t b = i % 3 == 0 ? random.between(-5, 5) : random.between(kMin, kMax);
        const std::int64_t c = random.between(kMin, kMax);
        const Wide wide = Wide(a) + Wide(b) - Wide(c);
        const Big number = Big(a) + Big(b) - Big(c);
        ASSERT_EQ(wide.toString(), number.toString());
        ASSERT_EQ(wide < Wide(a), number < Big(a));
        ASSERT_EQ(wide == Wide(a), number == Big(a));
        ASSERT_EQ(wide.isNegative(), number.isNegative());
        ASSERT_EQ((-wide).toString(), (-number).toString());
        if (wide.fitsInt64()) {
            ASSERT_EQ(std::to_string(wide.toInt64()), number.toString());
        }
    }
}

TEST(Big, ParsesAndPrints) {
    for (const char* text : {"0", "7", "-7", "999999999", "1000000000", "-1000000000", "100000000000000000001"})
        EXPECT_EQ(big(text).toString(), text);
    EXPECT_EQ(big("+000012").toString(), "12");
    EXPECT_EQ(big("-0").toString(), "0");
    Big value;
    for (const char* text : {"", "-", "+", "--1", "1-", "1.5", "0x10", " 1", "1e5"})
        EXPECT_FALSE(Big::parse(text, value)) << text;
    EXPECT_EQ(Big(kMin).toString(), "-9223372036854775808");
}

TEST(Big, SumOfDigits) {
    Random random(2);
    for (int i = 0; i < 5000; ++i) {
        // a + b - b is a, and a - b is -(b - a), for numbers of very different sizes.
        const Big a = big((i % 2 != 0 ? "-" : "") + randomDigits(random, random.size(1, 40)));
        const Big b = big((i % 3 != 0 ? "-" : "") + randomDigits(random, random.size(1, 40)));
        ASSERT_EQ(((a + b) - b).toString(), a.toString());
        ASSERT_EQ((a - b).toString(), (-(b - a)).toString());
        ASSERT_EQ(a < b, (a - b).isNegative());
        ASSERT_TRUE((a - a).isZero());
        Big twice = a;
        twice += twice;
        ASSERT_EQ(twice.toString(), (a + a).toString());
        ASSERT_EQ(twice.divideBy(2), 0u);
        ASSERT_EQ(twice.toString(), a.toString());
    }
}

TEST(Numbers, Parse) {
    std::int64_t value = 0;
    EXPECT_EQ(parseNumber("9223372036854775807", value), NumberState::Good);
    EXPECT_EQ(value, kMax);
    EXPECT_EQ(parseNumber("-9223372036854775808", value), NumberState::Good);
    EXPECT_EQ(value, kMin);
    EXPECT_EQ(parseNumber("+5", value), NumberState::Good);
    EXPECT_EQ(parseNumber("9223372036854775808", value), NumberState::OutOfRange);
    for (const char* text : {"", "+", "-", "+-5", "-+5", "5x", "0x10", "1.5", " 5", "5 ", "1e3"})
        EXPECT_EQ(parseNumber(text, value), NumberState::NotANumber) << text;
}

TEST(Utf8, RoundTripAndErrors) {
    std::u32string text;
    EXPECT_EQ(decodeUtf8("a\xC3\xB6\xE2\x82\xAC\xF0\x9F\x99\x82", text), kUtf8Good);
    EXPECT_EQ(text, U"a\u00F6\u20AC\U0001F642");
    EXPECT_EQ(encodeUtf8(text), "a\xC3\xB6\xE2\x82\xAC\xF0\x9F\x99\x82");
    const std::pair<const char*, std::size_t> wrong[] = {
        {"a\x80", 1},          // a continuation byte alone
        {"\xC0\xAF", 0},       // overlong
        {"\xE0\x80\xAF", 0},   // overlong
        {"\xED\xA0\x80", 0},   // surrogate
        {"\xF4\x90\x80\x80", 0}, // above U+10FFFF
        {"ab\xE2\x82", 2},     // cut off
        {"\xFF", 0}};
    for (const auto& [bytes, place] : wrong) {
        text.clear();
        EXPECT_EQ(decodeUtf8(bytes, text), place) << bytes;
    }
    // Every code point survives.
    for (char32_t c = 1; c <= 0x10FFFF; c += c < 0x900 ? 1 : 97) {
        if (c >= 0xD800 && c <= 0xDFFF) continue;
        text.clear();
        ASSERT_EQ(decodeUtf8(encodeUtf8(c), text), kUtf8Good);
        ASSERT_EQ(text, std::u32string(1, c));
    }
}

// -- Squares -----------------------------------------------------------------------------

TEST(Squares, AgreeWithATableAndAreTheLargestPossible) {
    constexpr std::int64_t limit = 6000;
    std::vector<int> fewest(limit + 1, 0);
    for (std::int64_t n = 1; n <= limit; ++n) {
        fewest[static_cast<std::size_t>(n)] = 5;
        for (std::int64_t r = 1; r * r <= n; ++r)
            fewest[static_cast<std::size_t>(n)] =
                std::min(fewest[static_cast<std::size_t>(n)], fewest[static_cast<std::size_t>(n - r * r)] + 1);
    }
    for (std::int64_t n = 0; n <= limit; ++n) {
        const std::vector<std::int64_t> summands = fewestSquares(n);
        ASSERT_EQ(summands.size(), static_cast<std::size_t>(fewest[static_cast<std::size_t>(n)])) << n;
        std::int64_t rest = n;
        for (const std::int64_t square : summands) {
            // The largest square that leaves a rest with one square less.
            std::int64_t root = 0;
            for (std::int64_t r = 1; r * r <= rest; ++r)
                if (fewest[static_cast<std::size_t>(rest - r * r)] + 1 == fewest[static_cast<std::size_t>(rest)]) root = r;
            ASSERT_EQ(square, root * root) << n;
            rest -= square;
        }
        ASSERT_EQ(rest, 0) << n;
    }
}

TEST(Squares, LargeNumbers) {
    Random random(3);
    for (int i = 0; i < 300; ++i) {
        const std::int64_t n = i == 0 ? 1000000000000 : random.between(999000000000, 1000000000000);
        const auto summands = fewestSquares(n);
        ASSERT_LE(summands.size(), 4u);
        std::int64_t sum = 0;
        for (const std::int64_t square : summands) sum += square;
        ASSERT_EQ(sum, n);
        ASSERT_TRUE(std::is_sorted(summands.rbegin(), summands.rend()));
    }
    EXPECT_EQ(fewestSquares(4 * 4 * 4 * 4 * 7).size(), 4u);
}

// These numbers have only a few sums, far away from the largest square below them.
TEST(Squares, MultiplesOfPowersOfFour) {
    constexpr std::int64_t half = std::int64_t{1} << 18;
    constexpr std::int64_t part = half * half;
    EXPECT_EQ(fewestSquares(part * 7), (std::vector<std::int64_t>{part * 25 / 4, part / 4, part / 4, part / 4}));
    EXPECT_EQ(fewestSquares(part * 12), (std::vector<std::int64_t>{part * 4, part * 4, part * 4}));
    EXPECT_EQ(fewestSquares(part * 14), (std::vector<std::int64_t>{part * 9, part * 4, part}));
}

// -- Change ------------------------------------------------------------------------------

TEST(Change, AgreesWithTryingEverything) {
    Random random(4);
    for (int i = 0; i < 2000; ++i) {
        const std::int64_t amount = random.between(0, 60);
        const std::vector<std::int64_t> coins = random.list(random.size(1, 4), 1, 15);
        // Layers of all sums that n coins can make.
        std::set<std::int64_t> sums{0};
        int fewest = -1;
        for (int n = 0; n <= 60; ++n) {
            if (sums.count(amount) != 0) {
                fewest = n;
                break;
            }
            std::set<std::int64_t> next;
            for (const std::int64_t sum : sums)
                for (const std::int64_t coin : coins)
                    if (sum + coin <= amount) next.insert(sum + coin);
            sums = std::move(next);
        }
        const auto stacks = changeByTable(amount, coins, kMemory);
        ASSERT_EQ(stacks.has_value(), fewest >= 0);
        if (!stacks) continue;
        std::int64_t count = 0;
        std::int64_t sum = 0;
        std::int64_t last = kMax;
        for (const CoinStack& stack : *stacks) {
            ASSERT_NE(std::find(coins.begin(), coins.end(), stack.coin), coins.end());
            ASSERT_LT(stack.coin, last); // largest first, each kind once
            ASSERT_GT(stack.count, 0);
            last = stack.coin;
            count += stack.count;
            sum += stack.coin * stack.count;
        }
        ASSERT_EQ(sum, amount);
        ASSERT_EQ(count, fewest);
    }
}

TEST(Change, LargeAmountsNeedASmallTable) {
    // Compared with a plain table over the whole amount.
    Random random(5);
    for (int i = 0; i < 300; ++i) {
        const std::vector<std::int64_t> coins = random.list(random.size(1, 4), 1, 30);
        const std::int64_t amount = random.between(3000, 4000);
        std::vector<int> fewest(static_cast<std::size_t>(amount) + 1, 1000000);
        fewest[0] = 0;
        for (std::size_t x = 1; x < fewest.size(); ++x)
            for (const std::int64_t coin : coins)
                if (static_cast<std::size_t>(coin) <= x)
                    fewest[x] = std::min(fewest[x], fewest[x - static_cast<std::size_t>(coin)] + 1);
        const auto stacks = changeByTable(amount, coins, 4096); // too small for the plain table
        ASSERT_EQ(stacks.has_value(), fewest.back() < 1000000);
        if (!stacks) continue;
        std::int64_t count = 0;
        for (const CoinStack& stack : *stacks) count += stack.count;
        ASSERT_EQ(count, fewest.back());
    }
    const auto huge = changeByTable(kMax, {3, 5}, kMemory);
    ASSERT_TRUE(huge.has_value());
    EXPECT_THROW(changeByTable(kMax, {999999937, 1000000007}, kMemory), LimitError);
    EXPECT_FALSE(changeByTable(7, {6, 4}, kMemory).has_value());
}

TEST(Change, TheUsualCoinsAllowTakingTheLargestFirst) {
    for (std::int64_t amount = 0; amount <= 5000; ++amount) {
        std::int64_t first = 0;
        for (const CoinStack& stack : changeLargestFirst(amount, usualCoins())) first += stack.count;
        std::int64_t table = 0;
        const auto best = changeByTable(amount, usualCoins(), kMemory);
        for (const CoinStack& stack : best.value()) table += stack.count;
        ASSERT_EQ(first, table) << amount;
    }
}

TEST(ChangeWays, AgreeWithCountingThem) {
    Random random(6);
    const std::function<std::int64_t(std::int64_t, const std::vector<std::int64_t>&, std::size_t)> count =
        [&](std::int64_t rest, const std::vector<std::int64_t>& coins, std::size_t from) -> std::int64_t {
        if (from == coins.size()) return rest == 0 ? 1 : 0;
        std::int64_t ways = 0;
        for (; rest >= 0; rest -= coins[from]) ways += count(rest, coins, from + 1);
        return ways;
    };
    for (int i = 0; i < 1500; ++i) {
        const std::int64_t amount = random.between(0, 60);
        const std::vector<std::int64_t> given = random.list(random.size(0, 4), 1, 12);
        const std::set<std::int64_t> different(given.begin(), given.end());
        const std::vector<std::int64_t> coins(different.begin(), different.end());
        ASSERT_EQ(waysToChange(amount, given, kMemory).toString(), std::to_string(count(amount, coins, 0)));
    }
}

TEST(ChangeWays, LargeResults) {
    const std::vector<std::int64_t> coins{1, 2, 5, 10, 20, 50, 100, 200};
    EXPECT_EQ(waysToChange(1000, coins, kMemory).toString(), "321335886");
    EXPECT_EQ(waysToChange(100000, coins, kMemory).toString(), "10056050940818192726001");
    EXPECT_EQ(waysToChange(0, coins, kMemory).toString(), "1");
    EXPECT_EQ(waysToChange(kMax - 7, {(kMax - 7)}, kMemory).toString(), "1");
    EXPECT_EQ(waysToChange(7, {2, 4}, kMemory).toString(), "0");
    EXPECT_THROW(waysToChange(kMax, coins, kMemory), LimitError);
}

// -- Single numbers ----------------------------------------------------------------------

TEST(Factorial, ProductDigitByDigit) {
    std::string expected = "1";
    for (int n = 0; n <= 200; ++n) {
        if (n > 0) expected = digitProduct(expected, std::to_string(n));
        ASSERT_EQ(factorial(n).toString(), expected) << n;
        ASSERT_NEAR(factorialDigits(n), static_cast<double>(expected.size()), 2);
    }
    const std::string large = factorial(10000).toString();
    EXPECT_EQ(large.size(), 35660u);
    EXPECT_EQ(large.substr(0, 20), "28462596809170545189");
}

TEST(Multiply, AgreesWithTheSchoolMethod) {
    Random random(7);
    for (int i = 0; i < 2000; ++i) {
        const std::string a = randomDigits(random, random.size(1, 40));
        const std::string b = randomDigits(random, random.size(1, 40));
        const bool negativeA = random.integer(0, 1) != 0;
        const bool negativeB = random.integer(0, 1) != 0;
        const Big product = multiplyByAddition(big((negativeA ? "-" : "") + a), big((negativeB ? "-" : "") + b));
        ASSERT_EQ(product.toString(), (negativeA != negativeB ? "-" : "") + digitProduct(a, b));
    }
    EXPECT_EQ(multiplyByAddition(Big(0), Big(-5)).toString(), "0");
    EXPECT_EQ(multiplyByAddition(Big(kMin), Big(kMin)).toString(), "85070591730234615865843651857942052864");
}

TEST(Reduce, AgreesWithBreadthFirstSearch) {
    // Distances to 1, calculated from 1 upwards over all numbers up to a limit.
    constexpr std::size_t limit = 20000;
    std::vector<std::uint64_t> steps(limit + 2, 0);
    // An odd n needs steps(n +- 1) and these need steps((n +- 1) / 2), which are smaller.
    for (std::size_t n = 2; n <= limit; ++n) {
        if (n % 2 == 0) steps[n] = steps[n / 2] + 1;
        else if (n == 3) steps[n] = 2;
        else steps[n] = 2 + std::min(steps[(n - 1) / 2], steps[(n + 1) / 2]);
        ASSERT_EQ(stepsToOne(Big(static_cast<std::int64_t>(n))), steps[n]) << n;
    }
    EXPECT_EQ(stepsToOne(Big(1)), 0u);
    EXPECT_EQ(stepsToOne(Big(23)), 6u);
    EXPECT_EQ(stepsToOne(Big(2147483647)), 32u);
}

TEST(Brackets, AllSequencesInOrder) {
    for (std::size_t pairs = 0; pairs <= 9; ++pairs) {
        // All 2^(2n) sequences are tried.
        std::vector<std::string> expected;
        for (std::size_t bits = 0; bits < (std::size_t{1} << (2 * pairs)); ++bits) {
            std::string text;
            int open = 0;
            bool good = true;
            for (std::size_t i = 2 * pairs; i-- > 0 && good;) {
                const bool close = ((bits >> i) & 1u) != 0;
                text += close ? ')' : '(';
                open += close ? -1 : 1;
                good = open >= 0;
            }
            if (good && open == 0) expected.push_back(text);
        }
        std::vector<std::string> found;
        balancedBrackets(pairs, [&](const std::string& sequence) {
            found.push_back(sequence);
            return true;
        });
        ASSERT_EQ(found, expected);
        ASSERT_EQ(countBalancedBrackets(static_cast<std::uint32_t>(pairs)).toString(), std::to_string(found.size()));
    }
    EXPECT_EQ(countBalancedBrackets(40).toString(), "2622127042276492108820");
    int calls = 0;
    balancedBrackets(20, [&](const std::string&) { return ++calls < 3; });
    EXPECT_EQ(calls, 3);
}
