/*
This was made by ibra-kdbra 
https://github.com/ibra-kdbra
I'm trying to build this with all programming languages I konw.
*/

#pragma once

#include <array>
#include <cassert>

#include "utils.hpp"

namespace Chess
{

constexpr bool more_than_one(Bitboard b) { return b & (b - 1); }

// WARNING: the following functions work only with GCC, Clang or ICC
inline int popcnt(Bitboard b) {
#if defined(__x86_64__) && !defined(__POPCNT__)
   // Without the instruction (see the option CHESS_NATIVE) the builtin is a
   // function call, which is slower than this
   b -= b >> 1 & 0x5555555555555555ull;
   b = (b & 0x3333333333333333ull) + (b >> 2 & 0x3333333333333333ull);
   b = (b + (b >> 4)) & 0x0F0F0F0F0F0F0F0Full;
   return int(b * 0x0101010101010101ull >> 56);
#else
   return __builtin_popcountll(b);
#endif
}
inline Square lsb(Bitboard b) {
   assert(b);
   return Square(__builtin_ctzll(b));
}
inline Square pop_lsb(Bitboard& b) {
   const Square sq = lsb(b);
   b &= b - 1;
   return sq;
}

// Move all the bits of a bitboard, the ones leaving the board are dropped
inline constexpr Bitboard shift_north(Bitboard b) { return b << 8; }
inline constexpr Bitboard shift_south(Bitboard b) { return b >> 8; }
inline constexpr Bitboard shift_east(Bitboard b) { return b << 1 & ~file_bb(fileA); }
inline constexpr Bitboard shift_west(Bitboard b) { return b >> 1 & ~file_bb(fileH); }
inline constexpr Bitboard shift_forward(PieceColor c, Bitboard b) { return c == White ? b << 8 : b >> 8; }

// All squares attacked by a set of pawns
inline constexpr Bitboard pawns_attacks_bb(PieceColor c, Bitboard pawns) {
   const Bitboard front = shift_forward(c, pawns);
   return shift_east(front) | shift_west(front);
}

/*!
   Attacks of a rook or a bishop, computed by walking the board.
   Slow: it is only used to fill the tables below, and to test them.
*/
Bitboard slow_sliding_attacks(Square sq, PieceType pt, Bitboard occ);

/*
  "Fancy" magic bitboards: multiplying the blockers seen by a slider with a
  well chosen constant gathers them in the upper bits, which gives an index in
  a table of precomputed attacks.
  https://www.chessprogramming.org/Magic_Bitboards
*/
struct Magic {
   Bitboard mask;
   Bitboard magic;
   const Bitboard* attacks;
   unsigned shift;
   Bitboard operator()(Bitboard occ) const { return attacks[((occ & mask) * magic) >> shift]; }
};

struct AttackTables {
   std::array<Magic, 64> rook;
   std::array<Magic, 64> bishop;
   std::array<Bitboard, 64> knight;
   std::array<Bitboard, 64> king;
   std::array<std::array<Bitboard, 64>, 2> pawn;
   std::array<std::array<Bitboard, 64>, 64> between;
   std::array<std::array<Bitboard, 64>, 64> line;
};

extern AttackTables attack_tables;
bool fill_attack_tables();

// Being initialised here and not in the .cpp file guarantees that the tables
// are filled before the global variables of any file including this header
inline const bool attack_tables_filled = fill_attack_tables();

inline Bitboard rook_attacks(Square sq, Bitboard occ) { return attack_tables.rook[sq](occ); }
inline Bitboard bishop_attacks(Square sq, Bitboard occ) { return attack_tables.bishop[sq](occ); }
inline Bitboard knight_attacks(Square sq) { return attack_tables.knight[sq]; }
inline Bitboard king_attacks(Square sq) { return attack_tables.king[sq]; }
inline Bitboard pawn_attacks(PieceColor c, Square sq) { return attack_tables.pawn[c][sq]; }

// Attacks of any piece but a pawn
inline Bitboard piece_attacks(PieceType pt, Square sq, Bitboard occ) {
   switch (pt) {
      case Knight: return knight_attacks(sq);
      case Bishop: return bishop_attacks(sq, occ);
      case Rook:   return rook_attacks(sq, occ);
      case Queen:  return bishop_attacks(sq, occ) | rook_attacks(sq, occ);
      case King:   return king_attacks(sq);
      default:     return 0;
   }
}

/*!
   Squares strictly between two squares of the same line, plus the second one.
   If the squares aren't aligned, the result is only the second one.
*/
inline Bitboard between_bb(Square sq1, Square sq2) { return attack_tables.between[sq1][sq2]; }

// The whole line passing through two squares, or 0 if they aren't aligned
inline Bitboard line_bb(Square sq1, Square sq2) { return attack_tables.line[sq1][sq2]; }

} // namespace Chess
