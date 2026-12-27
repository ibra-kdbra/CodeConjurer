#include "evaluate.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>

#include "bitboard.hpp"
#include "psqt.hpp"

namespace Chess
{

namespace
{

// All the values are { middlegame, endgame }.
// Knight, bishop, rook, queen: value of each reachable square, and the usual number of them
constexpr std::array<Score, 4> mobility_weight {{ { 7, 10 }, { 8, 3 }, { 5, 3 }, { 3, 1 } }};
constexpr std::array<int, 4> mobility_average { 4, 6, 7, 13 };

constexpr Score tempo           { 16, 2 };
constexpr Score bishop_pair     { 29, 61 };
constexpr Score rook_open_file  { 47, -7 };
constexpr Score rook_semi_open  { 15, 21 };
constexpr Score threat_by_pawn  { 61, 45 };
constexpr Score threat_by_minor { 52, 33 };

constexpr Score isolated_pawn { 0, -13 };
constexpr Score doubled_pawn  { 7, -36 };
constexpr Score backward_pawn { 0, -6 };
// By rank, as seen by the owner of the pawn. The piece-square tables already
// contain the value of an average advanced pawn.
constexpr std::array<Score, 8> connected_pawn {{ { 0, 0 }, { 5, -4 }, { 10, 6 }, { 12, 2 }, { 11, 22 }, { 62, 57 }, { 78, 60 }, { 0, 0 } }};
constexpr std::array<Score, 8> passed_pawn    {{ { 0, 0 }, { -17, 15 }, { -14, 24 }, { -14, 16 }, { 2, 14 }, { 32, 38 }, { 63, 88 }, { 0, 0 } }};
// Multiplied by how advanced the pawn is
constexpr Score passed_free_square { 2, 21 };
constexpr int passed_king_distance = 7;

// For each of the three files around the king
constexpr Score shield_close   { 7, 17 };
constexpr Score shield_far     { -1, 17 };
constexpr Score king_open_file { -25, 27 };
// How dangerous it is to have a knight, bishop, rook or queen looking at a
// square around the king
constexpr std::array<int, 4> king_attack_weight { 9, 5, 8, 10 };
constexpr int king_danger_divisor = 45;
constexpr int king_danger_max = 500;

// Not tuned: these only have to show the right direction to the search
constexpr int lone_king_edge     = 12;
constexpr int lone_king_distance = 6;
constexpr int lone_king_corner   = 25;

constexpr Bitboard dark_squares = 0xAA55AA55AA55AA55ull;

constexpr Bitboard adjacent_files(Square sq) {
   const Bitboard file = file_bb(sq);
   return shift_east(file) | shift_west(file);
}

// All the squares of the ranks in front of a square
constexpr Bitboard ranks_in_front(PieceColor c, Square sq) {
   const int rank = get_rank(sq);
   return c == White ? (rank == 7 ? 0 : ~0ull << (8 * (rank + 1))) : (1ull << (8 * rank)) - 1;
}

int distance(Square sq1, Square sq2) {
   return std::max(std::abs(get_file(sq1) - get_file(sq2)), std::abs(get_rank(sq1) - get_rank(sq2)));
}

// 0 in the center, 3 on the edge
int edge_closeness(int coordinate) {
   return coordinate < 4 ? 3 - coordinate : coordinate - 4;
}

struct Attacks {
   Bitboard by_pawns = 0;
   Bitboard by_minors = 0;
};

// Mobility of the pieces, and danger for the enemy king
Score evaluate_pieces(const Position& pos, PieceColor us, Attacks& attacks) {
   const PieceColor them = ~us;
   const Bitboard occ = pos.pieces();
   const Bitboard our_pawns = pos.pieces(us, Pawn);
   const Bitboard their_pawns = pos.pieces(them, Pawn);
   const Bitboard mobility_area = ~(our_pawns | pos.pieces(us, King) | pawns_attacks_bb(them, their_pawns));

   const Square enemy_king = pos.king_square(them);
   const Bitboard king_zone = king_attacks(enemy_king) | sqbb(enemy_king)
                            | shift_forward(them, king_attacks(enemy_king));
   int danger = 0;
   int attackers = 0;

   Score res{};
   for (auto pt: { Knight, Bishop, Rook, Queen }) {
      for (Bitboard bb = pos.pieces(us, pt); bb; ) {
         const Square sq = pop_lsb(bb);
         // Pieces aiming at the same target through each other work together
         const Bitboard transparent = pt == Bishop ? pos.pieces(us, Queen)
                                    : pt == Rook ? pos.pieces(us, Queen) | pos.pieces(us, Rook)
                                    : 0;
         const Bitboard reach = piece_attacks(pt, sq, occ & ~transparent);
         res += mobility_weight[pt] * (popcnt(reach & mobility_area) - mobility_average[pt]);
         if (pt == Knight || pt == Bishop) attacks.by_minors |= reach;

         const Bitboard aimed = reach & king_zone;
         if (aimed) {
            ++attackers;
            danger += king_attack_weight[pt] * popcnt(aimed);
         }
         if (pt == Rook && !(file_bb(sq) & our_pawns)) {
            res += file_bb(sq) & their_pawns ? rook_semi_open : rook_open_file;
         }
      }
   }
   if (more_than_one(pos.pieces(us, Bishop))) res += bishop_pair;

   // A single piece can't do much, but the danger grows quickly with their number
   if (attackers >= 2) {
      if (!pos.pieces(us, Queen)) danger /= 2;
      res.mg += std::min(danger * danger / king_danger_divisor, king_danger_max);
   }
   return res;
}

Score evaluate_threats(const Position& pos, PieceColor us, const Attacks& attacks) {
   const PieceColor them = ~us;
   const Bitboard heavy = pos.pieces(them, Rook) | pos.pieces(them, Queen);
   const Bitboard pieces = heavy | pos.pieces(them, Knight) | pos.pieces(them, Bishop);
   return threat_by_pawn * popcnt(attacks.by_pawns & pieces)
        + threat_by_minor * popcnt(attacks.by_minors & heavy);
}

Score evaluate_king_shelter(const Position& pos, PieceColor us) {
   const Square king = pos.king_square(us);
   const Bitboard our_pawns = pos.pieces(us, Pawn);
   const Bitboard in_front = ranks_in_front(us, king);
   const Bitboard close = shift_forward(us, king_attacks(king) | sqbb(king)) & in_front;

   Score res{};
   // The king of the edges is protected by three files too
   const int center = std::clamp(int(get_file(king)), 1, 6);
   for (int file = center - 1; file <= center + 1; ++file) {
      const Bitboard pawns = our_pawns & file_bb(File(file)) & in_front;
      if (!pawns) res += king_open_file;
      else if (pawns & rank_bb(king + 8 * pawn_direction(us))) res += shield_close;
      else if (pawns & close) res += shield_far;
   }
   return res;
}

Score evaluate_passed_pawns(const Position& pos, PieceColor us, Bitboard passed) {
   Score res{};
   for (Bitboard bb = passed & pos.pieces(us); bb; ) {
      const Square sq = pop_lsb(bb);
      const Square next = sq + 8 * pawn_direction(us);
      const int advance = std::max(0, relative_rank(us, sq) - rank3);
      if (!(pos.pieces() & sqbb(next))) res += passed_free_square * advance;
      res.eg += passed_king_distance * advance
              * (2 * distance(pos.king_square(~us), next) - distance(pos.king_square(us), next));
   }
   return res;
}

/*
  How much of the score can be trusted, out of 16. Being ahead isn't enough
  to win when there are no pawns left to promote.
*/
int winning_chances(const Position& pos, PieceColor strong) {
   static constexpr std::array<int, 4> value { 3, 3, 5, 9 };
   auto count = [&](PieceColor c) {
      int res = 0;
      for (auto pt: { Knight, Bishop, Rook, Queen }) res += value[pt] * popcnt(pos.pieces(c, pt));
      return res;
   };
   const PieceColor weak = ~strong;

   if (!pos.pieces(strong, Pawn)) {
      const int ours = count(strong);
      // Nobody can force checkmate with two knights
      if (ours == 6 && popcnt(pos.pieces(strong, Knight)) == 2 && !pos.pieces(weak, Pawn)) return 0;
      if (ours - count(weak) <= 3) return ours <= 3 ? 0 : 4;
   }
   // Bishops that can never meet each other
   const Bitboard bishops = pos.pieces(Bishop);
   if (popcnt(pos.pieces(White, Bishop)) == 1 && popcnt(pos.pieces(Black, Bishop)) == 1
      && bishops & dark_squares && bishops & ~dark_squares
      && !pos.pieces(Knight) && !pos.pieces(Rook) && !pos.pieces(Queen)
   ) {
      return 9;
   }
   return 16;
}

// Checkmating a king without any other piece: push it to the edge, and get closer
int lone_king_bonus(const Position& pos, PieceColor strong) {
   const Square weak_king = pos.king_square(~strong);
   const Square strong_king = pos.king_square(strong);
   const int file = get_file(weak_king);
   const int rank = get_rank(weak_king);
   int res = lone_king_edge * (edge_closeness(file) + edge_closeness(rank))
           + lone_king_distance * (7 - distance(strong_king, weak_king));

   const Bitboard bishops = pos.pieces(strong, Bishop);
   if (!pos.pieces(strong, Pawn) && !pos.pieces(strong, Rook) && !pos.pieces(strong, Queen)
      && pos.pieces(strong, Knight) && bishops
   ) {
      // Bishop and knight can only do it in the corners reachable by the bishop.
      // The mirrored file turns the light corners into the dark ones.
      const int f = bishops & dark_squares ? file : 7 - file;
      res += lone_king_corner * (7 - std::min(std::max(f, rank), std::max(7 - f, 7 - rank)));
   }
   return res;
}

} // namespace

Evaluator::Evaluator(size_t pawn_cache_size) : pawn_cache_(pawn_cache_size) {
   assert(pawn_cache_size && !more_than_one(pawn_cache_size));
}

void Evaluator::clear() {
   std::fill(pawn_cache_.begin(), pawn_cache_.end(), PawnEntry{});
}

Evaluator::PawnEntry Evaluator::evaluate_pawns(const Position& pos) {
   PawnEntry entry;
   entry.key = pos.pawn_key();
   for (auto us: { White, Black }) {
      const PieceColor them = ~us;
      const Bitboard ours = pos.pieces(us, Pawn);
      const Bitboard theirs = pos.pieces(them, Pawn);
      Score score{};
      for (Bitboard bb = ours; bb; ) {
         const Square sq = pop_lsb(bb);
         const Rank rank = relative_rank(us, sq);
         const Bitboard in_front = ranks_in_front(us, sq);
         const Bitboard neighbours = ours & adjacent_files(sq);

         const bool doubled = ours & file_bb(sq) & in_front;
         if (doubled) score += doubled_pawn;

         if (!neighbours) {
            score += isolated_pawn;
         }
         else if (neighbours & (rank_bb(sq) | pawn_attacks(them, sq))) {
            score += connected_pawn[rank];
         }
         else if (!(neighbours & ~in_front) && pawn_attacks(us, sq + 8 * pawn_direction(us)) & theirs) {
            // Left behind by the other pawns, and it can't advance safely
            score += backward_pawn;
         }

         if (!doubled && !(theirs & (file_bb(sq) | adjacent_files(sq)) & in_front)) {
            score += passed_pawn[rank];
            entry.passed |= sqbb(sq);
         }
      }
      if (us == White) entry.score += score;
      else entry.score -= score;
   }
   return entry;
}

int Evaluator::evaluate(const Position& pos) {
   PawnEntry& pawns = pawn_cache_[pos.pawn_key() & (pawn_cache_.size() - 1)];
   // An empty entry looks like a position without pawns, which has the same score: 0
   if (pawns.key != pos.pawn_key()) pawns = evaluate_pawns(pos);

   Score score = pos.piece_square_score() + pawns.score;
   std::array<Attacks, 2> attacks;
   for (auto us: { White, Black }) {
      attacks[us].by_pawns = pawns_attacks_bb(us, pos.pieces(us, Pawn));
      // The threats need the attacks found by the first function: in a single sum,
      // the compiler would be free to call them in any order
      Score side = evaluate_pieces(pos, us, attacks[us]);
      side += evaluate_threats(pos, us, attacks[us]);
      side += evaluate_king_shelter(pos, us);
      side += evaluate_passed_pawns(pos, us, pawns.passed);
      if (us == White) score += side;
      else score -= side;
   }
   if (pos.side_to_move() == White) score += tempo;
   else score -= tempo;

   // Promotions can push the phase above the one of the starting position
   const int phase = std::min(pos.phase(), max_phase);
   int res = (score.mg * phase + score.eg * (max_phase - phase)) / max_phase;

   const PieceColor strong = res >= 0 ? White : Black;
   const int chances = winning_chances(pos, strong);
   res = res * chances / 16;
   if (chances == 16 && !more_than_one(pos.pieces(~strong)) && pos.has_non_pawn_material(strong)) {
      const int bonus = lone_king_bonus(pos, strong);
      res += strong == White ? bonus : -bonus;
   }
   return pos.side_to_move() == White ? res : -res;
}

int evaluate(const Position& pos) {
   Evaluator evaluator{ 1 };
   return evaluator.evaluate(pos);
}

} // namespace Chess
