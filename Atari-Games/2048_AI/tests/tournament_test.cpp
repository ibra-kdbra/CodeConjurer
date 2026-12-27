#include "tournament.h"

#include "failure.h"
#include "record.h"

#include <gtest/gtest.h>

#include <chrono>
#include <cmath>
#include <set>
#include <thread>

using namespace ai2048;

namespace {

TournamentResult played(const std::string& player, std::uint64_t games, int threads, std::uint64_t seed = 1)
{
    Tournament options;
    options.games = games;
    options.threads = threads;
    options.seed = seed;
    options.records = true;
    return run_tournament(choose_player(player), options);
}

std::vector<std::string> records_of(const TournamentResult& result)
{
    std::vector<std::string> records;
    for (const FinishedGame& game : result.games)
        records.push_back(game.record);
    return records;
}

} // namespace

TEST(Tournaments, SameGamesForAnyNumberOfThreads)
{
    // Players with and without random numbers, and with a memory that depends on what was calculated before.
    for (const char* player : {"random", "spamcorner", "rotating", "montecarlo:trials=2",
                               "randomtrials:depth=2,trials=2", "expectimax:depth=3,rating=corner,memory=1",
                               "expectimax:p=0.4,rating=corner", "minimax:depth=2"}) {
        const std::uint64_t games = std::string(player).find(':') == std::string::npos ? 100 : 4;
        const TournamentResult one = played(player, games, 1), four = played(player, games, 4);
        ASSERT_EQ(one.games.size(), games);
        EXPECT_EQ(records_of(one), records_of(four)) << player;
        ResultLine first = one.line(), second = four.line();
        first.seconds = second.seconds = first.thread_seconds = second.thread_seconds = 0;
        EXPECT_EQ(to_csv(first), to_csv(second));
    }
}

TEST(Tournaments, SameGamesOnEveryProcessor)
{
    // Known numbers: another rounding of the average values would lead to other moves somewhere in 20 games.
    const ResultLine line = played("expectimax:depth=2,rating=corner", 20, 2).line();
    EXPECT_EQ(line.total_score, 380276u);
    EXPECT_EQ(line.total_moves, 21135u);
}

TEST(Tournaments, EveryGameIsDifferent)
{
    const std::vector<std::string> records = records_of(played("random", 500, 4));
    EXPECT_EQ(std::set<std::string>(records.begin(), records.end()).size(), 500u);
    const std::vector<std::string> other = records_of(played("random", 500, 4, 2));
    std::set<std::string> both(records.begin(), records.end());
    both.insert(other.begin(), other.end());
    EXPECT_EQ(both.size(), 1000u) << "another seed gives other games";
}

TEST(Tournaments, MoreGamesBeginWithTheSameOnes)
{
    const std::vector<std::string> few = records_of(played("spamcorner", 10, 2)), many = records_of(played("spamcorner", 50, 3));
    EXPECT_TRUE(std::equal(few.begin(), few.end(), many.begin()));
}

TEST(Tournaments, StopsAndSaysSo)
{
    std::atomic<bool> stop{false};
    Tournament options;
    options.games = 1000000;
    options.threads = 3;
    options.stop = &stop;
    std::uint64_t seen = 0;
    options.progress = [&](std::uint64_t finished) {
        seen = finished;
        if (finished > 100)
            stop = true;
    };
    const TournamentResult result = run_tournament(choose_player("random"), options);
    EXPECT_FALSE(result.complete());
    EXPECT_GE(result.games.size(), seen);
    EXPECT_EQ(result.full_name(), "random (incomplete: " + std::to_string(result.games.size()) + " of 1000000)");
    EXPECT_EQ(result.line().name, result.full_name());
    EXPECT_NE(summary(result).find("incomplete"), std::string::npos);

    // A move that would take hours.
    stop = false;
    options.games = 3;
    options.progress = nullptr;
    std::thread later([&] {
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
        stop = true;
    });
    const auto start = std::chrono::steady_clock::now();
    const TournamentResult slow = run_tournament(choose_player("montecarlo:trials=1000000"), options);
    later.join();
    EXPECT_LT(std::chrono::steady_clock::now() - start, std::chrono::seconds(10));
    EXPECT_TRUE(slow.games.empty());
    EXPECT_NE(summary(slow).find("no finished game"), std::string::npos);
}

TEST(Tournaments, ProblemsOfAPlayerArrive)
{
    PlayerChoice broken = choose_player("random");
    broken.make = []() -> std::unique_ptr<Player> { throw FileFailure("lost"); };
    Tournament options;
    options.threads = 4;
    EXPECT_THROW(run_tournament(broken, options), FileFailure);
}

TEST(Tournaments, Summary)
{
    TournamentResult result;
    result.name = "x";
    result.games_asked = 4;
    result.games = {{100, 10, 5, ""}, {200, 20, 5, ""}, {300, 30, 6, ""}, {400, 40, 7, ""}};
    result.seconds = 0.5;
    result.thread_seconds = 1;
    EXPECT_EQ(summary(result), "x\n"
                               "  games   4 in 0.50 s, 10.000 ms per move\n"
                               "  score   mean 250, standard error 65, median 250\n"
                               "  moves   mean 25, median 25\n"
                               "  tile    games   share   95 % interval\n"
                               "  32          4  100.0 %   51.0 to 100.0 %\n"
                               "  64          2   50.0 %    15.0 to 85.0 %\n"
                               "  128         1   25.0 %     4.6 to 69.9 %\n");
}

TEST(Tournaments, SummaryOfAFastPlayer)
{
    TournamentResult result;
    result.games_asked = 1;
    result.games = {{100, 1000, 5, ""}};
    result.thread_seconds = 0.0001;
    EXPECT_NE(summary(result).find(" 0.100 microseconds per move\n"), std::string::npos);
}

TEST(Tournaments, IntervalOfAShare)
{
    // Reference values of Wilson's interval, calculated by hand from the formula with z = 1.959964.
    const Interval half = share_interval(50, 100);
    EXPECT_NEAR(half.low, 0.40383, 1e-5);
    EXPECT_NEAR(half.high, 0.59617, 1e-5);
    const Interval all = share_interval(100, 100);
    EXPECT_NEAR(all.low, 0.96300, 1e-5);
    EXPECT_EQ(all.high, 1);
    const Interval none = share_interval(0, 10);
    EXPECT_EQ(none.low, 0);
    EXPECT_NEAR(none.high, 0.27753, 1e-5);
}
