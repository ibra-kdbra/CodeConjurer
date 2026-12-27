#include "search.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <exception>
#include <new>

#include "evaluate.hpp"
#include "move_gen.hpp"

namespace Chess
{

using std::chrono::milliseconds;

namespace
{

// Bounded counters of how often a move was good, indexed by piece and square
constexpr int history_max = 16384;
using PieceToHistory = std::array<std::array<int16_t, 64>, 12>;

void update_history(int16_t& entry, int bonus) {
   // The more a counter is close to its limit, the harder it is to push it further
   entry += bonus - entry * std::abs(bonus) / history_max;
}
int history_bonus(int depth) {
   return std::min(150 * depth, 1600);
}

// By how many plies late moves are reduced
using ReductionTable = std::array<std::array<int, 64>, 64>;
const ReductionTable reduction_table = [] {
   ReductionTable res{};
   for (int depth = 1; depth < 64; ++depth) {
      for (int count = 1; count < 64; ++count) {
         res[depth][count] = int(0.8 + std::log(depth) * std::log(count) / 2.3);
      }
   }
   return res;
}();
int reduction(int depth, int count) {
   return reduction_table[std::min(depth, 63)][std::min(count, 63)];
}

// Ordered as PieceType, only used to compare captures
constexpr std::array<int, 8> capture_value { 320, 330, 500, 950, 0, 100, 0, 0 };

// Move ordering: hash move, good captures, killers, quiet moves, bad captures
constexpr int score_hash_move     = 1 << 30;
constexpr int score_good_capture  = 1 << 28;
constexpr int score_killer        = 1 << 27;
constexpr int score_bad_capture   = -(1 << 28);
constexpr int score_bad_promotion = -(1 << 29);

// Not a legal move. "Excluding" it from a node searches all the moves, without
// the null move and the transposition table.
constexpr Move impossible_move{ A1, A1, Castling };

struct RootMove {
   Move move;
   // In the current iteration: infinite if it wasn't searched yet, or if it isn't among the best
   int score = -infinite_score;
   Bound bound = ExactBound;
   int previous_score = -infinite_score;
   int selective_depth = 0;
   std::vector<Move> pv;
};

// What the search remembers about each ply of the current line. It isn't kept in
// local variables because it could overflow the small stacks of some platforms.
struct Frame {
   MoveList moves;
   std::array<int, MoveList::capacity> scores;
   std::array<Move, 2> killers{};
   Move excluded{};
   int static_eval = 0;
   // Continuation history of the move played at this ply
   PieceToHistory* continuation = nullptr;
   std::array<Move, max_ply + 1> pv;
   int pv_length = 0;
};

} // namespace

/*
  One search thread. All of them search the same position, and help each other
  through the transposition table. The first one also decides when to stop.
*/
struct Engine::Worker {
   Worker(Engine& engine, int id) : engine{ engine }, id{ id }, frames(max_ply + 4) { clear(); }

   void clear();
   void prepare(const Position& position, const std::vector<Move>& moves);
   void iterative_deepening();
   void report_end();

   bool is_main() const { return id == 0; }
   bool stopped() const { return engine.stop_.load(std::memory_order_relaxed); }

   Engine& engine;
   const int id;
   Position pos;
   Evaluator evaluator;
   std::vector<Frame> frames;
   std::vector<RootMove> root_moves;
   std::atomic<uint64_t> nodes{ 0 };
   int completed_depth = 0;

private:
   void order_root_moves();
   void search_root_lines(int depth);
   int aspiration_search(int depth);
   int search_root(int alpha, int beta, int depth);
   template <bool pv_node> int search(int alpha, int beta, int depth, int ply, bool cut_node);
   template <bool pv_node> int quiescence(int alpha, int beta, int ply);

   bool visit_node(int ply);
   void check_limits();
   bool is_draw(int ply) const;
   bool can_start_iteration(int depth) const;
   void report(size_t line);

   void make_move(Move m, int ply);
   void update_pv(int ply, Move m);
   void score_moves(int ply, Move hash_move);
   Move pick_move(int ply, int index);
   int quiet_history(Move m, int ply) const;
   void update_quiet_history(Move m, int ply, int bonus);
   void update_capture_history(Move m, int bonus);
   int16_t& capture_history_of(Move m);

   int root_depth = 0;
   int selective_depth = 0;
   size_t first_line = 0;
   int countdown = 0;
   // When looking for a forced mate nothing may be skipped
   bool exhaustive = false;
   // Number of nodes in the last report, or this value if there was none
   static constexpr uint64_t no_report = ~0ull;
   uint64_t reported_nodes = no_report;
   // For time management
   int stable_iterations = 0;
   int score_drop = 0;

   std::array<std::array<int16_t, 64 * 64>, 2> butterfly_history;
   std::array<std::array<std::array<int16_t, 6>, 64>, 12> capture_history;
   std::array<std::array<PieceToHistory, 64>, 12> continuation_history;
   // Used where there is no previous move
   PieceToHistory no_continuation;
};

void Engine::Worker::clear() {
   for (auto& side: butterfly_history) side.fill(0);
   for (auto& piece: capture_history) for (auto& sq: piece) sq.fill(0);
   for (auto& piece: continuation_history) for (auto& table: piece) for (auto& sq: table) sq.fill(0);
   for (auto& sq: no_continuation) sq.fill(0);
   evaluator.clear();
}

void Engine::Worker::prepare(const Position& position, const std::vector<Move>& moves) {
   pos = position;
   nodes = 0;
   completed_depth = 0;
   countdown = 0;
   reported_nodes = no_report;
   stable_iterations = 0;
   score_drop = 0;
   exhaustive = engine.limits_.mate > 0;
   for (auto& frame: frames) {
      frame.killers = {};
      frame.excluded = Move{};
      frame.continuation = &no_continuation;
   }
   root_moves.clear();
   for (const Move m: moves) {
      RootMove rm;
      rm.move = m;
      rm.pv.assign(1, m);
      root_moves.push_back(rm);
   }
   order_root_moves();
}

// A first guess of the best move and of its score, which is all that is known if the
// search is stopped before the end of the first iteration
void Engine::Worker::order_root_moves() {
   for (auto& rm: root_moves) {
      const bool loses_material = !pos.see_ge(rm.move, 0);
      pos.make(rm.move);
      MoveList replies;
      generate_legal_moves(pos, replies);
      if (replies.empty()) rm.score = pos.in_check() ? mate_score - 1 : 0;
      else rm.score = -evaluator.evaluate(pos) - 300 * loses_material;
      pos.unmake();
   }
   std::stable_sort(root_moves.begin(), root_moves.end(), [](const RootMove& a, const RootMove& b) { return a.score > b.score; });
}

// Count the node, and tell if the search must be abandoned
bool Engine::Worker::visit_node(int ply) {
   if (stopped()) return true;
   const uint64_t count = nodes.load(std::memory_order_relaxed) + 1;
   const uint64_t limit = engine.limits_.nodes;
   if (is_main()) {
      if (limit && engine.workers_.size() == 1 && count > limit) {
         engine.stop_ = true;
         return true;
      }
      if (--countdown <= 0) {
         countdown = 1024;
         check_limits();
         if (stopped()) return true;
      }
   }
   nodes.store(count, std::memory_order_relaxed);
   selective_depth = std::max(selective_depth, ply);
   return false;
}

void Engine::Worker::check_limits() {
   const uint64_t limit = engine.limits_.nodes;
   if (limit && engine.total_nodes() >= limit) engine.stop_ = true;
   if (engine.pondering_) return;
   if (engine.hard_limit_ms_ && engine.elapsed_ms() >= *engine.hard_limit_ms_) engine.stop_ = true;
}

bool Engine::Worker::is_draw(int ply) const {
   if (pos.is_repetition(ply) || pos.is_insufficient_material()) return true;
   if (pos.fifty_move_counter() < 100) return false;
   if (!pos.in_check()) return true;
   // Checkmate has priority over the fifty move rule
   MoveList moves;
   generate_legal_moves(pos, moves);
   return !moves.empty();
}

void Engine::Worker::make_move(Move m, int ply) {
   frames[ply].continuation = &continuation_history[pos.piece_on(m.from())][m.to()];
   pos.make(m);
   engine.table_.prefetch(pos.key());
}

void Engine::Worker::update_pv(int ply, Move m) {
   Frame& frame = frames[ply];
   const Frame& next = frames[ply + 1];
   frame.pv[0] = m;
   std::copy_n(next.pv.begin(), next.pv_length, frame.pv.begin() + 1);
   frame.pv_length = next.pv_length + 1;
}

int16_t& Engine::Worker::capture_history_of(Move m) {
   const PieceType captured = m.type() == En_passant ? Pawn : type_of(pos.piece_on(m.to()));
   // Promotions without capture are counted as captures of a king, which can't happen
   return capture_history[pos.piece_on(m.from())][m.to()][captured == NoType ? King : captured];
}

int Engine::Worker::quiet_history(Move m, int ply) const {
   const PieceBBIndex piece = pos.piece_on(m.from());
   int res = butterfly_history[pos.side_to_move()][m.raw() & 4095];
   for (int back: { 1, 2 }) {
      if (ply >= back) res += (*frames[ply - back].continuation)[piece][m.to()];
   }
   return res;
}

void Engine::Worker::update_quiet_history(Move m, int ply, int bonus) {
   const PieceBBIndex piece = pos.piece_on(m.from());
   update_history(butterfly_history[pos.side_to_move()][m.raw() & 4095], bonus);
   for (int back: { 1, 2 }) {
      if (ply >= back && frames[ply - back].continuation != &no_continuation) {
         update_history((*frames[ply - back].continuation)[piece][m.to()], bonus);
      }
   }
}

void Engine::Worker::update_capture_history(Move m, int bonus) {
   update_history(capture_history_of(m), bonus);
}

void Engine::Worker::score_moves(int ply, Move hash_move) {
   Frame& frame = frames[ply];
   for (int i = 0; i < frame.moves.size(); ++i) {
      const Move m = frame.moves[i];
      int& score = frame.scores[i];
      if (m == hash_move) {
         score = score_hash_move;
      }
      else if (m.type() == Promotion && m.promotion() != Queen) {
         score = score_bad_promotion;
      }
      else if (pos.is_capture(m) || m.type() == Promotion) {
         // Most valuable victim first, history decides between similar captures
         const PieceType captured = m.type() == En_passant ? Pawn : type_of(pos.piece_on(m.to()));
         score = 16 * (capture_value[captured] + (m.type() == Promotion ? capture_value[Queen] : 0))
               + capture_history_of(m) / 8;
         score += pos.see_ge(m, 0) ? score_good_capture : score_bad_capture;
      }
      else if (m == frame.killers[0]) score = score_killer + 1;
      else if (m == frame.killers[1]) score = score_killer;
      else score = quiet_history(m, ply);
   }
}

// Selection sort done lazily: after a cutoff the other moves don't need to be sorted
Move Engine::Worker::pick_move(int ply, int index) {
   Frame& frame = frames[ply];
   int best = index;
   for (int i = index + 1; i < frame.moves.size(); ++i) {
      if (frame.scores[i] > frame.scores[best]) best = i;
   }
   std::swap(frame.moves[index], frame.moves[best]);
   std::swap(frame.scores[index], frame.scores[best]);
   return frame.moves[index];
}

/*
  Search only captures (or all the evasions when in check) until the position is
  quiet enough for the static evaluation to make sense.
*/
template <bool pv_node>
int Engine::Worker::quiescence(int alpha, int beta, int ply) {
   Frame& frame = frames[ply];
   frame.pv_length = 0;
   if (visit_node(ply)) return 0;
   if (is_draw(ply)) return 0;
   const bool in_check = pos.in_check();
   if (ply >= max_ply - 1) return in_check ? 0 : evaluator.evaluate(pos);
   // Too expensive for every position, but the move that is played must not give
   // stalemate only because the search ended one move too early
   if (ply == 1 && !in_check) {
      frame.moves.clear();
      generate_legal_moves<AllMoves>(pos, frame.moves);
      if (frame.moves.empty()) return 0;
   }

   TTData entry;
   const bool found = engine.table_.probe(pos.key(), ply, entry);
   if (!pv_node && found
      && entry.bound & (entry.score >= beta ? LowerBound : UpperBound)
   ) {
      return entry.score;
   }

   const int original_alpha = alpha;
   int best = -mate_score + ply;
   int static_eval = 0;
   if (!in_check) {
      static_eval = found ? entry.eval : evaluator.evaluate(pos);
      best = static_eval;
      // The score of a previous search is a better guess, if it goes in the right direction
      if (found && entry.bound & (entry.score > best ? LowerBound : UpperBound)) best = entry.score;
      if (best >= beta) {
         if (!found) engine.table_.store(pos.key(), ply, { Move{}, best, static_eval, 0, LowerBound });
         return best;
      }
      alpha = std::max(alpha, best);
   }

   frame.moves.clear();
   if (in_check) generate_legal_moves<AllMoves>(pos, frame.moves);
   else generate_legal_moves<Captures>(pos, frame.moves);
   score_moves(ply, found ? entry.move : Move{});

   const int stand_pat = best;
   Move best_move{};
   for (int i = 0; i < frame.moves.size(); ++i) {
      const Move m = pick_move(ply, i);
      if (!in_check) {
         // Captures that lose material
         if (frame.scores[i] < 0) break;
         // Captures that can't bring the score near alpha
         const PieceType captured = m.type() == En_passant ? Pawn : type_of(pos.piece_on(m.to()));
         const int gain = stand_pat + 200 + capture_value[captured];
         if (gain <= alpha && m.type() != Promotion && !is_mate_score(alpha)) {
            best = std::max(best, gain);
            continue;
         }
      }
      else if (!is_mate_score(best) && !pos.is_capture(m)) {
         // One way to escape is enough to know that this isn't checkmate
         break;
      }

      make_move(m, ply);
      const int score = -quiescence<pv_node>(-beta, -alpha, ply + 1);
      pos.unmake();
      if (stopped()) return 0;

      if (score > best) {
         best = score;
         if (score > alpha) {
            alpha = score;
            best_move = m;
            if (pv_node) update_pv(ply, m);
            if (score >= beta) break;
         }
      }
   }

   const Bound bound = best >= beta ? LowerBound : pv_node && best > original_alpha ? ExactBound : UpperBound;
   engine.table_.store(pos.key(), ply, { best_move, best, static_eval, 0, bound });
   return best;
}

template <bool pv_node>
int Engine::Worker::search(int alpha, int beta, int depth, int ply, bool cut_node) {
   if (depth <= 0) return quiescence<pv_node>(alpha, beta, ply);

   Frame& frame = frames[ply];
   frame.pv_length = 0;
   if (visit_node(ply)) return 0;
   if (is_draw(ply)) return 0;
   const bool in_check = pos.in_check();
   if (ply >= max_ply - 1) return in_check ? 0 : evaluator.evaluate(pos);

   // Even an immediate mate can't improve what was already found elsewhere
   alpha = std::max(alpha, -mate_score + ply);
   beta = std::min(beta, mate_score - ply - 1);
   if (alpha >= beta) return alpha;

   const PieceColor us = pos.side_to_move();
   const Move excluded = frame.excluded;
   const int original_alpha = alpha;

   TTData entry;
   const bool found = !excluded && engine.table_.probe(pos.key(), ply, entry);
   if (!pv_node && found && entry.depth >= depth
      && entry.bound & (entry.score >= beta ? LowerBound : UpperBound)
      // The key doesn't know that the fifty move rule is close
      && pos.fifty_move_counter() < 90
   ) {
      return entry.score;
   }
   const Move hash_move = found ? entry.move : Move{};

   int eval = 0;
   bool improving = false;
   if (in_check) {
      frame.static_eval = -infinite_score;
   }
   else {
      if (!excluded) frame.static_eval = found ? entry.eval : evaluator.evaluate(pos);
      eval = frame.static_eval;
      if (found && entry.bound & (entry.score > eval ? LowerBound : UpperBound)) eval = entry.score;
      improving = ply >= 2 && frame.static_eval > frames[ply - 2].static_eval;
   }

   if (!pv_node && !in_check && !excluded && !exhaustive) {
      // So far above beta that the opponent has no hope to come back
      if (depth <= 7 && eval - 75 * (depth - improving) >= beta && !is_mate_score(eval) && !is_mate_score(beta)) {
         return eval;
      }

      // So far below alpha that only captures can help
      if (depth <= 3 && eval + 250 * depth <= alpha) {
         const int score = quiescence<false>(alpha, alpha + 1, ply);
         if (score <= alpha || stopped()) return score;
      }

      // Null move: if passing the turn is still good enough, a real move will be better
      if (depth >= 3 && eval >= beta && frame.static_eval >= beta - 20 * depth
         && ply >= 1 && pos.last_move() && pos.has_non_pawn_material(us) && !is_mate_score(beta)
      ) {
         const int null_depth = depth - 3 - depth / 4 - std::min((eval - beta) / 200, 3);
         frame.continuation = &no_continuation;
         pos.make_null();
         engine.table_.prefetch(pos.key());
         int score = -search<false>(-beta, -beta + 1, null_depth, ply + 1, !cut_node);
         pos.unmake_null();
         if (stopped()) return 0;
         if (score >= beta) {
            if (is_mate_score(score)) score = beta;
            // With few pieces, passing may be good only because of zugzwang
            if (pos.phase() > 6 || depth < 6) return score;
            const int saved_eval = frame.static_eval;
            frame.excluded = impossible_move;
            const int verified = search<false>(beta - 1, beta, null_depth, ply, false);
            frame.excluded = Move{};
            frame.static_eval = saved_eval;
            if (stopped()) return 0;
            if (verified >= beta) return score;
         }
      }
   }

   // Without a hash move the ordering is poor: it's faster to search less deeply
   // now, and to come back with a good move in the next iteration
   if (depth >= 4 && !hash_move && !excluded && !exhaustive) --depth;

   frame.moves.clear();
   generate_legal_moves(pos, frame.moves);
   if (frame.moves.empty()) return excluded ? alpha : in_check ? -mate_score + ply : 0;

   // Is the hash move much better than all the others? Then it deserves to be
   // searched more deeply.
   int singular_extension = 0;
   if (depth >= 8 && hash_move && !excluded && !exhaustive && ply < 2 * root_depth
      && entry.depth >= depth - 3 && entry.bound & LowerBound && !is_mate_score(entry.score)
      && frame.moves.contains(hash_move)
   ) {
      const int singular_beta = entry.score - 2 * depth;
      frame.excluded = hash_move;
      const int score = search<false>(singular_beta - 1, singular_beta, (depth - 1) / 2, ply, cut_node);
      frame.excluded = Move{};
      if (stopped()) return 0;
      if (score < singular_beta) singular_extension = 1;
      // Several moves are good enough: the node will most likely fail high anyway
      else if (singular_beta >= beta) return singular_beta;
      // The inner search used the same frame
      frame.moves.clear();
      generate_legal_moves(pos, frame.moves);
   }

   frames[ply + 1].killers = {};
   score_moves(ply, hash_move);

   const CheckInfo check_info = pos.check_info();
   int best = -infinite_score;
   Move best_move{};
   int count = 0;
   bool skip_quiets = false;
   std::array<Move, 64> tried_quiets;
   int quiet_count = 0;
   std::array<Move, 32> tried_captures;
   int capture_count = 0;

   for (int i = 0; i < frame.moves.size(); ++i) {
      const Move m = pick_move(ply, i);
      if (m == excluded) continue;
      const bool quiet = !pos.is_capture(m) && m.type() != Promotion;
      const bool gives_check = pos.gives_check(m, check_info);
      if (quiet && skip_quiets && !gives_check) continue;
      ++count;
      const int history = quiet ? quiet_history(m, ply) : 0;

      // Skip the moves that are unlikely to matter, as long as there is
      // something better than being checkmated
      if (!exhaustive && ply > 0 && best > -mate_in_max_ply && pos.has_non_pawn_material(us)) {
         if (quiet && !in_check && !gives_check) {
            if (depth <= 6 && count > (4 + depth * depth) / (2 - improving)) {
               skip_quiets = true;
               continue;
            }
            const int reduced = std::max(0, depth - reduction(depth, count));
            if (reduced <= 6 && frame.static_eval + 120 + 90 * reduced <= alpha && !is_mate_score(alpha)) {
               skip_quiets = true;
               continue;
            }
            if (depth <= 3 && history < -4000 * depth) continue;
         }
         if (depth <= 7 && frame.scores[i] < score_good_capture
            && !pos.see_ge(m, quiet ? -60 * depth : -100 * depth)
         ) {
            continue;
         }
      }

      if (quiet && quiet_count < int(tried_quiets.size())) tried_quiets[quiet_count++] = m;
      if (!quiet && capture_count < int(tried_captures.size())) tried_captures[capture_count++] = m;

      int extension = 0;
      if (m == hash_move && singular_extension) extension = singular_extension;
      else if (gives_check && ply < 2 * root_depth && pos.see_ge(m, 0)) extension = 1;
      const int new_depth = depth - 1 + extension;
      const bool good_capture = !quiet && frame.scores[i] >= score_good_capture;
      const bool killer = m == frame.killers[0] || m == frame.killers[1];

      make_move(m, ply);
      int score = 0;
      if (count == 1) {
         score = -search<pv_node>(-beta, -alpha, new_depth, ply + 1, pv_node ? false : !cut_node);
      }
      else {
         // Late moves are first searched less deeply, and with a null window:
         // only those that look better than expected are searched again
         int reduced_depth = new_depth;
         if (depth >= 3 && count > 1 + pv_node && !good_capture && !exhaustive) {
            int r = reduction(depth, count);
            r += cut_node;
            r += !improving;
            r -= pv_node;
            r -= killer;
            r -= gives_check || in_check;
            r -= history / 8000;
            reduced_depth = std::clamp(new_depth - r, 1, new_depth);
         }
         score = -search<false>(-alpha - 1, -alpha, reduced_depth, ply + 1, true);
         if (score > alpha && reduced_depth < new_depth) {
            score = -search<false>(-alpha - 1, -alpha, new_depth, ply + 1, !cut_node);
         }
         if (pv_node && score > alpha && score < beta) {
            score = -search<true>(-beta, -alpha, new_depth, ply + 1, false);
         }
      }
      pos.unmake();
      if (stopped()) return 0;

      if (score > best) {
         best = score;
         if (score > alpha) {
            best_move = m;
            alpha = score;
            if (pv_node) update_pv(ply, m);
            if (score >= beta) break;
         }
      }
   }

   // All the other moves were pruned
   if (count == 0) return alpha;

   if (best >= beta) {
      const int bonus = history_bonus(depth);
      const bool quiet = !pos.is_capture(best_move) && best_move.type() != Promotion;
      if (quiet) {
         if (frame.killers[0] != best_move) {
            frame.killers[1] = frame.killers[0];
            frame.killers[0] = best_move;
         }
         update_quiet_history(best_move, ply, bonus);
         for (int i = 0; i < quiet_count; ++i) {
            if (tried_quiets[i] != best_move) update_quiet_history(tried_quiets[i], ply, -bonus);
         }
      }
      else {
         update_capture_history(best_move, bonus);
      }
      for (int i = 0; i < capture_count; ++i) {
         if (tried_captures[i] != best_move) update_capture_history(tried_captures[i], -bonus);
      }
   }

   if (!excluded) {
      const Bound bound = best >= beta ? LowerBound : pv_node && best > original_alpha ? ExactBound : UpperBound;
      engine.table_.store(pos.key(), ply, { best_move, best, in_check ? 0 : frame.static_eval, depth, bound });
   }
   return best;
}

int Engine::Worker::search_root(int alpha, int beta, int depth) {
   if (visit_node(0)) return 0;
   Frame& frame = frames[0];
   frame.static_eval = pos.in_check() ? -infinite_score : evaluator.evaluate(pos);
   const int original_alpha = alpha;
   int best = -infinite_score;
   Move best_move{};

   for (size_t i = first_line; i < root_moves.size(); ++i) {
      RootMove& rm = root_moves[i];
      const Move m = rm.move;
      const int count = int(i - first_line) + 1;
      const bool quiet = !pos.is_capture(m) && m.type() != Promotion;
      const bool gives_check = pos.gives_check(m);
      const int new_depth = depth - 1;
      selective_depth = 0;

      make_move(m, 0);
      int score = 0;
      if (count > 1) {
         int reduced_depth = new_depth;
         if (depth >= 3 && count > 3 && quiet && !gives_check && !exhaustive) {
            reduced_depth = std::clamp(new_depth - reduction(depth, count) + 1, 1, new_depth);
         }
         score = -search<false>(-alpha - 1, -alpha, reduced_depth, 1, true);
         if (score > alpha && reduced_depth < new_depth) {
            score = -search<false>(-alpha - 1, -alpha, new_depth, 1, true);
         }
      }
      if (count == 1 || (score > alpha && score < beta)) {
         score = -search<true>(-beta, -alpha, new_depth, 1, false);
      }
      pos.unmake();
      // The score of an unfinished search is meaningless
      if (stopped()) return 0;

      if (count == 1 || score > alpha) {
         rm.score = score;
         rm.bound = score <= alpha ? UpperBound : score >= beta ? LowerBound : ExactBound;
         rm.selective_depth = selective_depth;
         rm.pv.assign(1, m);
         rm.pv.insert(rm.pv.end(), frames[1].pv.begin(), frames[1].pv.begin() + frames[1].pv_length);
      }
      else {
         // Only known to be worse than another one, whose place must not be taken
         rm.score = -infinite_score;
      }
      if (score > best) {
         best = score;
         best_move = m;
         alpha = std::max(alpha, score);
         if (score >= beta) break;
      }
   }

   if (first_line == 0) {
      const Bound bound = best >= beta ? LowerBound : best > original_alpha ? ExactBound : UpperBound;
      const int eval = pos.in_check() ? 0 : frame.static_eval;
      engine.table_.store(pos.key(), 0, { best_move, best, eval, depth, bound });
   }
   return best;
}

static void sort_root_moves(std::vector<RootMove>& moves, size_t first) {
   // Stable, to keep the order of the previous iterations between equals
   std::stable_sort(moves.begin() + first, moves.end(), [](const RootMove& a, const RootMove& b) {
      return a.score != b.score ? a.score > b.score : a.previous_score > b.previous_score;
   });
}

// The score doesn't change much between two iterations: search in a small window
// around the previous one, and open it on the side where the real score is
int Engine::Worker::aspiration_search(int depth) {
   const int previous = root_moves[first_line].previous_score;
   int window = 25;
   int alpha = -infinite_score;
   int beta = infinite_score;
   if (depth >= 5 && !is_mate_score(previous)) {
      alpha = previous - window;
      beta = previous + window;
   }
   while (true) {
      const int score = search_root(alpha, beta, depth);
      sort_root_moves(root_moves, first_line);
      if (stopped()) return score;
      if (score > alpha && score < beta) return score;
      if (alpha == -infinite_score && beta == infinite_score) return score;

      if (is_main() && engine.elapsed_ms() > 3000) report(first_line);
      window *= 2;
      if (score <= alpha) {
         beta = (alpha + beta) / 2;
         alpha = window > 1000 || is_mate_score(score) ? -infinite_score : score - window;
      }
      else {
         beta = window > 1000 || is_mate_score(score) ? infinite_score : score + window;
      }
   }
}

void Engine::Worker::search_root_lines(int depth) {
   const size_t lines = std::min<size_t>(engine.multipv_, root_moves.size());
   for (auto& rm: root_moves) {
      rm.previous_score = rm.score;
      rm.score = -infinite_score;
   }
   for (first_line = 0; first_line < lines && !stopped(); ++first_line) aspiration_search(depth);
   first_line = 0;
   if (stopped()) return;
   // The next line is sometimes better than the previous one
   std::stable_sort(root_moves.begin(), root_moves.begin() + lines, [](const RootMove& a, const RootMove& b) { return a.score > b.score; });
   if (is_main()) for (size_t i = 0; i < lines; ++i) report(i);
}

void Engine::Worker::iterative_deepening() {
   const SearchLimits& limits = engine.limits_;
   int last_depth = limits.depth ? std::min(limits.depth, max_depth) : max_depth;
   // A mate in n moves is n moves and n - 1 answers deep
   if (limits.mate) last_depth = std::min(last_depth, 2 * limits.mate - 1);

   // The threads searching the same depth would mostly do the same thing
   for (int depth = 1 + (id & 1); depth <= last_depth; ++depth) {
      root_depth = depth;
      const Move previous_best = root_moves[0].move;
      const int previous_score = root_moves[0].score;
      search_root_lines(depth);
      if (stopped()) break;
      completed_depth = depth;

      stable_iterations = root_moves[0].move == previous_best ? stable_iterations + 1 : 0;
      score_drop = depth > 1 ? previous_score - root_moves[0].score : 0;
      if (is_main() && !can_start_iteration(depth + 1)) {
         break;
      }
   }
}

bool Engine::Worker::can_start_iteration(int depth) const {
   const int score = root_moves[0].score;
   if (engine.limits_.mate && score >= mate_in_max_ply && mate_distance(score) <= engine.limits_.mate) return false;
   if (!engine.soft_limit_ms_) return true;

   double scale = 1.0;
   // No choice, or a mate that a deeper search can't change
   if (root_moves.size() == 1 && depth > 6) scale = 0.0;
   else if (is_mate_score(score) && depth > 2 * std::abs(mate_distance(score)) + 1) scale = 0.0;
   else {
      // Think more when the best move keeps changing or when things go wrong
      scale = std::max(0.6, 1.5 - 0.15 * stable_iterations);
      scale *= std::clamp(1.0 + score_drop / 100.0, 0.8, 1.6);
   }
   if (engine.elapsed_ms() < *engine.soft_limit_ms_ * scale) return true;
   if (!engine.pondering_) return false;
   // It isn't our turn yet: go on, but answer as soon as the opponent plays
   engine.hard_limit_ms_ = 0;
   return true;
}

void Engine::Worker::report(size_t line) {
   if (!engine.on_info_) return;
   const RootMove& rm = root_moves[line];
   // If the iteration was interrupted before this move, the previous one still holds
   const bool is_new = rm.score != -infinite_score;
   const int score = is_new ? rm.score : rm.previous_score;
   if (score == -infinite_score) return;
   SearchInfo info;
   info.depth = is_new ? root_depth : std::max(1, completed_depth);
   info.selective_depth = std::max(info.depth, rm.selective_depth);
   info.multipv = int(line) + 1;
   info.score = score;
   info.bound = is_new ? rm.bound : ExactBound;
   info.nodes = reported_nodes = engine.total_nodes();
   info.time_ms = engine.elapsed_ms();
   info.nodes_per_second = info.nodes * 1000 / std::max<int64_t>(1, info.time_ms);
   info.hashfull = engine.table_.hashfull();
   info.pv = rm.pv;
   engine.on_info_(info);
}

// The protocol wants the final numbers just before the best move. An interrupted
// iteration can also have found a better move, that nobody has heard of yet.
void Engine::Worker::report_end() {
   if (engine.total_nodes() == reported_nodes) return;
   const size_t lines = std::min<size_t>(engine.multipv_, root_moves.size());
   for (size_t i = 0; i < lines; ++i) report(i);
}

Engine::Engine(size_t hash_megabytes) : table_{ hash_megabytes } {
   set_threads(1);
}

Engine::~Engine() {
   stop();
   wait();
}

size_t Engine::set_hash_size(size_t megabytes) {
   wait();
   return table_.resize(megabytes);
}

int Engine::set_threads(int threads) {
   wait();
   const size_t count = std::max(1, threads);
   while (workers_.size() > count) workers_.pop_back();
   try {
      while (workers_.size() < count) workers_.push_back(std::make_unique<Worker>(*this, int(workers_.size())));
   }
   catch (const std::bad_alloc&) {
      if (workers_.empty()) throw;
      // Give half of them back: running threads need memory too
      for (size_t kept = (workers_.size() + 1) / 2; workers_.size() > kept; ) workers_.pop_back();
   }
   return int(workers_.size());
}

void Engine::set_multipv(int lines) {
   wait();
   multipv_ = std::max(1, lines);
}

void Engine::set_move_overhead(milliseconds overhead) {
   wait();
   move_overhead_ = std::max(overhead, milliseconds{ 0 });
}

void Engine::clear() {
   wait();
   table_.clear();
   for (auto& worker: workers_) worker->clear();
}

int64_t Engine::elapsed_ms() const {
   return std::chrono::duration_cast<milliseconds>(clock::now() - start_time_).count();
}

uint64_t Engine::total_nodes() const {
   uint64_t res = 0;
   for (const auto& worker: workers_) res += worker->nodes.load(std::memory_order_relaxed);
   return res;
}

void Engine::set_time_limits(PieceColor us) {
   soft_limit_ms_.reset();
   hard_limit_ms_.reset();
   if (limits_.infinite) return;
   if (limits_.movetime) {
      hard_limit_ms_ = std::max<int64_t>(1, limits_.movetime->count());
      return;
   }
   if (!limits_.time[White] && !limits_.time[Black]) return;

   // If only the clock of the opponent is known, suppose that ours is the same
   const auto clock = limits_.time[us] ? limits_.time[us] : limits_.time[~us];
   constexpr int64_t day = 24 * 3600 * 1000;
   const int64_t time = std::clamp<int64_t>(std::min<int64_t>(clock->count(), day) - move_overhead_.count(), 1, day);
   const int64_t increment = std::clamp<int64_t>(limits_.increment[us].count(), 0, day);
   const int moves = limits_.moves_to_go > 0 ? std::min(limits_.moves_to_go, 40) : 28;

   // The increment comes after the move, it can't be spent if the clock is empty
   const int64_t maximum = std::max<int64_t>(1, moves == 1 ? time * 9 / 10 : time * 6 / 10);
   const int64_t optimum = std::min(time / moves + increment * 3 / 4, maximum);
   soft_limit_ms_ = std::max<int64_t>(1, optimum * 7 / 10);
   hard_limit_ms_ = std::clamp<int64_t>(optimum * 4, 1, maximum);
}

void Engine::prepare(const Position& pos, const SearchLimits& limits, InfoHandler on_info) {
   stop();
   wait();
   start_time_ = clock::now();
   limits_ = limits;
   on_info_ = std::move(on_info);
   stop_ = false;
   stop_requested_ = false;
   pondering_ = limits.ponder;
   set_time_limits(pos.side_to_move());
   // Old entries come from searches that skipped moves: they could hide the mate
   if (limits_.mate) table_.clear();
   table_.new_search();

   MoveList legal;
   generate_legal_moves(pos, legal);
   std::vector<Move> moves;
   for (const Move m: legal) {
      const auto& wanted = limits_.search_moves;
      if (wanted.empty() || std::find(wanted.begin(), wanted.end(), m) != wanted.end()) moves.push_back(m);
   }
   for (auto& worker: workers_) worker->prepare(pos, moves);
   searching_ = true;
}

SearchResult Engine::run() {
   Worker& main = *workers_[0];
   SearchResult result;
   std::vector<std::thread> helpers;
   const bool game_over = main.root_moves.empty();

   if (game_over) {
      result.score = main.pos.in_check() ? -mate_score : 0;
      if (on_info_) {
         SearchInfo info;
         info.score = result.score;
         on_info_(info);
      }
   }
   else {
      for (size_t i = 1; i < workers_.size(); ++i) {
         try {
            helpers.emplace_back([worker = workers_[i].get()] { worker->iterative_deepening(); });
         }
         catch (const std::exception&) {
            // No memory, or the system refuses to create more threads: do without them
            break;
         }
      }
      main.iterative_deepening();
   }

   {
      // The answer has to wait in infinite or ponder mode, even if the search ended
      // by itself or if there was nothing to search
      std::unique_lock<std::mutex> lock{ mutex_ };
      wake_up_.wait(lock, [&] { return stop_requested_ || !(limits_.infinite || pondering_); });
   }
   stop_ = true;
   for (auto& helper: helpers) helper.join();

   if (!game_over) {
      main.report_end();
      const auto& best = main.root_moves[0];
      result.best = best.move;
      result.score = best.score != -infinite_score ? best.score : best.previous_score;
      result.depth = main.completed_depth;
      result.nodes = total_nodes();
      if (best.pv.size() > 1) {
         result.ponder = best.pv[1];
      }
      else {
         // The line can be cut short by the transposition table, which then knows the answer
         Position& pos = main.pos;
         pos.make(best.move);
         TTData entry;
         MoveList replies;
         generate_legal_moves(pos, replies);
         if (table_.probe(pos.key(), 0, entry) && replies.contains(entry.move)) result.ponder = entry.move;
         pos.unmake();
      }
   }
   on_info_ = {};
   searching_ = false;
   return result;
}

SearchResult Engine::search(const Position& pos, const SearchLimits& limits, InfoHandler on_info) {
   prepare(pos, limits, std::move(on_info));
   return run();
}

void Engine::start(const Position& pos, const SearchLimits& limits, InfoHandler on_info, DoneHandler on_done) {
   prepare(pos, limits, std::move(on_info));
   try {
      thread_ = std::thread([this, on_done = std::move(on_done)] {
         const SearchResult result = run();
         if (on_done) on_done(result);
      });
   }
   catch (...) {
      on_info_ = {};
      searching_ = false;
      throw;
   }
}

void Engine::stop() {
   {
      std::lock_guard<std::mutex> lock{ mutex_ };
      stop_ = true;
      stop_requested_ = true;
   }
   wake_up_.notify_all();
}

void Engine::ponderhit() {
   {
      std::lock_guard<std::mutex> lock{ mutex_ };
      pondering_ = false;
   }
   wake_up_.notify_all();
}

void Engine::wait() {
   if (thread_.joinable()) thread_.join();
}

} // namespace Chess
