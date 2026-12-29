// Commands for the problems on amounts and single numbers.
#include <algorithm>
#include <cmath>

#include "console/memory_guard.hpp"
#include "console/problem.hpp"
#include "core/number.hpp"
#include "methods/amounts.hpp"
#include "methods/limit.hpp"

namespace algo {
namespace {

constexpr Limits kCoins{1, kNotNegative.largest};

void runSquares(Call& call) {
    const std::int64_t number = call.input.number("the number", {0, 1000000000000});
    call.input.finish();
    const std::vector<std::int64_t> summands = fewestSquares(number, call.steps);
    call.answer.result(static_cast<std::uint64_t>(summands.size()));
    call.answer.detail("summands", summands);
}

void runChangeWays(Call& call) {
    const std::int64_t amount = call.input.number("the amount", kNotNegative);
    const std::vector<std::int64_t> coins = call.input.list("coins", kCoins);
    call.input.finish();
    if (static_cast<double>(amount) * 8 < static_cast<double>(memoryLeft())) // otherwise there is no work
        call.announceWork(static_cast<double>(amount) * static_cast<double>(coins.size()), 1.4e8);
    call.answer.result(waysToChange(amount, coins, memoryLeft(), call.steps));
}

std::vector<std::int64_t> coinOption(const std::string& text) {
    std::vector<std::int64_t> coins;
    std::string part;
    for (const char c : text + ",") {
        if (c != ',' && c != ' ') {
            part += c;
            continue;
        }
        if (part.empty() && c == ' ') continue;
        std::int64_t coin = 0;
        if (parseNumber(part, coin) != NumberState::Good)
            throw InputError("--coins needs whole numbers separated by commas; " + quoted(part) + " is none");
        if (coin < 1) throw InputError("--coins: a coin must be at least 1, not " + std::to_string(coin));
        coins.push_back(coin);
        part.clear();
    }
    return coins;
}

void runChange(Call& call) {
    constexpr std::int64_t kLongestWay = 10000000;
    const bool usual = !call.has("--coins");
    const std::vector<std::int64_t> coins = usual ? usualCoins() : coinOption(call.options.at("--coins"));
    const std::int64_t amount = call.input.number("the amount", kNotNegative);
    call.input.finish();

    std::vector<CoinStack> stacks;
    if (usual) {
        stacks = changeLargestFirst(amount, coins, call.steps);
    } else {
        const double cost = changeTableCost(amount, coins);
        if (cost / static_cast<double>(coins.size()) * 4 < static_cast<double>(memoryLeft()))
            call.announceWork(cost, 9e8);
        auto found = changeByTable(amount, coins, memoryLeft(), call.steps);
        if (!found) return call.answer.none();
        stacks = std::move(*found);
    }
    std::int64_t count = 0;
    for (const CoinStack& stack : stacks) count += stack.count;
    call.answer.result(count);
    if (call.answer.quiet()) return;
    if (count > kLongestWay)
        throw LimitError(std::to_string(count) + " coins are too many for a list; -q prints only their number");
    std::vector<std::int64_t> list;
    list.reserve(static_cast<std::size_t>(count));
    for (const CoinStack& stack : stacks) list.insert(list.end(), static_cast<std::size_t>(stack.count), stack.coin);
    call.answer.detail("coins", list);
}

void runFactorial(Call& call) {
    const std::int64_t number = call.input.number("the number", kNotNegative);
    call.input.finish();
    const double digits = factorialDigits(number);
    // The number itself, its text and the answer.
    if (digits * 5 > static_cast<double>(memoryLeft())) throw LimitError("the result has too many digits");
    const double factorsAtOnce = std::max(1.0, std::floor(9.6 / std::log10(static_cast<double>(number) + 2)));
    call.announceWork(static_cast<double>(number) / factorsAtOnce * digits / 18, 6e8);
    call.answer.result(factorial(number, call.steps));
}

void runMultiply(Call& call) {
    const Big a = call.input.bigNumber("the first factor");
    const Big b = call.input.bigNumber("the second factor");
    call.input.finish();
    const double shorter = static_cast<double>(std::min(a.groupCount(), b.groupCount()));
    const double longer = static_cast<double>(std::max(a.groupCount(), b.groupCount()));
    call.announceWork(shorter * 9 * 8.5 * (longer + shorter / 2), 2e8);
    call.answer.result(multiplyByAddition(a, b, call.steps));
}

void runReduce(Call& call) {
    const Big number = call.input.bigNumber("the number");
    if (number < Big(1)) call.input.fail("the number must be at least 1");
    call.input.finish();
    const double groups = static_cast<double>(number.groupCount());
    call.announceWork(groups * 30 * groups / 2, 1.4e8);
    call.answer.result(stepsToOne(number, call.steps));
}

void runBrackets(Call& call) {
    const std::int64_t pairs = call.input.number("the number of pairs", kNotNegative);
    call.input.finish();
    const double digits = static_cast<double>(pairs) * std::log10(4.0);
    if (digits * 5 > static_cast<double>(memoryLeft()) || pairs > 1000000000) throw LimitError("too many pairs");

    if (call.has("--count")) {
        call.announceWork(static_cast<double>(pairs) * digits / 9 / 2 * 3, 2.6e8);
        return call.answer.result(countBalancedBrackets(static_cast<std::uint32_t>(pairs), call.steps));
    }
    const double sequences = std::pow(4.0, static_cast<double>(std::min<std::int64_t>(pairs, 400))) /
                             std::pow(static_cast<double>(pairs) + 1, 1.5) / 1.7;
    call.announceWork(sequences * (static_cast<double>(pairs) + 15), 9e8);

    // The sequences are written while they are found, and not kept.
    const bool json = call.answer.json();
    if (json) writeOut("{\"problem\":\"brackets\",\"result\":[");
    std::uint64_t number = 0;
    std::string line;
    balancedBrackets(static_cast<std::size_t>(pairs), [&](const std::string& sequence) {
        ++number;
        line = json ? (number > 1 ? ",\"" : "\"") : "";
        line += sequence;
        line += json ? '"' : '\n';
        writeOut(line);
        if (call.steps) call.steps(std::to_string(number) + ": " + sequence);
        return !call.answer.quiet();
    });
    if (json) writeOut("]}\n");
}

} // namespace

std::vector<Problem> amountProblems() {
    const std::string group = "Amounts and numbers";
    return {
        {"squares", group, "fewest squares with a given sum", false, {}, runSquares},
        {"change-ways", group, "number of ways to give change", true, {}, runChangeWays},
        {"change", group, "change with the fewest coins", false,
         {{"--coins", "LIST", "the coins, separated by commas (default: 1,2,5,10,20,50,100,200,500,2000)"}},
         runChange},
        {"factorial", group, "1 * 2 * 3 * ... * N", false, {}, runFactorial},
        {"multiply", group, "product of two numbers, by addition only", false, {}, runMultiply},
        {"reduce", group, "fewest steps from N down to 1", false, {}, runReduce},
        {"brackets", group, "all balanced sequences of brackets", false,
         {{"--count", "", "print only how many there are"}}, runBrackets},
    };
}

} // namespace algo
