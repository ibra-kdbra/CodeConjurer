/*
This was made by ibra-kdbra 
https://github.com/ibra-kdbra
I'm trying to build this with all programming languages I konw.
*/

#pragma once

#include <string>
#include <vector>

#include "move_gen.hpp"
#include "position.hpp"
#include "utils.hpp"

namespace Chess
{

enum BoardState { None, Playing, Draw, Checkmate };
enum BoardErr { NoErr, InvalidMove, NoMoveToUnmake, GameOver };
enum DrawReason { NoDraw, Stalemate, FiftyMoveRule, Repetition, InsufficientMaterial };

/*
  A game of chess: a position, the legal moves, and whether the game is over.
  Unlike `Position`, it checks everything it's asked to do, which makes it the
  one to use from an interface.
*/
class Board {
public:
   /*!
     Load a FEN string and generate legal moves.
     @throw FenError if the string can't be used, see `Position`.
   */
   explicit Board(const std::string& FEN = standard_chess);

   //! Same as above, the board is left untouched if an exception is thrown.
   void load_fen(const std::string& FEN);
   std::string fen() const { return pos_.fen(); }

   BoardState get_state() const { return state_; }
   DrawReason get_draw_reason() const { return draw_reason_; }
   PieceColor side_to_move() const { return pos_.side_to_move(); }
   const Position& position() const { return pos_; }

   Bitboard white_pieces() const { return pos_.pieces(White); }
   Bitboard black_pieces() const { return pos_.pieces(Black); }
   Bitboard all_pieces() const { return pos_.pieces(); }
   //! If the type is `NoType`, all the pieces of the color are returned.
   Bitboard get_pieces(PieceColor c, PieceType pt = NoType) const;

   //! `NoType` if the square is empty.
   PieceType get_piece_type(Square sq) const { return type_of(get_pieceBB_index(sq)); }
   //! `NoColor` if the square is empty.
   PieceColor get_piece_color(Square sq) const { return color_of(get_pieceBB_index(sq)); }
   //! `invalid_index` if the square is empty.
   PieceBBIndex get_pieceBB_index(Square sq) const { return is_ok(sq) ? pos_.piece_on(sq) : invalid_index; }
   bool is_square_occupied(Square sq) const { return get_pieceBB_index(sq) != invalid_index; }

   //! Is the king of the side to move in check?
   bool in_check() const { return pos_.in_check(); }

   //! All the legal moves, there are none when the game is over.
   const MoveList& get_moves() const { return moves_; }
   //! The squares that a piece can legally reach.
   std::vector<Square> get_possible_moves(Square sq) const;
   bool is_valid_move(Square from, Square to) const { return bool(find_move(from, to, Queen)); }

   // These only make sense for valid moves
   bool is_capture(Square from, Square to) const;
   bool is_castle(Square from, Square to) const;
   bool is_promotion(Square from, Square to) const;

   /*!
      Make a move.
      @param promote_to: ignored if the move isn't a promotion.
      @return `GameOver` if the game has already ended, `InvalidMove` if the
      move isn't legal, otherwise `NoErr`.
   */
   BoardErr make_move(Square from, Square to, PieceType promote_to = Queen);
   BoardErr make_move(Move m);

   /*!
      Take back the last move.
      @return `NoMoveToUnmake` if there is none, `NoErr` otherwise.
   */
   BoardErr unmake_move();

   //! The moves played since the FEN string was loaded.
   const std::vector<Move>& move_history() const { return history_; }

   //! Did the position appear three times?
   bool is_draw_by_repetition() const { return pos_.count_repetitions() >= 2; }

private:
   Move find_move(Square from, Square to, PieceType promote_to) const;
   void update();

   Position pos_;
   MoveList moves_;
   std::vector<Move> history_;
   BoardState state_ = None;
   DrawReason draw_reason_ = NoDraw;
};

} // namespace Chess
