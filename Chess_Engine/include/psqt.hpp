#pragma once

#include <algorithm>
#include <array>

#include "utils.hpp"

namespace Chess
{

/*
  Material values and piece-square tables: what each piece is worth, and how
  much more or less on each square.

  Like the other weights of the evaluation, they were found by logistic
  regression: the values that best predict the results of games played by the
  engine against itself.

  The tables are written as a player sees the board with white at the bottom,
  for the files A to D only: the other half of the board is its mirror image.
  They are ordered as PieceType.
*/
using HalfTable = std::array<std::array<int, 32>, 6>;

inline constexpr std::array<int, 6> mg_value { 281, 297, 362, 995, 0, 55 };
inline constexpr std::array<int, 6> eg_value { 350, 387, 631, 1085, 0, 129 };

inline constexpr HalfTable mg_table {{
   {{ // Knight
       -23,  -13,   -6,   -1,
       -16,   -9,   -2,    3,
        -2,    3,    8,   14,
         9,    7,   16,   27,
         5,    7,   13,   17,
       -12,   -2,   -2,   12,
       -12,  -12,  -11,    2,
       -20,  -24,  -13,   -1,
   }},
   {{ // Bishop
        -9,   -9,   -8,   -5,
        -8,   -7,   -5,   -1,
        -8,   -3,    0,    5,
        -3,    4,    5,   11,
        -8,   -6,    0,   14,
        -9,    0,    9,    1,
         0,    7,   12,    0,
        -5,   -5,  -10,   -6,
   }},
   {{ // Rook
        12,   13,   14,   15,
        12,   12,   14,   15,
         3,    7,   10,   13,
        -5,   -3,    4,    6,
       -10,   -8,   -2,    0,
       -16,  -13,   -6,   -1,
       -19,   -9,   -1,    5,
       -10,   -9,    5,    9,
   }},
   {{ // Queen
        10,    9,    7,    7,
        10,    7,    7,    7,
        10,    6,    6,    7,
         7,    2,    2,    4,
        -5,   -4,   -5,   -5,
        -6,   -3,   -3,   -9,
        -4,   -5,    5,    2,
        -1,   -3,   -3,   -1,
   }},
   {{ // King
        -7,   -5,   -5,   -5,
        -6,   -5,   -5,   -5,
        -6,   -6,   -6,   -6,
        -6,   -7,   -7,   -8,
        -5,   -7,   -8,  -10,
        -2,   -2,  -10,  -16,
         9,    8,   -3,  -19,
         9,   22,   -1,   -7,
   }},
   {{ // Pawn
         0,    0,    0,    0,
        15,   14,   18,   22,
        14,   12,   18,   22,
        -2,    1,    8,   10,
        -5,   -8,    1,    4,
        -5,    8,   -5,   -7,
       -10,   10,    0,  -13,
         0,    0,    0,    0,
   }},
}};

inline constexpr HalfTable eg_table {{
   {{ // Knight
        -5,   -1,    3,    6,
        -2,    1,    5,    6,
         3,    5,    7,   11,
         6,    9,   10,   18,
         0,    5,    9,   14,
        -7,   -4,    1,    8,
        -9,   -8,   -5,   -4,
       -12,  -13,  -11,   -5,
   }},
   {{ // Bishop
         6,    6,    8,   10,
         7,    9,    9,   12,
         7,   11,   15,   13,
         7,   14,   16,   19,
         2,    5,   13,   13,
        -2,    0,   10,    8,
        -9,  -11,   -1,   -2,
       -12,  -14,  -14,  -12,
   }},
   {{ // Rook
        24,   22,   25,   23,
        21,   26,   24,   20,
        20,   23,   22,   21,
        17,   19,   20,   16,
         8,   11,   15,   12,
        -5,    1,    4,    2,
       -13,   -7,   -4,   -4,
       -15,   -7,   -9,   -8,
   }},
   {{ // Queen
        18,   17,   13,   14,
        18,   16,   15,   17,
        18,   18,   19,   21,
        17,   17,   18,   21,
         9,   10,   13,   15,
         2,    3,    5,    5,
        -3,   -5,   -7,   -8,
        -6,   -8,  -11,  -18,
   }},
   {{ // King
         1,    7,   12,   12,
         6,   10,   14,   14,
         5,    8,   13,   14,
        -2,    4,   12,   13,
        -5,   -4,    8,   13,
        -7,   -6,    4,    8,
        -2,   -2,    2,    5,
        -4,   -3,   -6,   -7,
   }},
   {{ // Pawn
         0,    0,    0,    0,
        14,   15,   16,   15,
        19,   16,   14,    8,
         7,    3,    5,    1,
        -4,    2,    1,   -3,
       -11,   -3,  -12,    1,
        -5,   11,    5,    4,
         0,    0,    0,    0,
   }},
}};

// How much each piece weighs in the game phase: 24 is the starting position,
// 0 means that only kings and pawns are left
inline constexpr std::array<int, 6> phase_weight { 1, 1, 2, 4, 0, 0 };
inline constexpr int max_phase = 24;

using PieceSquareTable = std::array<std::array<Score, 64>, 12>;

constexpr PieceSquareTable make_piece_square_table() {
   PieceSquareTable res{};
   for (int pt = 0; pt < 6; ++pt) {
      for (int sq = 0; sq < 64; ++sq) {
         const int file = std::min(sq & 7, 7 - (sq & 7));
         const int i = 4 * (7 - (sq >> 3)) + file;
         const Score s { mg_value[pt] + mg_table[pt][i], eg_value[pt] + eg_table[pt][i] };
         res[pt][sq] = s;
         res[pt + 6][sq ^ 56] = { -s.mg, -s.eg };
      }
   }
   return res;
}

// Material and placement of each piece on each square, from white's point of view
inline constexpr PieceSquareTable piece_square_table = make_piece_square_table();

} // namespace Chess
