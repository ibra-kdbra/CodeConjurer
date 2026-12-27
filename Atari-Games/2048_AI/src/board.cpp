#include "board.h"

#include <algorithm>

namespace ai2048 {

namespace {

/// The rule itself for one row, in the direction of the first cell.
std::array<int, 4> pushed(const std::array<int, 4>& row, std::uint32_t& points)
{
    std::array<int, 4> result = {};
    std::size_t place = 0;
    bool open = false; // the last tile of the result may still merge
    points = 0;
    for (const int power : row) {
        if (power == 0)
            continue;
        if (open && result[place - 1] == power && power < largest_power) {
            ++result[place - 1];
            points += tile_value(power + 1);
            open = false;
        } else {
            result[place++] = power;
            open = true;
        }
    }
    return result;
}

std::uint16_t pack(const std::array<int, 4>& row)
{
    return static_cast<std::uint16_t>(row[0] << 12 | row[1] << 8 | row[2] << 4 | row[3]);
}

std::array<detail::RowMoves, 65536> calculate_rows()
{
    std::array<detail::RowMoves, 65536> table;
    for (int number = 0; number < 65536; ++number) {
        std::array<int, 4> row = {number >> 12 & 15, number >> 8 & 15, number >> 4 & 15, number & 15};
        detail::RowMoves& entry = table[static_cast<std::size_t>(number)];
        entry.left = pack(pushed(row, entry.points));
        std::reverse(row.begin(), row.end());
        std::uint32_t same_points = 0;
        std::array<int, 4> right = pushed(row, same_points);
        std::reverse(right.begin(), right.end());
        entry.right = pack(right);
    }
    return table;
}

int digit(char sign)
{
    if (sign >= '0' && sign <= '9')
        return sign - '0';
    if (sign >= 'a' && sign <= 'f')
        return sign - 'a' + 10;
    if (sign >= 'A' && sign <= 'F')
        return sign - 'A' + 10;
    return -1;
}

std::optional<int> power_of_value(const std::string& text)
{
    if (text.empty() || text.size() > 5 || !std::all_of(text.begin(), text.end(), [](char c) { return c >= '0' && c <= '9'; }))
        return std::nullopt;
    const auto value = static_cast<std::uint32_t>(std::stoul(text));
    if (value == 0)
        return 0;
    for (int power = 1; power <= largest_power; ++power)
        if (tile_value(power) == value)
            return power;
    return std::nullopt;
}

} // namespace

const std::array<detail::RowMoves, 65536> detail::row_moves = calculate_rows();

std::array<Board, 8> views(Board board)
{
    std::array<Board, 8> result;
    for (std::size_t i = 0; i < 8; i += 2) {
        result[i] = board;
        result[i + 1] = mirror(board);
        board = transpose(result[i + 1]); // a quarter turn
    }
    return result;
}

bool finished(Board board)
{
    return std::none_of(all_moves.begin(), all_moves.end(), [&](Move move) { return possible(board, move); });
}

Board new_game(Random& random)
{
    return with_random_tile(with_random_tile(0, random), random);
}

int largest_tile(Board board)
{
    int largest = 0;
    for (int cell = 0; cell < cell_count; ++cell)
        largest = std::max(largest, power_at(board, cell));
    return largest;
}

std::uint64_t points_without_fours(Board board)
{
    std::uint64_t points = 0;
    for (int cell = 0; cell < cell_count; ++cell)
        if (const int power = power_at(board, cell))
            points += static_cast<std::uint64_t>(power - 1) * tile_value(power);
    return points;
}

const char* name_of(Move move)
{
    static constexpr const char* names[] = {"left", "up", "right", "down"};
    return names[static_cast<int>(move)];
}

char letter_of(Move move)
{
    return name_of(move)[0];
}

std::optional<Move> move_of(char letter)
{
    for (const Move move : all_moves)
        if (letter_of(move) == letter)
            return move;
    return std::nullopt;
}

std::string to_hex(Board board)
{
    std::string text = "0x";
    for (int cell = cell_count - 1; cell >= 0; --cell)
        text += "0123456789abcdef"[power_at(board, cell)];
    return text;
}

std::optional<Board> board_from_text(const std::string& text, std::string& problem)
{
    if (text.find(',') != std::string::npos) {
        Board board = 0;
        int count = 0;
        for (std::size_t from = 0; from <= text.size(); ++count) {
            const std::size_t to = std::min(text.find(',', from), text.size());
            const std::string value = text.substr(from, to - from);
            const std::optional<int> power = power_of_value(value);
            if (!power) {
                problem = "\"" + value + "\" is not a tile; allowed are 0 for a free cell and the powers of two from 2 to 32768";
                return std::nullopt;
            }
            if (count < cell_count)
                board = board << 4 | static_cast<Board>(*power);
            from = to + 1;
        }
        if (count != cell_count) {
            problem = "a board needs 16 tile values, there are " + std::to_string(count);
            return std::nullopt;
        }
        return board;
    }
    const bool prefix = text.size() >= 2 && text[0] == '0' && (text[1] == 'x' || text[1] == 'X');
    const std::string digits = prefix ? text.substr(2) : text;
    if (digits.empty() || digits.size() > 16
        || !std::all_of(digits.begin(), digits.end(), [](char sign) { return digit(sign) >= 0; })) {
        problem = "\"" + text + "\" is not a board; allowed are 1 to 16 hexadecimal digits or 16 tile values with commas";
        return std::nullopt;
    }
    Board board = 0;
    for (const char sign : digits)
        board = board << 4 | static_cast<Board>(digit(sign));
    return board;
}

std::string drawn(Board board)
{
    std::string text;
    for (int cell = cell_count - 1; cell >= 0; --cell) {
        const std::string value = power_at(board, cell) == 0 ? "-" : std::to_string(tile_value(power_at(board, cell)));
        text += std::string(7 - value.size(), ' ') + value;
        if (cell % 4 == 0)
            text += "\n";
    }
    return text;
}

} // namespace ai2048
