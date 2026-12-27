/*
This was made by ibra-kdbra 
https://github.com/ibra-kdbra
I'm trying to build this with all programming languages I konw.
*/

#pragma once

#include <iosfwd>
#include <string>

#include "position.hpp"
#include "utils.hpp"

namespace Chess
{

std::ostream& operator<<(std::ostream& os, PieceColor c);
std::ostream& operator<<(std::ostream& os, Square sq);
std::string pt_to_str(PieceType pt);
//! A score as a person reads it, always from white's point of view: "+0.35",
//! "white mates in 3". @param side: the one the score is given for.
std::string describe_score(int score, PieceColor side);
//! Lowercase name of a square, for example "e4".
std::string sqstr(Square sq);

//! Something from the input between quotes, for a message: it is cut if it is long, and
//! what isn't plain text is replaced, because it could control the terminal.
std::string quote(const std::string& str);

//! Print a bitboard as a grid of 1 and '.', as seen by white.
void print_bb(std::ostream& os, Bitboard bb);
//! Print the board, its FEN string and its key.
void print_board(std::ostream& os, const Position& pos);

} // namespace Chess
