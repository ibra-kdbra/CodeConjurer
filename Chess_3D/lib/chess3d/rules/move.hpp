// Pieces and moves.
#pragma once

#include <cstdint>

#include "chess3d/rules/bits.hpp"

namespace chess {

enum class Color : std::uint8_t { White, Black };
enum class Kind : std::uint8_t { Pawn, Knight, Bishop, Rook, Queen, King, None };

constexpr int index(Color c) { return static_cast<int>(c); }
constexpr int index(Kind k) { return static_cast<int>(k); }
constexpr Color opposite(Color c) { return c == Color::White ? Color::Black : Color::White; }

struct Piece {
    Kind kind = Kind::None;
    Color color = Color::White;

    constexpr explicit operator bool() const { return kind != Kind::None; }
    friend constexpr bool operator==(Piece a, Piece b) { return a.kind == b.kind && (a.kind == Kind::None || a.color == b.color); }
    friend constexpr bool operator!=(Piece a, Piece b) { return !(a == b); }
};

/// "PNBRQK" for the kinds; ' ' for no piece.
constexpr char letterOf(Kind k) { return "PNBRQK "[index(k)]; }
/// The kind for a capital letter of "PNBRQK", otherwise Kind::None.
constexpr Kind kindOf(char letter) {
    for (int i = 0; i < 6; ++i)
        if (letterOf(static_cast<Kind>(i)) == letter) return static_cast<Kind>(i);
    return Kind::None;
}

/// A move in 16 bits: from, to, the piece of a promotion, and the sort of the move. The value 0 is "no move".
class Move {
public:
    enum Sort : std::uint16_t { Plain = 0, Promotion = 1, EnPassant = 2, Castling = 3 };

    constexpr Move() = default;
    constexpr Move(Square from, Square to, Sort sort = Plain, Kind promotion = Kind::Knight)
        : bits_(static_cast<std::uint16_t>(from | (to << 6) | ((index(promotion) - 1) << 12) | (sort << 14))) {}
    static constexpr Move fromRaw(std::uint16_t raw) {
        Move m;
        m.bits_ = raw;
        return m;
    }

    constexpr Square from() const { return bits_ & 63; }
    constexpr Square to() const { return (bits_ >> 6) & 63; }
    constexpr Sort sort() const { return static_cast<Sort>(bits_ >> 14); }
    /// The chosen piece of a promotion, Kind::None for any other move.
    constexpr Kind promotion() const { return sort() == Promotion ? static_cast<Kind>(((bits_ >> 12) & 3) + 1) : Kind::None; }
    constexpr std::uint16_t raw() const { return bits_; }

    constexpr explicit operator bool() const { return bits_ != 0; }
    friend constexpr bool operator==(Move a, Move b) { return a.bits_ == b.bits_; }
    friend constexpr bool operator!=(Move a, Move b) { return a.bits_ != b.bits_; }

private:
    std::uint16_t bits_ = 0;
};

/// A list of moves without memory allocation.
///
/// The capacity is enough for every position that can be set up, also for impossible ones: a piece reaches at most 27 squares, and a
/// square is reached along at most 8 lines and from 8 knight steps, so p own pieces have at most min(27p, 16(64-p)) <= 648 pairs of from
/// and to; promotions add at most 72 moves and castling 2.
class MoveList {
public:
    static constexpr int capacity = 768;

    MoveList() {}  // the array stays uninitialised on purpose
    void clear() { size_ = 0; }
    void add(Move m) { moves_[size_++] = m; }
    int size() const { return size_; }
    bool empty() const { return size_ == 0; }
    Move& operator[](int i) { return moves_[i]; }
    Move operator[](int i) const { return moves_[i]; }
    const Move* begin() const { return moves_; }
    const Move* end() const { return moves_ + size_; }
    bool contains(Move m) const {
        for (Move other : *this)
            if (other == m) return true;
        return false;
    }

private:
    union {
        Move moves_[capacity];
    };
    int size_ = 0;
};

}  // namespace chess
