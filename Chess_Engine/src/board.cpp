/*
This was made by ibra-kdbra 
https://github.com/ibra-kdbra
I'm trying to build this with all programming languages I konw.
*/

#include "board.hpp"

namespace Chess
{

Board::Board(const std::string& FEN) : pos_{ FEN } {
   update();
}

void Board::load_fen(const std::string& FEN) {
   pos_ = Position{ FEN };
   history_.clear();
   update();
}

Bitboard Board::get_pieces(PieceColor c, PieceType pt) const {
   if (c != White && c != Black) return 0;
   if (pt == NoType) return pos_.pieces(c);
   return pt >= Knight && pt <= Pawn ? pos_.pieces(c, pt) : 0;
}

std::vector<Square> Board::get_possible_moves(Square sq) const {
   std::vector<Square> res;
   for (const Move m: moves_) {
      // The four promotions on a square are the same move here
      if (m.from() == sq && (m.type() != Promotion || m.promotion() == Queen)) res.push_back(m.to());
   }
   return res;
}

bool Board::is_capture(Square from, Square to) const {
   const Move m = find_move(from, to, Queen);
   return m && pos_.is_capture(m);
}

bool Board::is_castle(Square from, Square to) const {
   return find_move(from, to, Queen).type() == Castling;
}

bool Board::is_promotion(Square from, Square to) const {
   return find_move(from, to, Queen).type() == Promotion;
}

Move Board::find_move(Square from, Square to, PieceType promote_to) const {
   for (const Move m: moves_) {
      if (m.from() == from && m.to() == to && (m.type() != Promotion || m.promotion() == promote_to)) return m;
   }
   return Move{};
}

BoardErr Board::make_move(Square from, Square to, PieceType promote_to) {
   if (state_ != Playing) return GameOver;
   const Move m = find_move(from, to, promote_to);
   return m ? make_move(m) : InvalidMove;
}

BoardErr Board::make_move(Move m) {
   if (state_ != Playing) return GameOver;
   if (!moves_.contains(m)) return InvalidMove;
   pos_.make(m);
   history_.push_back(m);
   update();
   return NoErr;
}

BoardErr Board::unmake_move() {
   if (history_.empty()) return NoMoveToUnmake;
   pos_.unmake();
   history_.pop_back();
   update();
   return NoErr;
}

void Board::update() {
   moves_.clear();
   generate_legal_moves(pos_, moves_);
   state_ = Playing;
   draw_reason_ = NoDraw;

   // Checkmate comes first: it wins even on the move that completes the 50 moves
   if (moves_.empty()) {
      state_ = pos_.in_check() ? Checkmate : Draw;
      if (state_ == Draw) draw_reason_ = Stalemate;
      return;
   }
   if (pos_.is_insufficient_material()) draw_reason_ = InsufficientMaterial;
   else if (pos_.fifty_move_counter() >= 100) draw_reason_ = FiftyMoveRule;
   else if (is_draw_by_repetition()) draw_reason_ = Repetition;
   if (draw_reason_ != NoDraw) {
      state_ = Draw;
      moves_.clear();
   }
}

} // namespace Chess
