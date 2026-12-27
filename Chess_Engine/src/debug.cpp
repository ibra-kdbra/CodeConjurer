/*
This was made by ibra-kdbra 
https://github.com/ibra-kdbra
I'm trying to build this with all programming languages I konw.
*/

#include "debug.hpp"

#include <array>
#include <cstdlib>
#include <iomanip>
#include <ostream>
#include <sstream>

#include "search.hpp"

using std::string;

namespace Chess
{

std::ostream& operator<<(std::ostream& os, PieceColor c) {
   return os << (c == White ? "White" : c == Black ? "Black" : "NoColor");
}

string pt_to_str(PieceType pt) {
   static const std::array<string, 6> names { "Knight", "Bishop", "Rook", "Queen", "King", "Pawn" };
   return pt >= Knight && pt <= Pawn ? names[pt] : "";
}

string quote(const string& str) {
   string res = "'";
   for (const char c: str.substr(0, 40)) res += c >= ' ' && c <= '~' ? c : '?';
   return res + (str.size() > 40 ? "...'" : "'");
}

string describe_score(int score, PieceColor side) {
   if (is_mate_score(score)) {
      const bool white_wins = (score > 0) == (side == White);
      return string(white_wins ? "white" : "black") + " mates in " + std::to_string(std::abs(mate_distance(score)));
   }
   const int cp = side == White ? score : -score;
   std::ostringstream res;
   res << (cp < 0 ? '-' : '+') << std::abs(cp) / 100 << '.' << std::setw(2) << std::setfill('0') << std::abs(cp) % 100;
   return res.str();
}

string sqstr(Square sq) {
   if (!is_ok(sq)) return "-";
   return { char('a' + get_file(sq)), char('1' + get_rank(sq)) };
}

std::ostream& operator<<(std::ostream& os, Square sq) {
   return os << (is_ok(sq) ? sqstr(sq) : "No Square");
}

void print_bb(std::ostream& os, Bitboard bb) {
   for (int rank = 7; rank >= 0; --rank) {
      for (int file = 0; file < 8; ++file) {
         os << (bb & sqbb(make_square(file, rank)) ? '1' : '.');
      }
      os << '\n';
   }
   os << '\n';
}

void print_board(std::ostream& os, const Position& pos) {
   for (int rank = 7; rank >= 0; --rank) {
      os << rank + 1 << "  ";
      for (int file = 0; file < 8; ++file) {
         const PieceBBIndex piece = pos.piece_on(make_square(file, rank));
         os << (piece == invalid_index ? '.' : "NBRQKPnbrqkp"[piece]) << (file < 7 ? ' ' : '\n');
      }
   }
   os << "\n   a b c d e f g h\n\n";
   os << "Fen: " << pos.fen() << '\n';
   const auto flags = os.flags();
   const auto fill = os.fill();
   os << "Key: " << std::hex << std::setfill('0') << std::setw(16) << pos.key() << '\n';
   os.flags(flags);
   os.fill(fill);
}

} // namespace Chess
