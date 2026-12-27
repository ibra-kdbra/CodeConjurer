#pragma once

#include <random>
#include <string>
#include <vector>

#include "move_gen.hpp"
#include "position.hpp"

// Set by the option --extended
extern bool extended_tests;

namespace test
{

using namespace Chess;

inline const std::string kiwipete = "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1";

inline MoveList legal_moves(const Position& pos) {
   MoveList moves;
   generate_legal_moves(pos, moves);
   return moves;
}

// The same position with the board mirrored vertically and the colors swapped
inline std::string mirror_fen(const std::string& fen) {
   const Position pos{ fen };
   std::string res;
   for (int rank = 0; rank < 8; ++rank) {
      int empty = 0;
      for (int file = 0; file < 8; ++file) {
         const PieceBBIndex piece = pos.piece_on(make_square(file, rank));
         if (piece == invalid_index) {
            ++empty;
            continue;
         }
         if (empty) res += std::to_string(empty);
         empty = 0;
         res += "nbrqkpNBRQKP"[piece];
      }
      if (empty) res += std::to_string(empty);
      if (rank < 7) res += '/';
   }
   res += pos.side_to_move() == White ? " b " : " w ";
   const CastlingRights cr = pos.castling_rights();
   if (cr & White_OO)  res += 'k';
   if (cr & White_OOO) res += 'q';
   if (cr & Black_OO)  res += 'K';
   if (cr & Black_OOO) res += 'Q';
   if (!cr) res += '-';
   const Square ep = pos.enpassant_square();
   if (ep == NoSquare) res += " -";
   else res += std::string(" ") + char('a' + get_file(ep)) + (get_rank(ep) == rank3 ? '6' : '3');
   return res + " " + std::to_string(pos.fifty_move_counter()) + " 1";
}

/*
  Play random games, always the same ones, and call a function on each position
  with the move that is about to be played.
*/
template <typename Function>
void random_games(const std::string& fen, int games, int length, Function&& function) {
   std::mt19937 random{ 12345 };
   for (int game = 0; game < games; ++game) {
      Position pos{ fen };
      for (int ply = 0; ply < length; ++ply) {
         const MoveList moves = legal_moves(pos);
         if (moves.empty()) break;
         const Move m = moves[int(random() % unsigned(moves.size()))];
         function(pos, m);
         pos.make(m);
      }
   }
}

// Positions with everything a game can contain: castling, en passant, promotions...
inline const std::vector<std::string> varied_positions {
   standard_chess,
   kiwipete,
   "r3k2r/Pppp1ppp/1b3nbN/nP6/BBP1P3/q4N2/Pp1P2PP/R2Q1RK1 w kq - 0 1",
   "rnbq1k1r/pp1Pbppp/2p5/8/2B5/8/PPP1NnPP/RNBQK2R w KQ - 1 8",
   "8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1",
   "4k3/pppppppp/8/8/8/8/PPPPPPPP/4K3 w - - 0 1",
   "8/PPPk4/8/8/8/8/4Kppp/8 w - - 0 1",
};

} // namespace test
