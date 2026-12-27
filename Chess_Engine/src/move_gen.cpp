/*
This was made by ibra-kdbra 
https://github.com/ibra-kdbra
I'm trying to build this with all programming languages I konw.
*/

#include "move_gen.hpp"

#include "bitboard.hpp"

namespace Chess
{

namespace
{

// What every generator needs to know about the position
struct Context {
   const Position& pos;
   MoveList& list;
   PieceColor us;
   Square king;
   Bitboard occ;
   // Squares reachable by any piece but the king: when in check, either the
   // checker is taken or something is put between it and the king
   Bitboard targets;
   Bitboard pinned;

   // A pinned piece can only move along the line of the pin
   bool breaks_pin(Square from, Square to) const {
      return pinned & sqbb(from) && !(line_bb(king, from) & sqbb(to));
   }
};

template <GenType type>
void add_promotions(MoveList& list, Square from, Square to) {
   list.push_back({ from, to, Promotion, Queen });
   if (type == Captures) return;
   for (auto pt: { Knight, Rook, Bishop }) list.push_back({ from, to, Promotion, pt });
}

template <GenType type>
void add_pawn_moves(const Context& ctx, Bitboard targets, int distance) {
   while (targets) {
      const Square to = pop_lsb(targets);
      const Square from = to - distance;
      if (ctx.breaks_pin(from, to)) continue;
      if (sqbb(to) & (rank_bb(rank1) | rank_bb(rank8))) add_promotions<type>(ctx.list, from, to);
      else ctx.list.push_back({ from, to });
   }
}

template <GenType type>
void generate_pawn_moves(const Context& ctx) {
   const Position& pos = ctx.pos;
   const PieceColor us = ctx.us;
   const int forward = 8 * pawn_direction(us);
   const Bitboard pawns = pos.pieces(us, Pawn);
   const Bitboard enemies = pos.pieces(~us) & ctx.targets;
   const Bitboard empty = ~ctx.occ;
   const Bitboard front = shift_forward(us, pawns);

   add_pawn_moves<type>(ctx, shift_west(front) & enemies, forward - 1);
   add_pawn_moves<type>(ctx, shift_east(front) & enemies, forward + 1);

   const Bitboard push = front & empty;
   if (type == AllMoves) {
      const Bitboard third_rank = us == White ? rank_bb(rank3) : rank_bb(rank6);
      const Bitboard double_push = shift_forward(us, push & third_rank) & empty;
      add_pawn_moves<type>(ctx, push & ctx.targets, forward);
      add_pawn_moves<type>(ctx, double_push & ctx.targets, 2 * forward);
   }
   else {
      const Bitboard last_rank = us == White ? rank_bb(rank8) : rank_bb(rank1);
      add_pawn_moves<type>(ctx, push & last_rank & ctx.targets, forward);
   }

   const Square ep = pos.enpassant_square();
   if (ep == NoSquare) return;
   const Square taken = ep - forward;
   Bitboard candidates = pawn_attacks(~us, ep) & pawns;
   while (candidates) {
      const Square from = pop_lsb(candidates);
      // Two pawns disappear from the same rank, neither checks nor pins say if
      // the king is exposed: look at the resulting position instead
      const Bitboard occ = (ctx.occ ^ sqbb(from) ^ sqbb(taken)) | sqbb(ep);
      if (!(pos.attackers_to(ctx.king, occ) & pos.pieces(~us) & ~sqbb(taken))) {
         ctx.list.push_back({ from, ep, En_passant });
      }
   }
}

template <GenType type>
void generate_king_moves(const Context& ctx) {
   const Position& pos = ctx.pos;
   const PieceColor us = ctx.us;
   // The king doesn't protect the squares behind it from a slider
   const Bitboard occ = ctx.occ ^ sqbb(ctx.king);

   Bitboard targets = king_attacks(ctx.king) & (type == Captures ? pos.pieces(~us) : ~pos.pieces(us));
   while (targets) {
      const Square to = pop_lsb(targets);
      if (!pos.is_attacked(to, ~us, occ)) ctx.list.push_back({ ctx.king, to });
   }

   if (type == Captures || pos.in_check()) return;
   const CastlingRights rights = pos.castling_rights();
   if (rights & (us == White ? White_OO : Black_OO)
      && !(ctx.occ & (sqbb(ctx.king + 1) | sqbb(ctx.king + 2)))
      && !pos.is_attacked(ctx.king + 1, ~us, occ)
      && !pos.is_attacked(ctx.king + 2, ~us, occ)
   ) {
      ctx.list.push_back({ ctx.king, ctx.king + 2, Castling });
   }
   // The rook can go through an attacked square, but not through a piece
   if (rights & (us == White ? White_OOO : Black_OOO)
      && !(ctx.occ & (sqbb(ctx.king - 1) | sqbb(ctx.king - 2) | sqbb(ctx.king - 3)))
      && !pos.is_attacked(ctx.king - 1, ~us, occ)
      && !pos.is_attacked(ctx.king - 2, ~us, occ)
   ) {
      ctx.list.push_back({ ctx.king, ctx.king - 2, Castling });
   }
}

} // namespace

template <GenType type>
void generate_legal_moves(const Position& pos, MoveList& list) {
   const PieceColor us = pos.side_to_move();
   Context ctx{ pos, list, us, pos.king_square(us), pos.pieces(), ~0ull, 0 };

   generate_king_moves<type>(ctx);
   if (pos.in_check()) {
      // Only the king can escape from two attackers
      if (more_than_one(pos.checkers())) return;
      ctx.targets = between_bb(ctx.king, lsb(pos.checkers()));
   }
   ctx.pinned = pos.pinned();

   generate_pawn_moves<type>(ctx);

   const Bitboard targets = ctx.targets & (type == Captures ? pos.pieces(~us) : ~pos.pieces(us));
   for (auto pt: { Knight, Bishop, Rook, Queen }) {
      Bitboard pieces = pos.pieces(us, pt);
      while (pieces) {
         const Square from = pop_lsb(pieces);
         Bitboard moves = piece_attacks(pt, from, ctx.occ) & targets;
         if (ctx.pinned & sqbb(from)) moves &= line_bb(ctx.king, from);
         while (moves) list.push_back({ from, pop_lsb(moves) });
      }
   }
}

template void generate_legal_moves<AllMoves>(const Position& pos, MoveList& list);
template void generate_legal_moves<Captures>(const Position& pos, MoveList& list);

uint64_t perft(Position& pos, int depth, const std::atomic<bool>* stop) {
   if (depth <= 0) return 1;
   if (stop && stop->load(std::memory_order_relaxed)) return 0;
   MoveList moves;
   generate_legal_moves(pos, moves);
   // The moves are legal, no need to make them to count them
   if (depth == 1) return moves.size();

   uint64_t nodes = 0;
   for (const Move m: moves) {
      pos.make(m);
      nodes += perft(pos, depth - 1, stop);
      pos.unmake();
   }
   return nodes;
}

} // namespace Chess
