/*
This was made by ibra-kdbra 
https://github.com/ibra-kdbra
I'm trying to build this with all programming languages I konw.
*/

#pragma once

#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>

namespace Chess
{

using Key      = uint64_t; // For Zobrist
using Bitboard = uint64_t;

enum PieceColor { White, Black, NoColor };
inline constexpr PieceColor operator~(PieceColor c) {
   return PieceColor(c ^ 1);
}
inline constexpr int pawn_direction(PieceColor c) {
   return c == White ? 1 : -1;
}

enum PieceType { Knight, Bishop, Rook, Queen, King, Pawn, PieceTypeNum = 6, NoType };

// One index for each color-piece combination, `invalid_index` stands for an empty square
enum PieceBBIndex : uint8_t { WN, WB, WR, WQ, WK, WP, BN, BB, BR, BQ, BK, BP, invalid_index };

inline constexpr PieceBBIndex piece_index(PieceColor c, PieceType pt) {
   return PieceBBIndex(pt + 6 * c);
}
inline constexpr PieceType type_of(PieceBBIndex i) {
   return i == invalid_index ? NoType : PieceType(i % 6);
}
inline constexpr PieceColor color_of(PieceBBIndex i) {
   return i == invalid_index ? NoColor : PieceColor(i / 6);
}

// The type is given because stepping out of the board has to be harmless: without
// it, a value like `A1 - 1` would be undefined behaviour
enum Square : int {
  A1, B1, C1, D1, E1, F1, G1, H1,
  A2, B2, C2, D2, E2, F2, G2, H2,
  A3, B3, C3, D3, E3, F3, G3, H3,
  A4, B4, C4, D4, E4, F4, G4, H4,
  A5, B5, C5, D5, E5, F5, G5, H5,
  A6, B6, C6, D6, E6, F6, G6, H6,
  A7, B7, C7, D7, E7, F7, G7, H7,
  A8, B8, C8, D8, E8, F8, G8, H8,
  SqNum = 64, NoSquare
};
inline constexpr Square operator+(Square sq, int d) { return Square(int(sq) + d); }
inline constexpr Square operator-(Square sq, int d) { return Square(int(sq) - d); }
inline Square& operator++(Square& sq) { return sq = sq + 1; }

inline constexpr bool is_ok(Square sq) { return sq >= A1 && sq <= H8; }
inline constexpr Bitboard sqbb(Square sq) { return is_ok(sq) ? 1ull << sq : 0; }

enum File { fileA, fileB, fileC, fileD, fileE, fileF, fileG, fileH };
inline constexpr File get_file(Square sq) { return File(sq & 7); }
inline constexpr Bitboard file_bb(File file) { return 0x0101010101010101ull << file; }
inline constexpr Bitboard file_bb(Square sq) { return file_bb(get_file(sq)); }

enum Rank { rank1, rank2, rank3, rank4, rank5, rank6, rank7, rank8 };
inline constexpr Rank get_rank(Square sq) { return Rank(sq >> 3); }
inline constexpr Bitboard rank_bb(Rank rank) { return 255ull << (8 * rank); }
inline constexpr Bitboard rank_bb(Square sq) { return rank_bb(get_rank(sq)); }

inline constexpr Square make_square(int file, int rank) { return Square(rank * 8 + file); }

// The rank as seen by a color: the first rank of black is the eighth one
inline constexpr Rank relative_rank(PieceColor c, Square sq) { return Rank(get_rank(sq) ^ (c == White ? 0 : 7)); }
// The square as seen by a color (mirrored vertically for black)
inline constexpr Square relative_square(PieceColor c, Square sq) { return Square(sq ^ (c == White ? 0 : 56)); }

using CastlingRights = uint8_t;
enum : uint8_t {
   NoCastling    = 0,
   White_OO      = 1,
   Black_OO      = 1 << 1,
   White_OOO     = 1 << 2,
   Black_OOO     = 1 << 3,
   KingSide      = White_OO  | Black_OO,
   QueenSide     = White_OOO | Black_OOO,
   WhiteCastling = White_OO  | White_OOO,
   BlackCastling = Black_OO  | Black_OOO,
   AnyCastling   = WhiteCastling | BlackCastling,
};

enum MoveType {
   Normal,
   Promotion,
   En_passant,
   Castling,
};

/*
  A move packed in 16 bits, so that it can be copied for free and stored in
  the transposition table:
     bit 0-5: the origin square
     bit 6-11: the target square
     bit 12-13: promotion type (Knight, Bishop, Rook or Queen)
     bit 14-15: special move flag: promotion (1), en passant (2), castling (3)

  Castling is encoded as the king moving two squares. The default constructed
  move (A1 to A1) is never legal and is used as "no move". Asking for the
  promotion to a king or a pawn gives "no move" too.
*/
class Move {
public:
   constexpr Move() = default;
   constexpr Move(Square from, Square to, MoveType mt = Normal, PieceType promotion = Knight)
      : data_{ uint16_t(mt == Promotion && promotion > Queen ? 0 : from | to << 6 | (promotion & 3) << 12 | mt << 14) } {}
   static constexpr Move from_raw(uint16_t raw) { Move m; m.data_ = raw; return m; }

   constexpr Square from() const { return Square(data_ & 63); }
   constexpr Square to() const { return Square(data_ >> 6 & 63); }
   constexpr MoveType type() const { return MoveType(data_ >> 14); }
   // NoType if the move isn't a promotion
   constexpr PieceType promotion() const { return type() == Promotion ? PieceType(data_ >> 12 & 3) : NoType; }
   constexpr uint16_t raw() const { return data_; }

   constexpr explicit operator bool() const { return data_ != 0; }
   constexpr bool operator==(Move other) const { return data_ == other.data_; }
   constexpr bool operator!=(Move other) const { return data_ != other.data_; }

private:
   uint16_t data_ = 0;
};

/*
  A fixed capacity list of moves: move generation never allocates.

  With the piece counts accepted by the FEN parser (at most 9 queens, or 10
  rooks/bishops/knights...) the sum of the mobilities on an empty board is
  under 320, so the list can't overflow whatever the position is.
*/
class MoveList {
public:
   static constexpr int capacity = 320;

   MoveList() {}
   void push_back(Move m) { assert(size_ < capacity); moves_[size_++] = m; }
   void clear() { size_ = 0; }
   int size() const { return size_; }
   bool empty() const { return size_ == 0; }
   Move& operator[](int i) { return moves_[i]; }
   Move operator[](int i) const { return moves_[i]; }
   const Move* begin() const { return moves_; }
   const Move* end() const { return moves_ + size_; }
   bool contains(Move m) const {
      for (Move other: *this) if (other == m) return true;
      return false;
   }

private:
   // The anonymous union leaves the array uninitialised: only the first `size_`
   // moves are ever read, and clearing the rest at each node would be a waste
   union { Move moves_[capacity]; };
   int size_ = 0;
};

// A pair of middlegame and endgame scores
struct Score {
   int mg = 0;
   int eg = 0;
   constexpr Score operator+(Score o) const { return { mg + o.mg, eg + o.eg }; }
   constexpr Score operator-(Score o) const { return { mg - o.mg, eg - o.eg }; }
   constexpr Score operator*(int n) const { return { mg * n, eg * n }; }
   Score& operator+=(Score o) { mg += o.mg; eg += o.eg; return *this; }
   Score& operator-=(Score o) { mg -= o.mg; eg -= o.eg; return *this; }
   constexpr bool operator==(Score o) const { return mg == o.mg && eg == o.eg; }
};

} // namespace Chess
