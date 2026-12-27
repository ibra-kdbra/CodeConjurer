#pragma once

#include "random.h"

#include <array>
#include <cstdint>
#include <optional>
#include <string>

/// The rules. A board is one number: four bits for each cell, the highest four for the upper left one, then row by row.
/// 0 is an empty cell, else the bits hold the power of two, 1 for a tile of 2 up to 15 for a tile of 32768.
///
/// A tile of 65536 cannot be written, so two tiles of 32768 do not merge; they are like two different tiles.
namespace ai2048 {

using Board = std::uint64_t;

enum class Move { left, up, right, down };
constexpr std::array<Move, 4> all_moves = {Move::left, Move::up, Move::right, Move::down};
constexpr int cell_count = 16;
constexpr int largest_power = 15;

/// The four bits of a cell; cell 0 is the lower right one, 15 the upper left one.
constexpr int power_at(Board board, int cell)
{
    return static_cast<int>(board >> (4 * cell) & 15);
}

/// The value on the tile with this power; 0 for an empty cell.
constexpr std::uint32_t tile_value(int power)
{
    return power == 0 ? 0 : 1u << power;
}

/// Exchanges each cell in `lower` with the one `cells` places above it. The two groups must not overlap.
constexpr Board exchanged(Board board, Board lower, int cells)
{
    const Board different = (board >> 4 * cells ^ board) & lower;
    return board ^ different ^ different << 4 * cells;
}

/// Rows become columns: first within each block of 2 x 2 cells, then the blocks as a whole.
constexpr Board transpose(Board board)
{
    constexpr Board upper_right_cells = 0x0000F0F00000F0F0u, upper_right_blocks = 0x00000000FF00FF00u;
    return exchanged(exchanged(board, upper_right_cells, 3), upper_right_blocks, 6);
}

/// Left becomes right.
constexpr Board mirror(Board board)
{
    board = (board & 0x00FF00FF00FF00FFu) << 8 | (board & 0xFF00FF00FF00FF00u) >> 8;
    return (board & 0x0F0F0F0F0F0F0F0Fu) << 4 | (board & 0xF0F0F0F0F0F0F0F0u) >> 4;
}

/// All turned and mirrored views; the first one is the board itself.
std::array<Board, 8> views(Board board);

namespace detail {

struct RowMoves {
    std::uint16_t left;
    std::uint16_t right;
    std::uint32_t points; // the same in both directions: a run of equal tiles gives the same number of pairs
};

/// The result for each of the 65536 possible rows, calculated when the program starts.
extern const std::array<RowMoves, 65536> row_moves;

} // namespace detail

struct Moved {
    Board board;
    std::uint32_t points;
};

/// If the move is not possible, the board stays the same.
inline Moved moved(Board board, Move move)
{
    const bool vertical = move == Move::up || move == Move::down;
    if (vertical)
        board = transpose(board);
    Moved result = {0, 0};
    for (int shift = 0; shift < 64; shift += 16) {
        const detail::RowMoves& row = detail::row_moves[board >> shift & 0xFFFF];
        // After the transposition the upper end of a column is the left end of a row.
        const Board line = move == Move::left || move == Move::up ? row.left : row.right;
        result.board |= line << shift;
        result.points += row.points;
    }
    if (vertical)
        result.board = transpose(result.board);
    return result;
}

inline bool possible(Board board, Move move)
{
    return moved(board, move).board != board;
}

/// No move is possible. That is also true for an empty board, which does not occur in a game.
bool finished(Board board);

/// The lowest bit of every free cell. Multiplied with a power, one of these bits is a tile in this cell.
constexpr Board free_bits(Board board)
{
    board |= board >> 2;
    board |= board >> 1;
    return ~board & 0x1111111111111111u;
}

inline int free_cells(Board board)
{
    const Board bits = free_bits(board);
    return bits == 0x1111111111111111u ? cell_count : static_cast<int>(bits * 0x1111111111111111u >> 60);
}

/// The board with one more tile on a random free cell, a 2 in nine of ten cases, else a 4. There must be a free cell.
inline Board with_random_tile(Board board, Random& random)
{
    // One random number answers both questions: ten numbers for each free cell, one of them for the 4.
    Board bits = free_bits(board);
    const auto free = static_cast<std::uint32_t>(free_cells(board));
    const std::uint32_t number = random.below(10 * free);
    for (std::uint32_t rest = number / 10; rest > 0; --rest)
        bits &= bits - 1;
    const Board lowest = bits & (~bits + 1);
    return board | (number % 10 == 0 ? 2 * lowest : lowest);
}

/// The two tiles at the beginning.
Board new_game(Random& random);

int largest_tile(Board board); // its power

/// The points of a game that ends with this board if every new tile was a 2. Every 4 that came as a new tile makes the
/// real result four points smaller.
std::uint64_t points_without_fours(Board board);

const char* name_of(Move move);    // "left"
char letter_of(Move move);         // 'l'
std::optional<Move> move_of(char letter);

/// 0x and 16 digits.
std::string to_hex(Board board);
/// Hexadecimal digits with or without 0x, or 16 tile values with commas.
std::optional<Board> board_from_text(const std::string& text, std::string& problem);
/// Five lines of text for people.
std::string drawn(Board board);

} // namespace ai2048
