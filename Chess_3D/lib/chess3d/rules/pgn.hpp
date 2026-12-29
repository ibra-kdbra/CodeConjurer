// Game files in Portable Game Notation.
#pragma once

#include <istream>
#include <string>
#include <vector>

#include "chess3d/rules/game.hpp"

namespace chess {

/// Where a file is damaged.
struct PgnError {
    int game = 0;  // counted from 1
    int line = 0;  // counted from 1
    int ply = 0;   // the half-move that could not be played, 0 if the fault is somewhere else
    int moveNumber = 0;
    Color side = Color::White;
    std::string message;

    /// "game 2, move 14 (Black), line 37: ..."
    std::string text() const;
};

/// Reads the games of a file one after the other. Only one game is in memory at a time.
class PgnReader {
public:
    enum class Status { Game, End, Error };

    /// Without notes, comments and glyphs are skipped.
    explicit PgnReader(std::istream& input, bool keepNotes = true);

    /// Reads the next game. After an error the reader must not be used any more.
    Status next(Game& game);
    const PgnError& error() const { return error_; }
    /// The number of games read so far.
    int games() const { return games_; }

private:
    static constexpr int endOfFile = -1;
    static constexpr std::size_t maximumTags = 1000;

    int peek();
    int get();
    void skipLine();
    Status fail(std::string message);
    bool readTag(Game::Tags& tags);
    bool readComment(std::string& comment);
    bool skipSideLine();
    std::string readSymbol();

    std::istream& input_;
    std::vector<char> buffer_;
    std::size_t position_ = 0;
    std::size_t filled_ = 0;
    int line_ = 1;
    bool lineStart_ = true;
    bool keepNotes_;
    int games_ = 0;
    PgnError error_;
};

/// The complete text of a game with an empty line at the end. No line of moves or comments is longer than 80 characters.
std::string writePgn(const Game& game);

}  // namespace chess
