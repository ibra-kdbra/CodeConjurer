#include "failure.h"
#include "games.h"
#include "player_text.h"
#include "rating.h"
#include "search.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <set>

using namespace ai2048;

namespace {

constexpr RatingKind all_ratings[] = {RatingKind::score,     RatingKind::merge,       RatingKind::corner,
                                      RatingKind::wall_gap,  RatingKind::full_wall,   RatingKind::strict_wall,
                                      RatingKind::skewed_corner, RatingKind::monotonicity};

/// The definition of both searches without any improvement.
class PlainSearch {
public:
    PlainSearch(RatingKind kind, bool worst) : rating_(kind), worst_(worst) {}

    double after_move(Board board, int depth) const
    {
        if (depth == 1)
            return static_cast<double>(rating_(board));
        double sum = 0, smallest = INFINITY;
        int cells = 0;
        for (int cell = 0; cell < 16; ++cell) {
            if (power_at(board, cell) != 0)
                continue;
            ++cells;
            for (int power = 1; power <= 2; ++power) {
                const double value = before_move(board | static_cast<Board>(power) << (4 * cell), depth - 1);
                sum += (power == 1 ? 0.9 : 0.1) * value;
                smallest = std::min(smallest, value);
            }
        }
        return worst_ ? smallest : sum / cells;
    }

    double before_move(Board board, int depth) const
    {
        double best = -INFINITY;
        for (const Move move : all_moves)
            if (possible(board, move))
                best = std::max(best, after_move(moved(board, move).board, depth));
        return best == -INFINITY ? static_cast<double>(rating_(board) - finished_penalty) : best;
    }

    /// Probabilities are rounded to float as in the program: some of them lie exactly on a limit such as 0.02.
    double after_probable_move(Board board, double limit, float probability, int depth) const
    {
        if (depth == 1 || probability < limit)
            return static_cast<double>(rating_(board));
        double sum = 0;
        const int cells = free_cells(board);
        for (int cell = 0; cell < 16; ++cell) {
            if (power_at(board, cell) != 0)
                continue;
            for (int power = 1; power <= 2; ++power) {
                const Board next = board | static_cast<Board>(power) << (4 * cell);
                const double chance = power == 1 ? 0.9 : 0.1;
                const auto rest = static_cast<float>(chance * (static_cast<double>(probability) / cells));
                double best = -INFINITY;
                for (const Move move : all_moves)
                    if (possible(next, move))
                        best = std::max(best, after_probable_move(moved(next, move).board, limit, rest, depth - 1));
                sum += chance * (best == -INFINITY ? static_cast<double>(rating_(next) - finished_penalty) : best);
            }
        }
        return sum / cells;
    }

private:
    Rating rating_;
    bool worst_;
};

void expect_close(double value, double expected, const std::string& what)
{
    EXPECT_NEAR(value, expected, 1e-9 * std::max(1.0, std::abs(expected))) << what;
}

/// The move must have the largest plain value, and the reported values must be the plain ones.
void compare(Player& player, const PlainSearch& plain, Board board, int depth)
{
    double best = -INFINITY;
    const MoveValues values = *player.values(board);
    MoveValues expected;
    for (const Move move : all_moves) {
        const auto index = static_cast<std::size_t>(move);
        ASSERT_EQ(values[index].has_value(), possible(board, move)) << to_hex(board);
        if (!possible(board, move))
            continue;
        expected[index] = plain.after_move(moved(board, move).board, depth);
        best = std::max(best, *expected[index]);
        expect_close(*values[index], *expected[index], player.name() + " " + to_hex(board));
    }
    const auto choice = player.choose(board);
    ASSERT_EQ(choice.has_value(), !finished(board));
    if (choice)
        expect_close(*expected[static_cast<std::size_t>(*choice)], best, player.name() + " chooses " + to_hex(board));
}

} // namespace

TEST(Ratings, AreTheSameForAllViews)
{
    Random random(1);
    std::vector<Board> boards = played_positions(3000, 1);
    for (int i = 0; i < 3000; ++i)
        boards.push_back(any_board(random));
    boards.push_back(0);
    boards.push_back(~Board{0});
    for (const RatingKind kind : all_ratings) {
        const Rating rating(kind);
        for (const Board board : boards)
            for (const Board view : views(board))
                ASSERT_EQ(rating(view), rating(board)) << name_of(kind) << " " << to_hex(board);
    }
}

TEST(Ratings, PreferWhatTheyShould)
{
    const auto rate = [](RatingKind kind, Board board) { return Rating(kind)(board); };
    EXPECT_EQ(rate(RatingKind::score, 0x3210000000000000), 2 * 8 + 4);
    EXPECT_EQ(rate(RatingKind::score, ~Board{0}), 16 * 14 * 32768);
    EXPECT_GT(rate(RatingKind::merge, 0x1000000000000000), rate(RatingKind::merge, 0x1200000000000000));
    EXPECT_GT(rate(RatingKind::merge, 0x1100000000000000), rate(RatingKind::merge, 0x1200000000000000));
    for (const RatingKind kind : {RatingKind::corner, RatingKind::skewed_corner, RatingKind::full_wall,
                                  RatingKind::strict_wall, RatingKind::wall_gap}) {
        EXPECT_GT(rate(kind, 0x9000000000000000), rate(kind, 0x0900000000000000)) << name_of(kind);
        if (kind != RatingKind::strict_wall) {
            EXPECT_GT(rate(kind, 0x0900000000000000), rate(kind, 0x0000090000000000)) << name_of(kind);
        }
    }
    // To and fro: 9 8 7 6 / 2 3 4 5 is better than 9 8 7 6 / 5 4 3 2.
    for (const RatingKind kind : {RatingKind::full_wall, RatingKind::strict_wall})
        EXPECT_GT(rate(kind, 0x9876234500000000), rate(kind, 0x9876543200000000));
    EXPECT_GT(rate(RatingKind::wall_gap, 0x9870456000000000), rate(RatingKind::wall_gap, 0x9870654000000000));
    // The first tile out of order does not count.
    EXPECT_EQ(rate(RatingKind::strict_wall, 0x9876234500000000), rate(RatingKind::full_wall, 0x9876234500000000));
    EXPECT_LT(rate(RatingKind::strict_wall, 0x9786234500000000), rate(RatingKind::full_wall, 0x9786234500000000));
    EXPECT_GT(rate(RatingKind::monotonicity, 0x9876000000000000), rate(RatingKind::monotonicity, 0x9768000000000000));
    EXPECT_GT(rate(RatingKind::monotonicity, 0x9870600000000000), rate(RatingKind::monotonicity, 0x9870000006000000));
}

TEST(Ratings, LikeTheirDefinition)
{
    // Weights of the cells row by row, and the path to and fro.
    using Weights = std::array<int, 16>;
    const std::pair<RatingKind, Weights> weighted[] = {
        {RatingKind::corner, {32, 16, 8, 4, 16, 8, 4, 2, 8, 4, 2, 1, 4, 2, 1, 0}},
        {RatingKind::skewed_corner, {64, 32, 16, 8, 24, 12, 6, 4, 9, 5, 3, 2, 4, 2, 1, 0}},
        {RatingKind::full_wall, {512, 341, 228, 152, 30, 45, 67, 101, 20, 13, 9, 6, 1, 2, 3, 4}},
        {RatingKind::strict_wall, {512, 341, 228, 152, 30, 45, 67, 101, 20, 13, 9, 6, 1, 2, 3, 4}},
        {RatingKind::wall_gap, {512, 341, 228, 0, 67, 101, 152, 0, 45, 30, 20, 0, 6, 9, 13, 0}},
    };
    constexpr std::array<std::size_t, 16> path = {0, 1, 2, 3, 7, 6, 5, 4, 8, 9, 10, 11, 15, 14, 13, 12};
    Random random(6);
    std::vector<Board> boards = played_positions(2000, 6);
    for (int i = 0; i < 2000; ++i)
        boards.push_back(any_board(random));
    for (const auto& [kind, weights] : weighted) {
        const Rating rating(kind);
        for (const Board board : boards) {
            std::int64_t best = INT64_MIN;
            for (const Board view : views(board)) {
                std::int64_t sum = 0, penalty = 0;
                int before = 15;
                for (const std::size_t place : path) {
                    const int power = power_at(view, 15 - static_cast<int>(place));
                    const std::int64_t part = static_cast<std::int64_t>(weights[place]) * tile_value(power);
                    sum += part;
                    if (power > before && penalty == 0)
                        penalty = part;
                    before = power;
                }
                best = std::max(best, kind == RatingKind::strict_wall ? sum - penalty : sum);
            }
            ASSERT_EQ(rating(board), best) << name_of(kind) << " " << to_hex(board);
        }
    }
}

TEST(Search, LikeAPlainSearch)
{
    const std::vector<Board> boards = played_positions(1000, 2);
    for (const RatingKind kind : all_ratings) {
        const PlainSearch average(kind, false), worst(kind, true);
        for (const int depth : {1, 2}) {
            ExpectimaxPlayer expectimax(depth, kind);
            MinimaxPlayer minimax(depth, kind);
            for (const Board board : boards) {
                compare(expectimax, average, board, depth);
                compare(minimax, worst, board, depth);
                if (HasFatalFailure() || HasNonfatalFailure())
                    return;
            }
        }
    }
}

TEST(Search, DeeperSearchesWithCacheAndPruning)
{
    // Full boards have fewer new tiles, so the plain search stays fast enough.
    std::vector<Board> boards = played_positions(4000, 3);
    boards.erase(std::remove_if(boards.begin(), boards.end(), [](Board board) { return free_cells(board) > 3; }),
                 boards.end());
    ASSERT_GT(boards.size(), 100u);
    for (const RatingKind kind : {RatingKind::corner, RatingKind::strict_wall, RatingKind::monotonicity}) {
        const PlainSearch average(kind, false), worst(kind, true);
        for (const int depth : {3, 4}) {
            ExpectimaxPlayer expectimax(depth, kind);
            MinimaxPlayer minimax(depth, kind);
            const std::size_t count = depth == 3 ? 40 : 3;
            for (std::size_t i = 0; i < count; ++i) {
                compare(expectimax, average, boards[i], depth);
                compare(minimax, worst, boards[i], depth);
            }
        }
        for (const double limit : {0.2, 0.02, 0.004}) {
            LikelyExpectimaxPlayer player(limit, kind);
            for (std::size_t i = 0; i < 8; ++i) {
                const MoveValues values = *player.values(boards[i]);
                for (const Move move : all_moves) {
                    if (const auto& value = values[static_cast<std::size_t>(move)]) {
                        const double expected =
                            average.after_probable_move(moved(boards[i], move).board, limit, 1, largest_depth);
                        expect_close(*value, expected, player.name() + " " + to_hex(boards[i]));
                    }
                }
            }
        }
    }
}

TEST(Search, ALimitOf1LooksOneMoveAhead)
{
    LikelyExpectimaxPlayer likely(1, RatingKind::corner);
    ExpectimaxPlayer depth_2(2, RatingKind::corner);
    for (const Board board : played_positions(200, 8))
        EXPECT_EQ(likely.choose(board), depth_2.choose(board)) << "the first new tile has the probability 1 before it";
}

TEST(Search, SmallCacheSameValues)
{
    ExpectimaxPlayer small(4, RatingKind::monotonicity, 1), large(4, RatingKind::monotonicity, 64);
    for (const Board board : played_positions(100, 4)) {
        const MoveValues first = *small.values(board), second = *large.values(board);
        EXPECT_EQ(first, second);
        EXPECT_EQ(*large.values(board), second) << "the second time from memory";
    }
}

TEST(Search, NothingWrongRemainsFromEarlierPositions)
{
    // Along a game the same positions come back with another number of moves to look ahead.
    for (const char* text : {"expectimax:depth=4,rating=corner", "expectimax:p=0.05,rating=corner"}) {
        const PlayerChoice choice = choose_player(text);
        const std::unique_ptr<Player> used = choice.make();
        Random random(9);
        Board board = new_game(random);
        for (int i = 0; i < 50; ++i) {
            const auto values = used->values(board), fresh = choice.make()->values(board);
            ASSERT_EQ(values, fresh) << text << " " << to_hex(board);
            const auto move = used->choose(board);
            if (!move)
                break;
            board = with_random_tile(moved(board, *move).board, random);
        }
    }
}

TEST(Search, DepthByPosition)
{
    const Board empty = 0x1000000000000001, full = 0x1234567823456780;
    EXPECT_EQ(depth_for(empty, 3), 3);
    EXPECT_EQ(depth_for(empty, 0), 2);
    EXPECT_EQ(depth_for(full, 0), 4);
    EXPECT_EQ(depth_for(0x1111111100000000, 0), 2) << "8 free cells";
    EXPECT_EQ(depth_for(0x1111111110000000, 0), 3) << "7 free cells";
    EXPECT_EQ(depth_for(0x1111111111110000, 0), 3) << "4 free cells";
    EXPECT_EQ(depth_for(0x1111111111111000, 0), 4) << "3 free cells";
    EXPECT_EQ(depth_for(0x1234567890000000, 0), 3) << "9 different tiles, 7 free cells";
    EXPECT_EQ(depth_for(0x1234567891000000, 0), 3) << "9 different tiles, 6 free cells";
    EXPECT_EQ(depth_for(0x1234567891100000, 0), 4) << "9 different tiles, 5 free cells";
    EXPECT_EQ(depth_for(0x1234567811100000, 0), 3) << "8 different tiles, 5 free cells";
    EXPECT_EQ(depth_for(0x1234567891111000, 0), 5) << "9 different tiles, 3 free cells";
    Random random(7);
    for (int i = 0; i < 10000; ++i) {
        const Board board = any_board(random);
        ASSERT_EQ(depth_for(board, -1), depth_for(board, 0) + 1);
        ASSERT_LE(depth_for(board, -1), largest_depth);
        ASSERT_GE(depth_for(board, 0), 1);
    }
}

TEST(Search, AFinishedPositionIsNeverBetter)
{
    // Left leaves a cell in which any new tile ends the game; up does not. Every search has to see that.
    std::vector<Board> boards = played_positions(20000, 11);
    int found = 0;
    for (const Board board : boards) {
        std::array<bool, 4> ends = {}, ends_always = {};
        int moves = 0, bad = 0;
        for (const Move move : all_moves) {
            const Board next = moved(board, move).board;
            if (next == board)
                continue;
            ++moves;
            bool always = true, sometimes = false;
            for (int cell = 0; cell < 16; ++cell)
                for (Board power = 1; power <= 2 && power_at(next, cell) == 0; ++power) {
                    const bool end = finished(next | power << (4 * cell));
                    always = always && end;
                    sometimes = sometimes || end;
                }
            ends[static_cast<std::size_t>(move)] = sometimes;
            ends_always[static_cast<std::size_t>(move)] = always;
            bad += always;
        }
        if (bad == 0 || std::count(ends.begin(), ends.end(), true) == moves)
            continue;
        ++found;
        for (const RatingKind kind : all_ratings) {
            EXPECT_FALSE(ends_always[static_cast<std::size_t>(*ExpectimaxPlayer(2, kind, 1).choose(board))]);
            EXPECT_FALSE(ends[static_cast<std::size_t>(*MinimaxPlayer(2, kind).choose(board))]);
        }
    }
    EXPECT_GT(found, 5);
}

TEST(Players, OnlyPossibleMovesAndAnEnd)
{
    std::vector<PlayerChoice> players;
    for (const char* text : {"ordered", "rotating", "random", "spamcorner", "montecarlo:trials=3", "randomtrials:depth=2,trials=2",
                             "minimax:depth=2", "minimax:depth=0", "expectimax:depth=2", "expectimax:p=0.3", "expectimax:depth=0"})
        players.push_back(choose_player(text));
    Random random(12);
    std::vector<Board> boards = {0, ~Board{0}, 0x1212212112122121, 0xF000000000000000, 0xFFFF00000000FFFF,
                                 0xFEFEEFEFFEFEEFEF, 0xFFFFFFFFFFFFFFF0, 0xFFFFFFFFFFFFFFEE, 0x1111111111111111};
    for (int i = 0; i < 300; ++i) {
        // One free cell, and finished boards.
        Board board = random.next() | 0x1111111111111111;
        board &= ~(Board{15} << 4 * random.below(16));
        boards.push_back(board);
        boards.push_back(random.next() | 0x1111111111111111);
        boards.push_back(any_board(random));
    }
    for (const PlayerChoice& choice : players) {
        const auto player = choice.make();
        for (const Board board : boards) {
            const auto move = player->choose(board);
            ASSERT_EQ(move.has_value(), !finished(board)) << choice.name << " " << to_hex(board);
            if (move) {
                ASSERT_TRUE(possible(board, *move)) << choice.name << " " << to_hex(board);
            }
        }
    }
}

TEST(Players, SimpleOnesFollowTheirRule)
{
    const Board all_possible = 0x0000011001100000;
    OrderedPlayer ordered;
    EXPECT_EQ(ordered.choose(all_possible), Move::left);
    EXPECT_EQ(ordered.choose(0x1000200010002000), Move::right);
    RotatingPlayer rotating;
    for (int round = 0; round < 2; ++round)
        for (const Move move : {Move::up, Move::right, Move::down, Move::left})
            EXPECT_EQ(rotating.choose(all_possible), move);
    EXPECT_EQ(rotating.choose(0x1000200010002000), Move::right) << "up is not possible";
    EXPECT_EQ(rotating.choose(all_possible), Move::down);
    SpamCornerPlayer spam;
    std::set<Move> moves;
    for (int i = 0; i < 200; ++i)
        moves.insert(*spam.choose(all_possible));
    EXPECT_EQ(moves, (std::set<Move>{Move::left, Move::up}));
    moves.clear();
    for (int i = 0; i < 200; ++i)
        moves.insert(*spam.choose(0x0000000000010012)); // only left and up are possible
    EXPECT_EQ(moves, (std::set<Move>{Move::left, Move::up}));
    moves.clear();
    std::array<int, 4> counts = {};
    RandomPlayer any;
    for (int i = 0; i < 8000; ++i)
        ++counts[static_cast<std::size_t>(*any.choose(all_possible))];
    for (const int count : counts)
        EXPECT_NEAR(count, 2000, 250);
    // Three possible moves are equally likely as well.
    counts = {};
    for (int i = 0; i < 9000; ++i)
        ++counts[static_cast<std::size_t>(*any.choose(0x1000000000000000))];
    EXPECT_EQ(counts[0] + counts[1], 0);
    EXPECT_NEAR(counts[2], 4500, 300);
}

TEST(Players, HaveTheirOwnRandomNumbers)
{
    const std::vector<Board> boards = played_positions(200, 13);
    const auto row = [&](Player& player) {
        std::vector<std::optional<Move>> moves;
        for (const Board board : boards)
            moves.push_back(player.choose(board));
        return moves;
    };
    for (const char* text : {"random", "spamcorner", "montecarlo:trials=1", "randomtrials:depth=2,trials=1"}) {
        const PlayerChoice choice = choose_player(text);
        const auto one = choice.make(), two = choice.make();
        EXPECT_NE(row(*one), row(*two)) << text << ": two objects repeat each other";
        one->begin_game(5);
        two->begin_game(5);
        EXPECT_EQ(row(*one), row(*two)) << text;
        one->begin_game(6);
        two->begin_game(5);
        EXPECT_NE(row(*one), row(*two)) << text;
    }
}

TEST(Players, MonteCarloFindsTheBetterMove)
{
    // Average points of the games that begin with each move, from a second calculation with other random numbers.
    const Board board = 0x5432123421451320;
    const auto values = *MonteCarloPlayer(3000).values(board);
    Random random(99);
    RandomPlayer other;
    for (const Move move : all_moves) {
        const Moved first = moved(board, move);
        if (first.board == board)
            continue;
        double sum = 0, squares = 0;
        constexpr int games = 3000;
        for (int i = 0; i < games; ++i) {
            double points = first.points;
            Board now = with_random_tile(first.board, random);
            while (const auto next = other.choose(now)) {
                points += moved(now, *next).points;
                now = with_random_tile(moved(now, *next).board, random);
            }
            sum += points;
            squares += points * points;
        }
        const double mean = sum / games, error = std::sqrt((squares / games - mean * mean) / games);
        EXPECT_NEAR(*values[static_cast<std::size_t>(move)], mean, 5 * std::sqrt(2) * error) << name_of(move);
    }
}

TEST(Players, NoOverflowWithTheLargestTiles)
{
    // Every merge counts up to 32768 points, and the ratings have their largest values.
    const Board board = 0xEEEEEEEEEEEEEEEE;
    for (const RatingKind kind : all_ratings) {
        EXPECT_GE(Rating(kind)(~Board{0}), 0);
        EXPECT_TRUE(ExpectimaxPlayer(3, kind).choose(board));
        EXPECT_TRUE(MinimaxPlayer(3, kind).choose(board));
        EXPECT_TRUE(RandomTrialsPlayer(3, 5, kind).choose(board));
    }
    const auto values = *MonteCarloPlayer(20000).values(board);
    for (const auto& value : values) {
        ASSERT_TRUE(value);
        EXPECT_GE(*value, 8 * 32768);
        EXPECT_LT(*value, 16 * 32768);
    }
    EXPECT_TRUE(RandomTrialsPlayer(1, largest_trials, RatingKind::corner).choose(board));
}

TEST(Players, CanBeCancelled)
{
    std::atomic<bool> stop{true};
    for (const char* text : {"montecarlo:trials=1000000", "randomtrials:depth=8,trials=2", "minimax:depth=8",
                             "expectimax:depth=8", "expectimax:p=0.000000001"}) {
        const auto player = choose_player(text).make();
        player->set_stop(&stop);
        EXPECT_THROW(player->choose(0x1200000000000000), Cancelled) << text;
    }
}

TEST(PlayerTexts, NamesAndParameters)
{
    const struct {
        const char* text;
        const char* name;
    } good[] = {
        {"random", "random"},
        {" Spam-Corner ", "spam_corner"},
        {"montecarlo:trials=500", "monte_carlo (t=500)"},
        {"monte_carlo (t=500)", "monte_carlo (t=500)"},
        {"expectimax:depth=3,rating=corner", "corner-expmx(d=3)"},
        {"corner-expmx(d=2)", "corner-expmx(d=2)"},
        {"Corner-ExpMx(d=2)", "corner-expmx(d=2)"},
        {"corner_expmx(d=2)", "corner-expmx(d=2)"},
        {"wall gap-expmx(d=2)", "wall_gap-expmx(d=2)"},
        {"skewed-corner-mnmx(d=0)", "skewed_corner-mnmx(d=0)"},
        {"merge-mnmx(d=-1)", "merge-mnmx(d=-1)"},
        {"score-rnd_t(d=3 t=5)", "score-rnd_t(d=3 t=5)"},
        {"strict_wall-rnd_t(d=3, t=5)", "strict_wall-rnd_t(d=3 t=5)"},
        {"expectimax:p=0.005,rating=monotonicity", "monotonicity-expmx(p=0.005)"},
        {"expectimax:p=5e-3,rating=monotonicity,memory=1", "monotonicity-expmx(p=0.005)"},
        {"expectimax:p=0.0050000001", "monotonicity-expmx(p=0.0050000001)"},
        {"expectimax:p=0.000000001", "monotonicity-expmx(p=1e-09)"},
        {"expectimax", "monotonicity-expmx(d=0)"},
        {"minimax:d=8,r=Full Wall", "full_wall-mnmx(d=8)"},
    };
    for (const auto& line : good) {
        const PlayerChoice choice = choose_player(line.text);
        EXPECT_EQ(choice.name, line.name);
        EXPECT_EQ(choice.make()->name(), line.name);
        EXPECT_EQ(choose_player(choice.name).name, line.name) << "the name is a text for the same player";
    }
    const struct {
        const char* text;
        const char* message;
    } wrong[] = {
        {"", "there is no player"},
        {"chess", "there is no player"},
        {"corner-chess(d=2)", "there is no player"},
        {"expectimax:depth=9", "-1 to 8"},
        {"expectimax:depth=-2", "-1 to 8"},
        {"minimax:depth=9", "-1 to 8"},
        {"randomtrials:depth=0", "1 to 8"},
        {"randomtrials:depth=8,trials=1000", "1000000000 positions"},
        {"montecarlo:trials=0", "1 to 1000000"},
        {"montecarlo:trials=1000001", "1 to 1000000"},
        {"montecarlo:trials=5x", "whole number"},
        {"montecarlo:trials=99999999999999999999", "whole number"},
        {"montecarlo:depth=3", "no parameter"},
        {"random:depth=3", "no parameter"},
        {"random:", "not a parameter"},
        {"expectimax:p=0", "to 1"},
        {"expectimax:p=1.5", "to 1"},
        {"expectimax:p=-0.5", "to 1"},
        {"expectimax:p=nan", "must be a number"},
        {"expectimax:p=0.1,depth=2", "not both"},
        {"expectimax:rating=best", "there are score, merge, corner, wall_gap"},
        {"expectimax:depth=2,depth=3", "twice"},
        {"corner-expmx(d=2 rating=merge)", "twice"},
        {"expectimax:memory=0", "1 to 65536"},
        {"model:", "name of the file is missing"},
        {"model", "there is no player"},
    };
    for (const auto& line : wrong) {
        try {
            choose_player(line.text);
            ADD_FAILURE() << line.text << " was accepted";
        } catch (const WrongUse& error) {
            EXPECT_NE(std::string(error.what()).find(line.message), std::string::npos) << error.what();
            EXPECT_EQ(error.status(), 2);
        }
    }
    EXPECT_THROW(choose_player("model:/does/not/exist"), FileFailure);
    for (const char* word : {"montecarlo", "expectimax", "skewed_corner", "monotonicity", "trials"})
        EXPECT_NE(player_list().find(word), std::string::npos);
}

TEST(PlayerTexts, TheDefaultPlayer)
{
    EXPECT_NO_THROW(choose_player(default_player));
}
