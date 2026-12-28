#include "strategy.hpp"

#include "common/errors.hpp"
#include "common/text.hpp"
#include "common/trace.hpp"

#include <algorithm>
#include <deque>
#include <limits>
#include <ostream>
#include <stdexcept>

namespace patterns::strategy {

bool operator==(const Coins& a, const Coins& b) { return a.value == b.value && a.count == b.count; }

void Till::add(Coins coins) {
    if (coins.value < 1 || coins.value > largest_value) {
        throw std::invalid_argument("a coin has a value from 1 to " + std::to_string(largest_value));
    }
    const auto place =
        std::find_if(coins_.begin(), coins_.end(), [&](const Coins& own) { return own.value <= coins.value; });
    const bool known = place != coins_.end() && place->value == coins.value;
    if (coins.count < 1 || coins.count > most_of_one - (known ? place->count : 0)) {
        throw std::invalid_argument("a till has room for 1 to " + std::to_string(most_of_one) + " coins of the value " +
                                    std::to_string(coins.value));
    }
    if (known) {
        place->count += coins.count;
    } else if (coins_.size() == most_values) {
        throw std::invalid_argument("a till has room for " + std::to_string(most_values) + " different values");
    } else {
        coins_.insert(place, coins);
    }
}

void Till::take(Coins coins) {
    const auto place =
        std::find_if(coins_.begin(), coins_.end(), [&](const Coins& own) { return own.value == coins.value; });
    if (place == coins_.end() || coins.count < 0 || coins.count > place->count) {
        throw std::invalid_argument("the till does not have so many coins of the value " + std::to_string(coins.value));
    }
    place->count -= coins.count;
    if (place->count == 0) coins_.erase(place);
}

long long Change::count() const {
    long long sum = 0;
    for (const Coins& same : coins) sum += same.count;
    return sum;
}

Change ChangeRule::choose(const Till& till, int amount) const {
    if (amount < 1 || amount > largest_amount) {
        throw std::invalid_argument("change can be given for 1 to " + std::to_string(largest_amount));
    }
    return find(till, amount);
}

Change LargestFirst::find(const Till& till, int amount) const {
    Change change{Change::Outcome::found, {}};
    for (const Coins& own : till.coins()) {
        const int count = std::min(own.count, amount / own.value);
        if (count > 0) change.coins.push_back({own.value, count});
        amount -= count * own.value;
    }
    if (amount > 0) return {Change::Outcome::no_way_found, {}};
    return change;
}

namespace {

/// Tries, in effect, all ways to pay. `price` is what one coin costs: 1 leads to the fewest coins, -1 to the most.
///
/// Looks at one value after the other, from the smallest to the largest, and keeps for each amount the cheapest way
/// to pay it with the values so far. With c coins of the value v in the till, an amount a can be made from any of
/// a, a - v, a - 2v ... a - cv. These are neighbours in the row of all amounts with the same rest of a / v, so the
/// cheapest of them is the smallest number in a window that moves along the row. That needs one step for each amount,
/// however many coins there are.
Change cheapest(const Till& till, int amount, int price) {
    constexpr long long nothing = std::numeric_limits<long long>::max();
    const auto size = static_cast<std::size_t>(amount) + 1;
    const std::vector<Coins>& own = till.coins();
    std::vector<long long> best(size, nothing);
    best[0] = 0;
    std::vector<std::vector<int>> used(own.size(), std::vector<int>(size, 0));

    struct Candidate {
        int coins;       // of this value, if the row is paid with them from its beginning
        long long cost;  // without these coins, so that candidates can be compared
    };
    std::deque<Candidate> window;  // the costs grow from the front to the back, so the front is the cheapest
    for (std::size_t kind = own.size(); kind-- > 0;) {
        const auto value = static_cast<std::size_t>(own[kind].value);
        const std::vector<long long> before = best;
        for (std::size_t rest = 0; rest < value && rest < size; ++rest) {
            window.clear();
            int coins = 0;
            for (std::size_t sum = rest; sum < size; sum += value, ++coins) {
                if (before[sum] != nothing) {
                    const long long cost = before[sum] - static_cast<long long>(coins) * price;
                    // An older candidate of the same cost stays: it leads to more coins of this larger value.
                    while (!window.empty() && window.back().cost > cost) window.pop_back();
                    window.push_back({coins, cost});
                }
                while (!window.empty() && window.front().coins < coins - own[kind].count) window.pop_front();
                if (window.empty()) {
                    best[sum] = nothing;
                    continue;
                }
                best[sum] = window.front().cost + static_cast<long long>(coins) * price;
                used[kind][sum] = coins - window.front().coins;
            }
        }
    }
    if (best.back() == nothing) return {Change::Outcome::impossible, {}};

    Change change{Change::Outcome::found, {}};
    for (std::size_t kind = 0; kind < own.size(); ++kind) {
        const int count = used[kind][static_cast<std::size_t>(amount)];
        if (count > 0) change.coins.push_back({own[kind].value, count});
        amount -= count * own[kind].value;
    }
    return change;
}

}  // namespace

Change FewestCoins::find(const Till& till, int amount) const { return cheapest(till, amount, 1); }

Change MostCoins::find(const Till& till, int amount) const {
    Change change = cheapest(till, amount, -1);
    std::reverse(change.coins.begin(), change.coins.end());  // the small ones first, they are what it is about
    return change;
}

CashDesk::CashDesk(Till till, std::unique_ptr<const ChangeRule> rule) : till_(std::move(till)) { use(std::move(rule)); }

void CashDesk::use(std::unique_ptr<const ChangeRule> rule) {
    if (rule == nullptr) throw std::invalid_argument("a cash desk needs a rule for giving change");
    trace::say("the cash desk gets the rule \"", rule->name(), "\"");
    rule_ = std::move(rule);
}

Change CashDesk::pay(int amount) {
    trace::say("the cash desk asks \"", rule_->name(), "\" for coins with the sum ", amount);
    Change change = rule_->choose(till_, amount);
    Till rest = till_;
    for (const Coins& coins : change.coins) rest.take(coins);  // a rule could name coins that are not there
    till_ = std::move(rest);
    return change;
}

namespace {

/// "3 3 1", or "3x2000 1x1" like in the option --till if there are too many for a line.
std::string in_words(const Change& change) {
    std::vector<std::string> parts;
    const bool one_by_one = change.count() <= 12;
    for (const Coins& coins : change.coins) {
        const std::string value = std::to_string(coins.value);
        if (one_by_one) {
            parts.insert(parts.end(), static_cast<std::size_t>(coins.count), value);
        } else {
            parts.push_back(value + 'x' + std::to_string(coins.count));
        }
    }
    return text::joined(parts, " ");
}

Till read_till(const std::string& list) {
    Till till;
    if (list.empty()) return till;
    for (const std::string& part : text::split(list, ',')) {
        const auto [value, count] = checked_pair("till", part, 'x', {1, Till::largest_value}, {1, Till::most_of_one});
        till.add({value, count});
    }
    return till;
}

}  // namespace

std::vector<Option> options() {
    return {Option::number("amount", "what has to be paid", {1, ChangeRule::largest_amount}).with_default("6"),
            Option::text("till", "LIST", "the coins, VALUExNUMBER each, at most 20 values").with_default("4x2,3x4,1x5"),
            Option::text("strategy", "NAME", "greedy, fewest or most; without it all three, one after another")};
}

void run(const Options& options, Console& console) {
    std::vector<std::unique_ptr<const ChangeRule>> rules;
    rules.push_back(std::make_unique<LargestFirst>());
    rules.push_back(std::make_unique<FewestCoins>());
    rules.push_back(std::make_unique<MostCoins>());
    if (options.given("strategy")) {
        const std::string& name = options.text("strategy");
        const auto other = [&name](const auto& rule) { return rule->name() != name; };
        rules.erase(std::remove_if(rules.begin(), rules.end(), other), rules.end());
        if (rules.empty())
            throw InputError("unknown strategy " + text::quoted(name) + "; known are greedy, fewest, most");
    }

    const Till till = read_till(options.text("till"));
    const auto amount = static_cast<int>(options.number("amount"));
    for (auto& rule : rules) {
        const std::string name = rule->name();
        const Change change = CashDesk(till, std::move(rule)).pay(amount);
        if (change.outcome == Change::Outcome::no_way_found) {
            console.out << name << " finds no way\n";
        } else if (change.outcome == Change::Outcome::impossible) {
            console.out << name << " proves that it is impossible\n";
        } else {
            console.out << text::padded(name, 6) << "  " << text::padded(in_words(change), 11) << "  "
                        << text::counted(static_cast<std::size_t>(change.count()), "coin") << '\n';
        }
    }
}

}  // namespace patterns::strategy
