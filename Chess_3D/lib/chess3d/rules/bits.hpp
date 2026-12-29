// Sets of squares as 64-bit numbers, and the squares each piece attacks.
//
// Squares are counted from a1 = 0 along the ranks to h8 = 63; bit n stands for square n.
#pragma once

#include <cstdint>

#if defined(_MSC_VER)
#include <intrin.h>
#include <stdlib.h>
#endif

namespace chess {

using SquareSet = std::uint64_t;
using Square = int;

constexpr Square noSquare = -1;

constexpr int fileOf(Square s) { return s & 7; }
constexpr int rankOf(Square s) { return s >> 3; }
constexpr Square makeSquare(int file, int rank) { return rank * 8 + file; }
constexpr SquareSet bit(Square s) { return SquareSet{1} << s; }
constexpr bool isLight(Square s) { return ((fileOf(s) + rankOf(s)) & 1) != 0; }

constexpr SquareSet fileA = 0x0101010101010101ULL;
constexpr SquareSet rank1 = 0xffULL;
constexpr SquareSet fileSet(int file) { return fileA << file; }
constexpr SquareSet rankSet(int rank) { return rank1 << (8 * rank); }
constexpr SquareSet lightSquares = 0x55aa55aa55aa55aaULL;

#if defined(_MSC_VER)
inline int count(SquareSet set) { return static_cast<int>(__popcnt64(set)); }
inline Square lowest(SquareSet set) {
    unsigned long index = 0;
    _BitScanForward64(&index, set);
    return static_cast<Square>(index);
}
inline SquareSet flipRanks(SquareSet set) { return _byteswap_uint64(set); }
#else
inline int count(SquareSet set) { return __builtin_popcountll(set); }
inline Square lowest(SquareSet set) { return __builtin_ctzll(set); }
inline SquareSet flipRanks(SquareSet set) { return __builtin_bswap64(set); }
#endif

/// Removes the lowest square from the set and returns it. The set must not be empty.
inline Square popLowest(SquareSet& set) {
    const Square s = lowest(set);
    set &= set - 1;
    return s;
}

/// Everything about lines and steps that does not depend on a position. Built once at the start of the program.
struct BoardGeometry {
    BoardGeometry();

    SquareSet pawn[2][64];  // [0]: attacked by a white pawn on the square, [1]: by a black pawn
    SquareSet knight[64];
    SquareSet king[64];
    SquareSet file[64];          // the lines through a square, without the square itself
    SquareSet diagonal[64];      // a1-h8 direction
    SquareSet antiDiagonal[64];  // a8-h1 direction
    std::uint8_t rank[8][64];    // attacks along a rank for each file and the six inner squares
    SquareSet between[64][64];   // squares strictly between two squares of one line, otherwise empty
    SquareSet line[64][64];      // the whole line through two squares, otherwise empty
};

extern const BoardGeometry geometry;

/// Attacks along one line that is not a rank. Subtracting the slider from the occupied squares of the line runs up to the first
/// piece above it; the same on the board turned upside down finds the first piece below it.
inline SquareSet slide(SquareSet occupied, Square s, SquareSet line) {
    SquareSet up = occupied & line;
    SquareSet down = flipRanks(up);
    up -= bit(s);
    down -= flipRanks(bit(s));
    return (up ^ flipRanks(down)) & line;
}

inline SquareSet slideRank(SquareSet occupied, Square s) {
    const int shift = s & 56;
    const auto inner = (occupied >> (shift + 1)) & 63;
    return static_cast<SquareSet>(geometry.rank[fileOf(s)][inner]) << shift;
}

inline SquareSet rookAttacks(Square s, SquareSet occupied) {
    return slide(occupied, s, geometry.file[s]) | slideRank(occupied, s);
}

inline SquareSet bishopAttacks(Square s, SquareSet occupied) {
    return slide(occupied, s, geometry.diagonal[s]) | slide(occupied, s, geometry.antiDiagonal[s]);
}

inline SquareSet queenAttacks(Square s, SquareSet occupied) { return rookAttacks(s, occupied) | bishopAttacks(s, occupied); }

}  // namespace chess
