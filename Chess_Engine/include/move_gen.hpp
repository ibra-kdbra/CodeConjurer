/*
This was made by ibra-kdbra 
https://github.com/ibra-kdbra
I'm trying to build this with all programming languages I konw.
*/

#pragma once

#include <atomic>

#include "position.hpp"
#include "utils.hpp"

namespace Chess
{

enum GenType {
   AllMoves,
   // Captures, en passant and promotions to a queen: what quiescence search looks at
   Captures,
};

/*!
   Generate the legal moves of a position, and add them to a list.
   Pins and checks are handled during the generation: there is no need to make
   a move to know that it was legal.
*/
template <GenType type = AllMoves>
void generate_legal_moves(const Position& pos, MoveList& list);

/*!
   Count the positions reached after `depth` plies, to verify move generation:
   https://www.chessprogramming.org/Perft_Results
   @param stop: if given, the count is abandoned as soon as it is true.
*/
uint64_t perft(Position& pos, int depth, const std::atomic<bool>* stop = nullptr);

} // namespace Chess
