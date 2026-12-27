#include "console.h"
#include "games.h"
#include "human_game.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <set>

using namespace ai2048;

namespace {

using Grid = std::array<std::array<int, 4>, 4>; // powers, from the upper left cell

Grid grid_of(Board board)
{
    Grid grid;
    for (int cell = 0; cell < 16; ++cell)
        grid[static_cast<std::size_t>(cell / 4)][static_cast<std::size_t>(cell % 4)] = power_at(board, 15 - cell);
    return grid;
}

/// The rule again, written in another way: a tile walks cell by cell until it meets something.
Grid pushed_left(Grid grid, std::uint64_t& points)
{
    points = 0;
    for (auto& row : grid) {
        std::array<bool, 4> made = {};
        for (int from = 1; from < 4; ++from) {
            for (int at = from; at > 0; --at) {
                int& here = row[static_cast<std::size_t>(at)];
                int& next = row[static_cast<std::size_t>(at - 1)];
                if (here == 0)
                    break;
                if (next == 0) {
                    std::swap(here, next);
                } else {
                    if (next == here && here != 15 && !made[static_cast<std::size_t>(at - 1)]) {
                        ++next;
                        here = 0;
                        made[static_cast<std::size_t>(at - 1)] = true;
                        points += 1u << next;
                    }
                    break;
                }
            }
        }
    }
    return grid;
}

Grid turned(const Grid& grid) // a quarter to the left: the upper row becomes the left column, from below
{
    Grid result;
    for (std::size_t row = 0; row < 4; ++row)
        for (std::size_t column = 0; column < 4; ++column)
            result[3 - column][row] = grid[row][column];
    return result;
}

/// Turn until the direction is left, push, turn back.
Grid pushed(Grid grid, Move move, std::uint64_t& points)
{
    const int turns = move == Move::left ? 0 : move == Move::up ? 1 : move == Move::right ? 2 : 3;
    for (int i = 0; i < turns; ++i)
        grid = turned(grid);
    grid = pushed_left(grid, points);
    for (int i = turns; i % 4 != 0; ++i)
        grid = turned(grid);
    return grid;
}

Board board_of(const std::string& text)
{
    std::string problem;
    const auto board = board_from_text(text, problem);
    EXPECT_TRUE(board) << problem;
    return board.value_or(0);
}

} // namespace

TEST(Rules, TheTableOfTheRules)
{
    const struct {
        const char* row;
        const char* left;
        unsigned points;
        const char* right;
    } lines[] = {
        {"2,2,2,2", "4,4,0,0", 8, "0,0,4,4"},  {"4,2,2,0", "4,4,0,0", 4, "0,0,4,4"},
        {"2,2,4,8", "4,4,8,0", 4, "0,4,4,8"},  {"0,4,0,4", "8,0,0,0", 8, "0,0,0,8"},
        {"8,4,4,8", "8,8,8,0", 8, "0,8,8,8"},  {"2,0,2,2", "4,2,0,0", 4, "0,0,2,4"},
        {"32768,32768,0,0", "32768,32768,0,0", 0, "0,0,32768,32768"},
        {"16384,16384,32768,32768", "32768,32768,32768,0", 32768, "0,32768,32768,32768"},
    };
    const std::string rest = ",0,0,0,0,0,0,0,0,0,0,0,0";
    for (const auto& line : lines) {
        const Board row = board_of(line.row + rest);
        const Moved left = moved(row, Move::left), right = moved(row, Move::right);
        EXPECT_EQ(left.board, board_of(line.left + rest)) << line.row;
        EXPECT_EQ(right.board, board_of(line.right + rest)) << line.row;
        EXPECT_EQ(left.points, line.points);
        EXPECT_EQ(right.points, line.points);
        // The same as a column: the left end becomes the upper one.
        const Board column = transpose(row);
        EXPECT_EQ(moved(column, Move::up).board, transpose(left.board)) << line.row;
        EXPECT_EQ(moved(column, Move::down).board, transpose(right.board)) << line.row;
        EXPECT_EQ(moved(column, Move::up).points, line.points);
    }
}

TEST(Rules, AllRowsLikeASecondImplementation)
{
    for (Board row = 0; row < 65536; ++row) {
        for (const Board board : {row, row << 48}) {
            for (const Move move : {Move::left, Move::right}) {
                std::uint64_t points = 0;
                const Grid expected = pushed(grid_of(board), move, points);
                const Moved result = moved(board, move);
                ASSERT_EQ(grid_of(result.board), expected) << std::hex << board;
                ASSERT_EQ(result.points, points) << std::hex << board;
            }
        }
    }
}

TEST(Rules, WholeBoardsLikeASecondImplementation)
{
    Random random(1);
    for (int i = 0; i < 50000; ++i) {
        const Board board = any_board(random);
        bool any = false;
        for (const Move move : all_moves) {
            std::uint64_t points = 0;
            const Grid expected = pushed(grid_of(board), move, points);
            const Moved result = moved(board, move);
            ASSERT_EQ(grid_of(result.board), expected) << to_hex(board) << name_of(move);
            ASSERT_EQ(result.points, points);
            ASSERT_EQ(possible(board, move), expected != grid_of(board));
            any = any || possible(board, move);
        }
        ASSERT_EQ(finished(board), !any);
        const Grid grid = grid_of(board);
        int free = 0;
        for (const auto& row : grid)
            free += static_cast<int>(std::count(row.begin(), row.end(), 0));
        ASSERT_EQ(free_cells(board), free);
    }
    EXPECT_EQ(free_cells(0), 16);
    EXPECT_EQ(free_cells(~Board{0}), 0);
    EXPECT_TRUE(finished(0));
    EXPECT_TRUE(finished(~Board{0})) << "sixteen tiles of 32768 do not merge";
    EXPECT_TRUE(finished(0x1212212112122121));
    EXPECT_FALSE(finished(0x1212212112122122));
}

TEST(Rules, Views)
{
    Random random(2);
    for (int i = 0; i < 1000; ++i) {
        const Board board = any_board(random);
        EXPECT_EQ(transpose(transpose(board)), board);
        EXPECT_EQ(mirror(mirror(board)), board);
        const Grid grid = grid_of(board), swapped = grid_of(transpose(board)), other = grid_of(mirror(board));
        for (std::size_t row = 0; row < 4; ++row) {
            for (std::size_t column = 0; column < 4; ++column) {
                ASSERT_EQ(swapped[column][row], grid[row][column]);
                ASSERT_EQ(other[row][3 - column], grid[row][column]);
            }
        }
    }
    const auto all = views(0x0123456789ABCDEF);
    EXPECT_EQ(std::set<Board>(all.begin(), all.end()).size(), 8u);
    for (const Board view : all) {
        const auto again = views(view);
        EXPECT_EQ(std::set<Board>(again.begin(), again.end()), std::set<Board>(all.begin(), all.end()));
    }
}

TEST(Rules, NewTiles)
{
    Random random(3);
    const Board board = 0x1000200030004000;
    std::map<Board, int> counts;
    constexpr int rounds = 120000;
    for (int i = 0; i < rounds; ++i)
        ++counts[with_random_tile(board, random) ^ board];
    ASSERT_EQ(counts.size(), 24u) << "twelve free cells, two kinds of tiles";
    double twos = 0, fours = 0;
    for (const auto& [tile, count] : counts) {
        ASSERT_EQ(tile & (tile - 1), 0u) << "one bit";
        const bool two = (tile & 0x1111111111111111) != 0;
        const double expected = rounds / 12.0 * (two ? 0.9 : 0.1);
        (two ? twos : fours) += (count - expected) * (count - expected) / expected;
    }
    EXPECT_LT(twos, 33.1) << "chi-squared with 11 degrees of freedom, 0.05 % limit";
    EXPECT_LT(fours, 33.1);

    const Board one_free = 0x1234123412341230;
    std::set<Board> results;
    for (int i = 0; i < 1000; ++i)
        results.insert(with_random_tile(one_free, random));
    EXPECT_EQ(results, (std::set<Board>{one_free | 1, one_free | 2}));
    for (int i = 0; i < 1000; ++i)
        ASSERT_EQ(free_cells(new_game(random)), 14);
}

TEST(Rules, PointsFromTheBoard)
{
    // The sum of all merges is what the tiles are worth, less four points for each 4 that came as a new tile.
    Random random(4);
    SpamCornerPlayer player;
    player.begin_game(4);
    for (int game = 0; game < 200; ++game) {
        Board board = new_game(random);
        std::uint64_t points = 0, fours = 0;
        for (int cell = 0; cell < 16; ++cell)
            fours += power_at(board, cell) == 2;
        while (const auto move = player.choose(board)) {
            const Moved next = moved(board, *move);
            points += next.points;
            board = with_random_tile(next.board, random);
            fours += ((board ^ next.board) & 0x2222222222222222) != 0;
        }
        ASSERT_EQ(points, points_without_fours(board) - 4 * fours);
    }
    EXPECT_EQ(points_without_fours(~Board{0}), 16u * 14 * 32768);
}

TEST(Rules, KnownStatistics)
{
    // Means and standard errors of 4000 games, from another implementation.
    const struct {
        std::unique_ptr<Player> player;
        double mean, error;
        double with_128, with_256;
    } known[] = {
        {std::make_unique<RandomPlayer>(), 1105, 8, 0.57, 0.07},
        {std::make_unique<OrderedPlayer>(), 2322, 17, 0.87, 0.49},
        {std::make_unique<SpamCornerPlayer>(), 2247, 19, 0.85, 0.43},
    };
    for (const auto& line : known) {
        constexpr int games = 4000;
        Random random(2048);
        line.player->begin_game(2048);
        double sum = 0;
        int with_128 = 0, with_256 = 0;
        for (int game = 0; game < games; ++game) {
            Board board = new_game(random);
            while (const auto move = line.player->choose(board)) {
                const Moved next = moved(board, *move);
                sum += next.points;
                board = with_random_tile(next.board, random);
            }
            with_128 += largest_tile(board) >= 7;
            with_256 += largest_tile(board) >= 8;
        }
        EXPECT_NEAR(sum / games, line.mean, 4 * std::sqrt(2) * line.error) << line.player->name();
        EXPECT_NEAR(static_cast<double>(with_128) / games, line.with_128, 0.05);
        EXPECT_NEAR(static_cast<double>(with_256) / games, line.with_256, 0.05);
    }
}

TEST(Boards, Texts)
{
    EXPECT_EQ(board_of("0x1200000000000030"), 0x1200000000000030u);
    EXPECT_EQ(board_of("1200000000000030"), 0x1200000000000030u);
    EXPECT_EQ(board_of("2,4,0,0,0,0,0,0,0,0,0,0,0,0,8,0"), 0x1200000000000030u);
    EXPECT_EQ(board_of("0XfF"), 0xFFu);
    EXPECT_EQ(board_of("0"), 0u);
    EXPECT_EQ(power_at(0x1200000000000030, 15), 1);
    EXPECT_EQ(power_at(0x1200000000000030, 1), 3);
    EXPECT_EQ(to_hex(0x30), "0x0000000000000030");
    EXPECT_EQ(drawn(0x1F00000000000030).substr(0, 29), "      2  32768      -      -\n");
    Random random(5);
    for (int i = 0; i < 1000; ++i) {
        const Board board = any_board(random);
        EXPECT_EQ(board_of(to_hex(board)), board);
        std::string values;
        for (int cell = 15; cell >= 0; --cell)
            values += std::to_string(tile_value(power_at(board, cell))) + (cell > 0 ? "," : "");
        EXPECT_EQ(board_of(values), board);
    }
    std::string problem;
    for (const std::string wrong :
         {"", "0x", "0x12345678901234567", "12g", "-1", " 1", "0x1200 000000000030", "2,4", "2,4,0,0,0,0,0,0,0,0,0,0,0,0,8",
          "2,4,0,0,0,0,0,0,0,0,0,0,0,0,8,0,0", "3,4,0,0,0,0,0,0,0,0,0,0,0,0,8,0", "2,4,0,0,0,0,0,0,0,0,0,0,0,0,8,",
          "65536,4,0,0,0,0,0,0,0,0,0,0,0,0,8,0", "1,4,0,0,0,0,0,0,0,0,0,0,0,0,8,0", "0x2,4,0,0,0,0,0,0,0,0,0,0,0,0,8,0",
          "99999999999999999999,4,0,0,0,0,0,0,0,0,0,0,0,0,8,0", ",,,,,,,,,,,,,,,"}) {
        problem.clear();
        EXPECT_FALSE(board_from_text(wrong, problem)) << wrong;
        EXPECT_NE(problem, "");
    }
    for (const Move move : all_moves)
        EXPECT_EQ(move_of(letter_of(move)), move);
    EXPECT_FALSE(move_of('x'));
    EXPECT_EQ(static_cast<int>(*move_of('l')), 0);
    EXPECT_EQ(static_cast<int>(*move_of('u')), 1);
    EXPECT_EQ(static_cast<int>(*move_of('r')), 2);
    EXPECT_EQ(static_cast<int>(*move_of('d')), 3);
}

TEST(RandomNumbers, KnownValues)
{
    // The first numbers of SplitMix64 for the seed 1234567, as published with the algorithm.
    Random random(1234567);
    EXPECT_EQ(random.next(), 6457827717110365317u);
    EXPECT_EQ(random.next(), 3203168211198807973u);
    std::array<int, 7> counts = {};
    for (int i = 0; i < 70000; ++i)
        ++counts[random.below(7)];
    for (const int count : counts)
        EXPECT_NEAR(count, 10000, 400);
    EXPECT_EQ(random.below(1), 0u);
    std::set<std::uint64_t> seeds;
    for (std::uint64_t seed = 0; seed < 100; ++seed)
        for (std::uint64_t game = 0; game < 100; ++game)
            seeds.insert(Random::combine(seed, game));
    EXPECT_EQ(seeds.size(), 10000u);
}

TEST(HumanGames, MovesAndTheWayBack)
{
    HumanGame game(1);
    std::vector<std::pair<Board, std::uint64_t>> seen;
    EXPECT_FALSE(game.take_back());
    Random random(9);
    while (!game.over()) {
        seen.emplace_back(game.board(), game.points());
        const Board before = game.board();
        while (!game.move(static_cast<Move>(random.below(4))))
            ASSERT_EQ(game.board(), before);
    }
    ASSERT_EQ(game.moves(), seen.size());
    const Board end = game.board();
    ASSERT_TRUE(game.take_back());
    EXPECT_FALSE(game.over());
    // The same move again brings the same tile again.
    bool same = false;
    for (const Move move : all_moves) {
        if (game.move(move)) {
            same = same || game.board() == end;
            game.take_back();
        }
    }
    EXPECT_TRUE(same);
    for (; !seen.empty(); seen.pop_back()) {
        ASSERT_EQ(game.board(), seen.back().first);
        ASSERT_EQ(game.points(), seen.back().second);
        ASSERT_EQ(game.take_back(), seen.size() > 1);
    }
}

TEST(HumanGames, Keys)
{
    const auto keys_of = [](const std::string& bytes) {
        KeyReader reader;
        std::vector<Key> keys;
        for (const char byte : bytes)
            if (const auto key = reader.feed(static_cast<unsigned char>(byte)))
                keys.push_back(*key);
        return keys;
    };
    EXPECT_EQ(keys_of("\033[A\033[B\033[C\033[D"), (std::vector<Key>{Key::up, Key::down, Key::right, Key::left}));
    EXPECT_EQ(keys_of("\033OA\033OD"), (std::vector<Key>{Key::up, Key::left}));
    EXPECT_EQ(keys_of("wasdWASD"), (std::vector<Key>{Key::up, Key::left, Key::down, Key::right, Key::up, Key::left,
                                                     Key::down, Key::right}));
    EXPECT_EQ(keys_of("hunq\003"), (std::vector<Key>{Key::advice, Key::back, Key::again, Key::quit, Key::quit}));
    EXPECT_EQ(keys_of("\033q"), (std::vector<Key>{Key::quit})) << "a single Escape does not hide the next key";
    EXPECT_EQ(keys_of("\033[1;5A\033[3~x"), (std::vector<Key>{Key::up, Key::other, Key::other}));
    EXPECT_EQ(keys_of("\033[[Aw\033[[Dw"), (std::vector<Key>{Key::other, Key::up, Key::other, Key::up}))
        << "F1 and F4 of the Linux console";
    EXPECT_EQ(keys_of("\033[\033[A\033[\003"), (std::vector<Key>{Key::up, Key::quit})) << "a sequence that was cut off";
}

TEST(HumanGames, PicturesForSmallWindows)
{
    const std::string board = "+--+--+\n|\033[31m 2\033[0m|  |\n+--+--+\n", help = "arrows move  q end\n";
    EXPECT_EQ(fitted(board + help, 18, 4), board + help);
    EXPECT_EQ(fitted(board + help, 17, 5), board + "arrows move  q\nend\n");
    EXPECT_EQ(fitted(board + help, 12, 5), board + "arrows move\nq end\n");
    EXPECT_EQ(fitted(board + help, 17, 4), "The window is too\n") << "one line too many";
    EXPECT_EQ(fitted(board + help, 6, 50), "The wi\n") << "the board cannot be broken";
    EXPECT_EQ(fitted("abc \n\nx\n", 3, 9), "abc\n\n\nx\n");
    for (int columns = -1; columns < 20; ++columns) {
        for (int rows = -1; rows < 8; ++rows) {
            const std::string text = fitted(board + help, columns, rows);
            EXPECT_LE(std::count(text.begin(), text.end(), '\n'), std::max(1, rows)) << columns << " " << rows;
        }
    }
}
