#include "behavioral/lessons.hpp"
#include "behavioral/strategy.hpp"
#include "tests/support.hpp"

#include <gtest/gtest.h>

#include <optional>
#include <random>

namespace {

using namespace patterns::strategy;
using support::contains;
using support::message_of;
using Outcome = Change::Outcome;
using List = std::vector<Coins>;

support::Result run(std::vector<std::string> arguments) {
    arguments.insert(arguments.begin(), {"run", "strategy"});
    return support::run({patterns::behavioral_lessons()}, arguments);
}

Till till_of(const List& coins) {
    Till till;
    for (const Coins& same : coins) till.add(same);
    return till;
}

TEST(StrategyTest, SceneOfTheReadme) {
    const std::string expected =
        "greedy  4 1 1        3 coins\n"
        "fewest  3 3          2 coins\n"
        "most    1 1 1 3      4 coins\n";
    EXPECT_EQ(run({"--amount", "6", "--till", "4x2,3x4,1x5"}).out, expected);
    EXPECT_EQ(run({}).out, expected);
    EXPECT_EQ(run({"--strategy", "fewest"}).out, "fewest  3 3          2 coins\n");
}

TEST(StrategyTest, GettingStuckIsNotTheSameAsImpossible) {
    EXPECT_EQ(run({"--till", "4x1,3x2"}).out,
              "greedy finds no way\nfewest  3 3          2 coins\nmost    3 3          2 coins\n");
    const std::string nothing =
        "greedy finds no way\nfewest proves that it is impossible\nmost proves that it is impossible\n";
    EXPECT_EQ(run({"--till", "4x2,5x1"}).out, nothing);
    EXPECT_EQ(run({"--till", ""}).out, nothing);
    EXPECT_EQ(run({"--till", "1x5"}).out, nothing);  // more than there is
    EXPECT_EQ(run({"--till", "7x1"}).out, nothing);
}

TEST(StrategyTest, ManyCoinsAreWrittenLikeTheTill) {
    EXPECT_EQ(run({"--amount", "12", "--till", "1x12", "--strategy", "most"}).out,
              "most    1 1 1 1 1 1 1 1 1 1 1 1  12 coins\n");
    EXPECT_EQ(run({"--amount", "16", "--till", "3x1,1x20", "--strategy", "greedy"}).out,
              "greedy  3x1 1x13     14 coins\n");
    EXPECT_EQ(run({"--amount", "1", "--till", "1x1", "--strategy", "greedy"}).out, "greedy  1            1 coin\n");
}

TEST(StrategyTest, TheTill) {
    Till till = till_of({{3, 1}, {10, 2}, {3, 4}, {1, 1}});
    EXPECT_EQ(till.coins(), (List{{10, 2}, {3, 5}, {1, 1}}));
    for (const Coins wrong : {Coins{0, 1}, {1, 0}, {-1, 1}, {1, -1}, {100'001, 1}, {5, 1'000'001}, {3, 999'996}}) {
        EXPECT_THROW(till.add(wrong), std::invalid_argument) << wrong.value << 'x' << wrong.count;
    }
    for (const Coins wrong : {Coins{3, 6}, {4, 1}, {3, -1}}) EXPECT_THROW(till.take(wrong), std::invalid_argument);
    EXPECT_EQ(till.coins(), (List{{10, 2}, {3, 5}, {1, 1}}));
    till.take({3, 0});
    till.take({3, 5});
    EXPECT_EQ(till.coins(), (List{{10, 2}, {1, 1}}));

    Till full;
    for (int value = 1; value <= 20; ++value) full.add({value, 1});
    EXPECT_THROW(full.add({21, 1}), std::invalid_argument);
    full.add({20, 1});  // no new value
    EXPECT_EQ(full.coins().front(), (Coins{20, 2}));
}

/// All ways to pay, tried one after another. Gives the smallest and the largest number of coins.
void try_all(const List& till, std::size_t kind, int amount, int coins, std::optional<std::pair<int, int>>& found) {
    if (amount == 0) {
        if (!found) found = {coins, coins};
        found->first = std::min(found->first, coins);
        found->second = std::max(found->second, coins);
        return;
    }
    if (kind == till.size()) return;
    for (int count = 0; count <= till[kind].count && count * till[kind].value <= amount; ++count) {
        try_all(till, kind + 1, amount - count * till[kind].value, coins + count, found);
    }
}

/// The coins are in the till and have the right sum.
void check_payment(const Till& till, int amount, const Change& change) {
    Till rest = till;
    long long sum = 0;
    for (const Coins& coins : change.coins) {
        EXPECT_GT(coins.count, 0);
        rest.take(coins);  // throws if they are not there
        sum += static_cast<long long>(coins.value) * coins.count;
    }
    EXPECT_EQ(sum, amount);
}

TEST(StrategyTest, ComparedWithAllPossibilities) {
    std::mt19937 random(8);
    int stuck = 0;
    int impossible = 0;
    int better = 0;
    for (int round = 0; round < 4000; ++round) {
        List coins;
        for (std::size_t kinds = random() % 5; coins.size() < kinds;) {
            coins.push_back({1 + static_cast<int>(random() % 12), 1 + static_cast<int>(random() % 5)});
        }
        const Till till = till_of(coins);
        const int amount = 1 + static_cast<int>(random() % 60);
        std::optional<std::pair<int, int>> all;
        try_all(till.coins(), 0, amount, 0, all);

        const Change greedy = LargestFirst().choose(till, amount);
        const Change fewest = FewestCoins().choose(till, amount);
        const Change most = MostCoins().choose(till, amount);
        if (!all) {
            ++impossible;
            EXPECT_EQ(greedy.outcome, Outcome::no_way_found);
            EXPECT_EQ(fewest.outcome, Outcome::impossible);
            EXPECT_EQ(most.outcome, Outcome::impossible);
            continue;
        }
        ASSERT_EQ(fewest.outcome, Outcome::found);
        ASSERT_EQ(most.outcome, Outcome::found);
        EXPECT_EQ(fewest.count(), all->first);
        EXPECT_EQ(most.count(), all->second);
        check_payment(till, amount, fewest);
        check_payment(till, amount, most);
        if (greedy.outcome != Outcome::found) {
            ++stuck;
            continue;
        }
        check_payment(till, amount, greedy);
        EXPECT_GE(greedy.count(), all->first);
        EXPECT_LE(greedy.count(), all->second);
        if (greedy.count() > all->first) ++better;
    }
    // The random tills must contain all cases that matter.
    EXPECT_GT(stuck, 100);
    EXPECT_GT(impossible, 100);
    EXPECT_GT(better, 20);
}

TEST(StrategyTest, AmongEqualWaysTheLargestCoinsAreTaken) {
    // 9 1 and 5 5 are two coins each.
    EXPECT_EQ(FewestCoins().choose(till_of({{9, 1}, {5, 2}, {1, 1}}), 10).coins, (List{{9, 1}, {1, 1}}));
}

TEST(StrategyTest, TheLargestInputIsQuick) {
    Till till;
    for (int value = 1; value <= 20; ++value) till.add({value, Till::most_of_one});
    EXPECT_EQ(FewestCoins().choose(till, 100'000).coins, (List{{20, 5000}}));
    EXPECT_EQ(MostCoins().choose(till, 100'000).coins, (List{{1, 100'000}}));
    EXPECT_EQ(LargestFirst().choose(till, 100'000).count(), 5000);
    Till large;
    for (int value = 0; value < 20; ++value) large.add({100'000 - value, 3});
    EXPECT_EQ(FewestCoins().choose(large, 99'999).coins, (List{{99'999, 1}}));
    EXPECT_EQ(MostCoins().choose(large, 1000).outcome, Outcome::impossible);
}

TEST(StrategyTest, TheCashDeskGivesItsCoinsAway) {
    CashDesk desk(till_of({{4, 1}, {3, 2}}), std::make_unique<LargestFirst>());
    EXPECT_EQ(desk.pay(6).outcome, Outcome::no_way_found);
    EXPECT_EQ(desk.till().coins(), (List{{4, 1}, {3, 2}}));  // nothing is missing after a failure
    desk.use(std::make_unique<FewestCoins>());
    EXPECT_EQ(desk.pay(6).coins, List({{3, 2}}));
    EXPECT_EQ(desk.till().coins(), List({{4, 1}}));
    EXPECT_EQ(desk.pay(6).outcome, Outcome::impossible);
    EXPECT_THROW(desk.use(nullptr), std::invalid_argument);
    EXPECT_EQ(desk.pay(4).count(), 1);  // still has its old rule
    EXPECT_THROW(CashDesk(Till(), nullptr), std::invalid_argument);
    for (const int wrong : {0, -1, 100'001}) EXPECT_THROW(desk.pay(wrong), std::invalid_argument);
}

/// A rule from outside, and one that names coins which are not there.
class Inventive : public ChangeRule {
public:
    std::string name() const override { return "inventive"; }

private:
    Change find(const Till&, int amount) const override { return {Outcome::found, {{1, 1}, {amount, 1}}}; }
};

TEST(StrategyTest, ARuleCannotSpoilTheTill) {
    CashDesk desk(till_of({{1, 1}}), std::make_unique<Inventive>());
    EXPECT_THROW(desk.pay(5), std::invalid_argument);
    EXPECT_EQ(desk.till().coins(), List({{1, 1}}));
}

TEST(StrategyTest, WrongOptions) {
    EXPECT_EQ(run({"--strategy", "clever"}).status, 1);
    EXPECT_TRUE(contains(run({"--strategy", "clever"}).err, "known are greedy, fewest, most"));
    for (const char* wrong : {"0", "100001", "6x", "", "-6"}) EXPECT_EQ(run({"--amount", wrong}).status, 2) << wrong;
    for (const char* wrong :
         {"0x1", "1x0", "x", "4", "4x", "4x2,", ",", "4x2;3x4", "100001x1", "1x1000001", "-4x2", "4x-2"}) {
        const auto result = run({"--till", wrong});
        EXPECT_EQ(result.status, 2) << wrong;
        EXPECT_TRUE(contains(result.err, "option --till")) << result.err;
    }
    EXPECT_EQ(run({"--till", "4x1,4x1,3x1", "--amount", "8", "--strategy", "greedy"}).out,
              "greedy  4 4          2 coins\n");
    std::string many = "1x1";
    for (int value = 2; value <= 21; ++value) many += "," + std::to_string(value) + "x1";
    EXPECT_EQ(run({"--till", many}).status, 1);
    EXPECT_TRUE(contains(run({"--till", many}).err, "20 different values"));
}

}  // namespace
