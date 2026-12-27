#pragma once

#include "board.h"

#include <string>
#include <vector>

/// Records of games: a text without spaces. First two new tiles, then a move and a new tile in turn, and the last move
/// at the end. A move is one of l u r d. A new tile is the letter of its cell, a for the lower right one to p for the
/// upper left one, small for a 2 and capital for a 4. The tile that ended the game follows no move any more and is not
/// written.
namespace ai2048 {

class RecordWriter {
public:
    /// Both tiles of the first board.
    void begin(Board board);
    void move(Move move);
    /// The tile that is in `after` and not in `before`.
    void new_tile(Board before, Board after);
    /// Ends with the last move.
    std::string text() const;

private:
    std::string text_;
};

struct Replayed {
    Board board;
    std::uint64_t points;
    std::uint64_t moves;
};

/// Plays a record with all rules checked. Throws InvalidData that names the place of the first error. A new tile after
/// the last move is accepted.
Replayed replay(const std::string& record);

/// A file with records: one in every line. Empty lines and lines that begin with # are left out.
struct RecordLine {
    std::size_t number;
    std::string record;
};
std::vector<RecordLine> record_lines(const std::string& text);

} // namespace ai2048
