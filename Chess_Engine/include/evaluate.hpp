/*
This was made by ibra-kdbra 
https://github.com/ibra-kdbra
I'm trying to build this with all programming languages I konw.
*/

#pragma once

#include <vector>

#include "position.hpp"
#include "utils.hpp"

namespace Chess
{

/*
  Static evaluation of a position, in centipawns.

  The score is a sum of terms, each one having a middlegame and an endgame
  value that are blended according to the pieces left on the board:
     - material and piece-square tables (updated incrementally by `Position`)
     - mobility of the pieces
     - pawn structure: doubled, isolated, backward, connected and passed pawns
     - king safety: pawn shield and enemy pieces aiming around the king
     - bishop pair, rooks on open files, pieces under attack of weaker ones
     - corrections for endgames that can't be won, or that are won by driving
       a lonely king to the edge of the board

  The evaluation is symmetric: mirroring the board and swapping the colors
  gives exactly the same score.
*/
class Evaluator {
public:
   //! @param pawn_cache_size: number of entries of the pawn cache, a power of two.
   explicit Evaluator(size_t pawn_cache_size = 1 << 14);
   //! @return the score from the point of view of the side to move.
   int evaluate(const Position& pos);
   void clear();

private:
   // Pawns don't move often: what depends only on them is kept in a small cache
   struct PawnEntry {
      Key key = 0;
      Score score{};
      Bitboard passed = 0;
   };
   static PawnEntry evaluate_pawns(const Position& pos);

   std::vector<PawnEntry> pawn_cache_;
};

//! Same as `Evaluator::evaluate()` without the cache, slower but convenient.
int evaluate(const Position& pos);

} // namespace Chess
