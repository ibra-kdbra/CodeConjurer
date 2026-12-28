#pragma once

#include "common/lesson.hpp"

#include <cstddef>
#include <iosfwd>
#include <memory>
#include <string>
#include <vector>

/// Strategy: a cash desk gives change, and the rule by which it chooses the coins can be exchanged.
namespace patterns::strategy {

/// Coins of the same value.
struct Coins {
    int value;
    int count;
};
bool operator==(const Coins& a, const Coins& b);

/// What is in the drawer: at most 20 different values, each at most `most_of_one` times.
class Till {
public:
    static constexpr std::size_t most_values = 20;
    static constexpr int largest_value = 100'000;
    static constexpr int most_of_one = 1'000'000;

    /// A value that is there already gets more coins. Throws std::invalid_argument for a value or number
    /// outside 1 to the limits above; the till stays as it was then.
    void add(Coins coins);
    /// Throws std::invalid_argument if there are not so many of this value.
    void take(Coins coins);

    const std::vector<Coins>& coins() const { return coins_; }  ///< the largest value first; none with 0 coins

private:
    std::vector<Coins> coins_;
};

/// The answer of a rule. That it finds no way is not the same as that there is none.
struct Change {
    enum class Outcome { found, no_way_found, impossible };

    Outcome outcome;
    std::vector<Coins> coins;  ///< in the order in which they are handed over; empty unless something was found

    long long count() const;
};

/// Role: strategy.
class ChangeRule {
public:
    static constexpr int largest_amount = 100'000;

    virtual ~ChangeRule() = default;
    virtual std::string name() const = 0;
    /// Coins from the till with the sum `amount`, from 1 to `largest_amount`; otherwise std::invalid_argument.
    Change choose(const Till& till, int amount) const;

private:
    virtual Change find(const Till& till, int amount) const = 0;
};

/// Role: concrete strategy. Always the largest coin that still fits. Quick, but it never takes a coin back, so it
/// may need too many of them or get stuck.
class LargestFirst : public ChangeRule {
public:
    std::string name() const override { return "greedy"; }

private:
    Change find(const Till& till, int amount) const override;
};

/// Role: concrete strategy. The smallest number of coins; among equal ones as many of the largest as possible.
class FewestCoins : public ChangeRule {
public:
    std::string name() const override { return "fewest"; }

private:
    Change find(const Till& till, int amount) const override;
};

/// Role: concrete strategy. As many coins as possible, to get rid of small change.
class MostCoins : public ChangeRule {
public:
    std::string name() const override { return "most"; }

private:
    Change find(const Till& till, int amount) const override;
};

/// Role: context. Pays from its till without knowing how the coins are chosen; it can be given another rule at any
/// time.
class CashDesk {
public:
    CashDesk(Till till, std::unique_ptr<const ChangeRule> rule);
    void use(std::unique_ptr<const ChangeRule> rule);  ///< throws std::invalid_argument for null

    /// Takes the coins out of the till. Without a way to pay, everything stays in it.
    Change pay(int amount);
    const Till& till() const { return till_; }

private:
    Till till_;
    std::unique_ptr<const ChangeRule> rule_;
};

std::vector<Option> options();
void run(const Options& options, Console& console);

}  // namespace patterns::strategy
