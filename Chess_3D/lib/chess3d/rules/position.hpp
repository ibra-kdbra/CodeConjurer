// One position of a game: pieces, side to move, castling rights, en passant, counters. Generates legal moves and plays them.
#pragma once

#include <optional>
#include <string>
#include <string_view>

#include "chess3d/rules/move.hpp"

namespace chess {

/// Bits of Position::castling().
enum CastlingRight : std::uint8_t { WhiteShort = 1, WhiteLong = 2, BlackShort = 4, BlackLong = 8 };

/// A small value: copying it is the way to look at a move without losing the position before it.
class Position {
public:
    /// The start position of a game.
    Position();

    static constexpr std::size_t maximumFenLength = 200;
    static constexpr int maximumCounter = 10000;

    /// Reads a position in Forsyth-Edwards notation. On failure the result is empty and `error` says what is wrong.
    static std::optional<Position> fromFen(std::string_view text, std::string& error);
    /// The complete, normalised notation. An en passant square is only named if a capture there is legal.
    std::string fen() const;

    Color turn() const { return turn_; }
    Piece at(Square s) const { return board_[s]; }
    SquareSet pieces(Kind k) const { return kinds_[index(k)]; }
    SquareSet pieces(Color c) const { return colors_[index(c)]; }
    SquareSet pieces(Color c, Kind k) const { return colors_[index(c)] & kinds_[index(k)]; }
    SquareSet occupied() const { return colors_[0] | colors_[1]; }
    Square kingSquare(Color c) const { return lowest(pieces(c, Kind::King)); }
    std::uint8_t castling() const { return castling_; }
    /// The square behind a pawn that has just made a double step, if it can legally be captured there.
    Square enPassant() const { return enPassant_; }
    /// Half-moves since the last capture or pawn move.
    int quietPlies() const { return quiet_; }
    int moveNumber() const { return number_; }
    /// The same for two positions that count as repetitions of each other.
    std::uint64_t key() const { return key_; }

    /// Same pieces, side to move, castling rights and possible en passant capture. Counters do not matter.
    bool repeats(const Position& other) const;
    friend bool operator==(const Position& a, const Position& b) {
        return a.repeats(b) && a.quiet_ == b.quiet_ && a.number_ == b.number_;
    }

    /// Pieces of one colour that attack the square, with the given squares taken as occupied.
    SquareSet attackers(Square s, Color by, SquareSet occupied) const;
    bool attacked(Square s, Color by) const { return attackers(s, by, occupied()) != 0; }
    bool inCheck() const { return attacked(kingSquare(turn_), opposite(turn_)); }

    /// Every legal move. The order depends only on the position.
    void legalMoves(MoveList& list) const { generate(list, false); }
    /// Legal captures (also en passant) and promotions.
    void noisyMoves(MoveList& list) const { generate(list, true); }
    bool hasLegalMove() const;
    bool isLegal(Move m) const;

    /// Plays a legal move.
    void play(Move m);
    /// Gives the turn to the other side; only for searching, not a move of the game. Must not be used in check.
    void pass();

    bool isCapture(Move m) const { return static_cast<bool>(board_[m.to()]) || m.sort() == Move::EnPassant; }
    /// Neither side can ever give mate: bare kings, one minor piece, or only bishops on squares of one colour.
    bool isDead() const;

private:
    struct Empty {};
    explicit Position(Empty);

    void generate(MoveList& list, bool noisyOnly) const;
    /// Own pieces that must stay on a line because the own king stands behind them.
    SquareSet pinnedPieces() const;
    void put(Square s, Piece p);
    void remove(Square s);
    bool enPassantIsLegal(Square from, Square target, Color by) const;
    /// Keeps the square only if the side to move can legally capture there.
    void setEnPassant(Square target);
    std::uint64_t computeKey() const;

    SquareSet kinds_[6] = {};
    SquareSet colors_[2] = {};
    std::uint64_t key_ = 0;
    Piece board_[64] = {};
    int quiet_ = 0;
    int number_ = 1;
    Color turn_ = Color::White;
    std::uint8_t castling_ = 0;
    std::int8_t enPassant_ = noSquare;
};

/// Counts the sequences of legal moves of a length. Draws by repetition, move count or material do not end a sequence.
std::uint64_t perft(const Position& position, int depth);

std::string squareName(Square s);

}  // namespace chess
