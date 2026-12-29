// Moves as text: the short notation of game records (SAN) and coordinates such as g1f3.
#pragma once

#include <string>
#include <string_view>

#include "chess3d/rules/position.hpp"

namespace chess {

/// "Nbd2", "exd5", "O-O", "a8=N+": the shortest form that names the move, with + or # when it gives check or mate.
std::string toSan(const Position& position, Move move);

/// "g1f3", "a7a8n"; castling is the move of the king.
std::string toCoordinates(Move move);

/// Reads a move in either notation. Zeros for castling, a missing +, #, x or =, comments such as "!?" and more distinction than
/// necessary are accepted. When the text is not exactly one legal move, the result is empty and `error` gives the reason.
Move parseMove(const Position& position, std::string_view text, std::string& error);

}  // namespace chess
