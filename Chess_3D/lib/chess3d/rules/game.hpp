// A game: the positions from the start to now, the end by any rule of chess, taking back and repeating moves.
#pragma once

#include <string>
#include <utility>
#include <vector>

#include "chess3d/rules/notation.hpp"

namespace chess {

/// Why a game is over.
enum class Ending {
    None,
    Checkmate,
    Stalemate,
    DeadPosition,
    FivefoldRepetition,
    SeventyFiveMoves,
    ThreefoldRepetition,  // claimed
    FiftyMoves,           // claimed
    Agreement,
    Resignation,
    Recorded,  // a result from a file that the moves do not explain
};

enum class Result { Open, WhiteWins, BlackWins, Draw };

/// "*", "1-0", "0-1", "1/2-1/2".
std::string_view resultText(Result result);

/// One half-move with what a game file says about it.
struct Ply {
    Move move;
    std::string san;
    std::string comment;
    std::vector<int> glyphs;  // the numbers of $1, $2, ...
};

class Game {
public:
    /// The longest game in half-moves. A longer one can be saved, but not continued.
    static constexpr int maximumPlies = 10000;

    using Tags = std::vector<std::pair<std::string, std::string>>;

    Game() : Game(Position{}) {}
    explicit Game(const Position& start);

    const Position& start() const { return positions_.front(); }
    const Position& position() const { return positions_.back(); }
    /// All positions, the start first and the present one last.
    const std::vector<Position>& positions() const { return positions_; }
    const std::vector<Ply>& plies() const { return plies_; }
    int plyCount() const { return static_cast<int>(plies_.size()); }

    bool over() const { return ending_ != Ending::None; }
    Ending ending() const { return ending_; }
    Result result() const { return result_; }
    /// The end of the game in words, for example "Draw: threefold repetition". Empty while the game goes on.
    std::string verdict() const;

    /// Plays a legal move of a game that is not over. False if the move is not legal, the game is over or too long.
    bool play(Move move);
    /// The same for a game from a file: people do go on after a draw that the rules would have ended.
    bool replay(Move move);
    /// Takes back one half-move, also after the end of the game.
    bool undo();
    /// Plays a move again that was taken back. Not possible any more after a different move.
    bool redo();
    bool canRedo() const { return !undone_.empty(); }
    /// Goes on after a claim, an agreement, a resignation or a recorded result. An end by the position itself stays.
    void reopen() { judge(); }

    /// How often the present position has been on the board, this time included.
    int repetitions() const;
    /// The draw the player to move can claim now: ThreefoldRepetition, FiftyMoves or None.
    Ending claimable() const;
    bool claimDraw();
    void agreeDraw();
    void resign(Color loser);
    /// Takes over the result of a game file if the moves have not decided the game.
    void setRecordedResult(Result result);

    void annotate(std::string comment, std::vector<int> glyphs = {});
    Ply* lastPly() { return plies_.empty() ? nullptr : &plies_.back(); }
    std::string openingComment;  // a comment before the first move
    Tags tags;                   // everything a file says about the game except FEN, SetUp and Result

    /// The value of a tag, or an empty text.
    std::string tag(std::string_view name) const;
    void setTag(std::string_view name, std::string value);

private:
    void judge();
    void finish(Ending ending, Result result);

    std::vector<Position> positions_;
    std::vector<Ply> plies_;
    std::vector<Ply> undone_;  // the last one is the next to be repeated
    Ending ending_ = Ending::None;
    Result result_ = Result::Open;
};

}  // namespace chess
