#include "record.h"

#include "failure.h"

namespace ai2048 {

namespace {

char letter_of_tile(int cell, int power)
{
    return static_cast<char>((power == 1 ? 'a' : 'A') + cell);
}

} // namespace

void RecordWriter::begin(Board board)
{
    text_.clear();
    for (int cell = cell_count - 1; cell >= 0; --cell)
        if (const int power = power_at(board, cell))
            text_ += letter_of_tile(cell, power);
}

void RecordWriter::move(Move move)
{
    text_ += letter_of(move);
}

void RecordWriter::new_tile(Board before, Board after)
{
    const Board tile = before ^ after;
    int cell = 0;
    while (power_at(tile, cell) == 0)
        ++cell;
    text_ += letter_of_tile(cell, power_at(tile, cell));
}

std::string RecordWriter::text() const
{
    // Two tiles, then pairs of a move and a tile: a complete number of pairs ends with a tile.
    const bool ends_with_tile = text_.size() > 2 && text_.size() % 2 == 0;
    return ends_with_tile ? text_.substr(0, text_.size() - 1) : text_;
}

Replayed replay(const std::string& record)
{
    Replayed result = {0, 0, 0};
    const auto fail = [&](std::size_t place, const std::string& reason) {
        std::string sign = place < record.size() ? record.substr(place, 1) : "";
        if (!sign.empty() && (sign[0] < ' ' || sign[0] > '~'))
            sign = "?";
        throw InvalidData("invalid record, sign " + std::to_string(place + 1) + (sign.empty() ? "" : " \"" + sign + "\"")
                          + ": " + reason);
    };
    if (record.size() < 2)
        fail(record.size(), "a record begins with two new tiles");
    for (std::size_t i = 0; i < record.size(); ++i) {
        const char sign = record[i];
        if (i >= 2 && i % 2 == 0) {
            const std::optional<Move> move = move_of(sign);
            if (!move)
                fail(i, "a move is one of l u r d");
            const Moved next = moved(result.board, *move);
            if (next.board == result.board)
                fail(i, "this move is not possible");
            result.board = next.board;
            result.points += next.points;
            ++result.moves;
            continue;
        }
        const bool two = sign >= 'a' && sign <= 'p', four = sign >= 'A' && sign <= 'P';
        if (!two && !four)
            fail(i, "a new tile is one of a to p or A to P");
        const int cell = sign - (two ? 'a' : 'A');
        if (power_at(result.board, cell) != 0)
            fail(i, "there already is a tile in this cell");
        result.board |= static_cast<Board>(two ? 1 : 2) << (4 * cell);
    }
    return result;
}

std::vector<RecordLine> record_lines(const std::string& text)
{
    std::vector<RecordLine> lines;
    std::size_t number = 0;
    for (std::size_t from = 0; from < text.size();) {
        std::size_t to = text.find('\n', from);
        if (to == std::string::npos)
            to = text.size();
        ++number;
        std::string line = text.substr(from, to - from);
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        if (!line.empty() && line[0] != '#')
            lines.push_back({number, line});
        from = to + 1;
    }
    return lines;
}

} // namespace ai2048
