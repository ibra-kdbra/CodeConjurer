#pragma once

#include <array>
#include <stdexcept>
#include <string>
#include <vector>

#include "bitboard.hpp"
#include "utils.hpp"

namespace Chess
{

inline const std::string standard_chess = "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1";

// Thrown when a FEN string can't be loaded, what() tells the reason
class FenError : public std::invalid_argument {
public:
   using std::invalid_argument::invalid_argument;
};

struct CheckInfo {
   Square enemy_king = NoSquare;
   // From where each type of piece attacks the enemy king
   std::array<Bitboard, 6> squares{};
   // Pieces that hide the enemy king from one of our sliders
   Bitboard discoverers = 0;
};

/*
  A chess position and the way back to the previous ones.

  This is the class used by the search, `make()` and `unmake()` trust their
  arguments: only give them moves coming from `generate_legal_moves()`. See
  `Board` for something that checks what the user is doing.
*/
class Position {
public:
   //! The standard starting position.
   Position();

   /*!
      Load a position from a FEN string. The clocks at the end are optional.
      @throw FenError if the string is malformed, or if the position is
      impossible in a way that would break move generation (missing king, too
      many pieces, pawns on the first or last rank, king that can be taken).

      Castling rights without the king and the rook on their initial squares,
      and en passant squares that no pawn can capture on, are ignored.
   */
   explicit Position(const std::string& fen);

   //! The en passant square is written only if there is a legal capture on it.
   std::string fen() const;

   PieceColor side_to_move() const { return color_to_play_; }
   Bitboard pieces() const { return by_color_[White] | by_color_[Black]; }
   Bitboard pieces(PieceColor c) const { return by_color_[c]; }
   Bitboard pieces(PieceColor c, PieceType pt) const { return by_piece_[piece_index(c, pt)]; }
   Bitboard pieces(PieceType pt) const { return pieces(White, pt) | pieces(Black, pt); }
   PieceBBIndex piece_on(Square sq) const { return on_square_[sq]; }
   Square king_square(PieceColor c) const { return lsb(pieces(c, King)); }

   CastlingRights castling_rights() const { return state().castling_rights; }
   // NoSquare unless en passant is legal
   Square enpassant_square() const { return state().enpassant_square; }
   // Number of plies since the last capture or pawn move
   int fifty_move_counter() const { return state().fifty_move_counter; }
   int fullmove_number() const { return fullmove_number_; }
   Key key() const { return state().key; }
   Key pawn_key() const { return state().pawn_key; }
   // Material and piece-square score from white's point of view, and game phase
   Score piece_square_score() const { return state().psq; }
   int phase() const { return state().phase; }
   Bitboard checkers() const { return state().checkers; }
   bool in_check() const { return state().checkers != 0; }

   //! Pieces of both colors attacking a square, for a given set of occupied squares.
   Bitboard attackers_to(Square sq, Bitboard occ) const;
   bool is_attacked(Square sq, PieceColor by, Bitboard occ) const;
   //! Pieces of the side to move that can't freely move without exposing their king.
   Bitboard pinned() const;

   bool is_capture(Move m) const { return piece_on(m.to()) != invalid_index || m.type() == En_passant; }
   //! What `gives_check()` needs, to be computed once for all the moves of a position.
   CheckInfo check_info() const;
   bool gives_check(Move m, const CheckInfo& info) const;
   bool gives_check(Move m) const { return gives_check(m, check_info()); }
   /*!
      Static exchange evaluation: does the sequence of captures started by a
      move on its target square win at least `threshold`? (in centipawns)
   */
   bool see_ge(Move m, int threshold) const;
   // Knights, bishops, rooks or queens: without them zugzwang is likely
   bool has_non_pawn_material(PieceColor c) const {
      return (pieces(c) & ~pieces(c, Pawn) & ~pieces(c, King)) != 0;
   }

   void make(Move m);
   void unmake();
   //! Pass the turn, forbidden when in check.
   void make_null();
   void unmake_null();
   // Number of moves that can be unmade
   int plies() const { return int(states_.size()) - 1; }
   // The last move, or an empty one after a null move or at the start
   Move last_move() const { return state().move; }

   //! How many times the current position was reached before.
   int count_repetitions() const;
   /*!
      Is the position a draw by repetition for a search started `ply` plies
      ago? Reaching a position again after the root is enough: if it was good to
      go there once, it would be again. Positions of the game before the root need
      the real threefold repetition.
   */
   bool is_repetition(int ply) const;
   bool is_insufficient_material() const;

   // Computed from scratch, used to verify the values updated by `make()`
   Key compute_key() const;
   Key compute_pawn_key() const;
   Score compute_piece_square_score() const;
   int compute_phase() const;

private:
   // What can't be recomputed when a move is taken back
   struct State {
      Key key = 0;
      Key pawn_key = 0;
      Bitboard checkers = 0;
      Score psq{};
      int phase = 0;
      int fifty_move_counter = 0;
      // Repetitions can't cross a null move
      int plies_from_null = 0;
      Square enpassant_square = NoSquare;
      Move move{};
      CastlingRights castling_rights = NoCastling;
      PieceBBIndex captured = invalid_index;
   };

   const State& state() const { return states_.back(); }
   void load(const std::string& fen);
   void put_piece(PieceBBIndex piece, Square sq);
   void remove_piece(Square sq);
   void move_piece(Square from, Square to);
   bool has_legal_enpassant(Square ep, PieceColor by) const;

   std::array<Bitboard, 12> by_piece_{};
   std::array<Bitboard, 2> by_color_{};
   std::array<PieceBBIndex, 64> on_square_{};
   std::vector<State> states_;
   PieceColor color_to_play_ = White;
   int fullmove_number_ = 1;
};

//! Coordinate notation used by the UCI protocol: e2e4, e7e8q, e1g1...
std::string move_to_string(Move m);
//! @return the legal move written in coordinate notation, or an empty move.
Move move_from_string(const Position& pos, const std::string& str);

} // namespace Chess
