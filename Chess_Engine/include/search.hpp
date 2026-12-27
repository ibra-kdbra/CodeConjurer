/*
This was made by ibra-kdbra 
https://github.com/ibra-kdbra
I'm trying to build this with all programming languages I konw.
*/

#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>
#include <vector>

#include "position.hpp"
#include "transposition.hpp"
#include "utils.hpp"

namespace Chess
{

inline constexpr int max_ply   = 200;
inline constexpr int max_depth = 128;

// Scores are in centipawns from the point of view of the side to move, except
// for forced mates: `mate_score - n` is a mate in n plies.
inline constexpr int mate_score      = 32000;
inline constexpr int infinite_score  = mate_score + 1;
inline constexpr int mate_in_max_ply = mate_score - max_ply;

inline constexpr bool is_mate_score(int score) { return score >= mate_in_max_ply || score <= -mate_in_max_ply; }
//! Number of moves before the mate, negative if the side to move is the one losing.
inline constexpr int mate_distance(int score) {
   return score > 0 ? (mate_score - score + 1) / 2 : -(mate_score + score) / 2;
}

/*
  When to stop, all the conditions that are given apply. Without any of them the
  search goes on until `Engine::stop()` or `max_depth`.
*/
struct SearchLimits {
   using ms = std::chrono::milliseconds;

   int depth = 0;
   uint64_t nodes = 0;
   // Look for a checkmate in this number of moves, and don't miss it
   int mate = 0;
   // Fixed time for the move
   std::optional<ms> movetime;
   // Clocks and increments of white and black
   std::optional<ms> time[2];
   ms increment[2] = { ms{ 0 }, ms{ 0 } };
   // Moves before the next time control, 0 for the whole game
   int moves_to_go = 0;
   // Never finish before `Engine::stop()`, even when the game is already over
   bool infinite = false;
   // Think during the opponent's turn: the limits on time are ignored until
   // `Engine::ponderhit()`, but the time already spent counts then
   bool ponder = false;
   // If not empty, look only at these moves
   std::vector<Move> search_moves;
};

struct SearchInfo {
   int depth = 0;
   int selective_depth = 0;
   // Rank of the line, from 1
   int multipv = 1;
   int score = 0;
   Bound bound = ExactBound;
   uint64_t nodes = 0;
   uint64_t nodes_per_second = 0;
   int64_t time_ms = 0;
   // Per thousand
   int hashfull = 0;
   std::vector<Move> pv;
};

struct SearchResult {
   // Empty only if there is no legal move
   Move best{};
   // The expected answer, may be empty
   Move ponder{};
   int score = 0;
   int depth = 0;
   uint64_t nodes = 0;
};

/*
  The search: iterative deepening principal variation search.

  With a single thread, the same searches after `clear()` always visit the same
  nodes, provided that they are limited by depth or nodes and not by time.
*/
class Engine {
public:
   // Both are called from the search thread
   using InfoHandler = std::function<void(const SearchInfo&)>;
   using DoneHandler = std::function<void(const SearchResult&)>;

   explicit Engine(size_t hash_megabytes = 16);
   //! Stops the search if there is one.
   ~Engine();
   Engine(const Engine&) = delete;
   Engine& operator=(const Engine&) = delete;

   // Settings, they wait for the end of the current search.
   //! @return the size obtained, see `TranspositionTable::resize()`.
   size_t set_hash_size(size_t megabytes);
   //! @return the number obtained, lower if there isn't enough memory.
   int set_threads(int threads);
   //! Number of best lines to look for.
   void set_multipv(int lines);
   //! Time lost between the engine and the clock at each move.
   void set_move_overhead(std::chrono::milliseconds overhead);
   //! Forget everything about the previous searches, to start a new game.
   void clear();

   //! Search and wait for the result.
   SearchResult search(const Position& pos, const SearchLimits& limits, InfoHandler on_info = {});
   /*!
      Search in another thread. If a search is already running, it is stopped first.
      @throw std::exception if the thread can't be created, the functions are then never called.
   */
   void start(const Position& pos, const SearchLimits& limits, InfoHandler on_info, DoneHandler on_done);

   //! Ask the search to finish as soon as possible, its result is still given.
   void stop();
   //! The opponent played the expected move: the search becomes a normal one.
   void ponderhit();
   //! Wait for the end of the search.
   void wait();
   bool is_searching() const { return searching_.load(); }

private:
   using clock = std::chrono::steady_clock;
   struct Worker;
   friend struct Worker;

   void prepare(const Position& pos, const SearchLimits& limits, InfoHandler on_info);
   SearchResult run();
   void set_time_limits(PieceColor us);
   int64_t elapsed_ms() const;
   uint64_t total_nodes() const;

   TranspositionTable table_;
   std::vector<std::unique_ptr<Worker>> workers_;
   int multipv_ = 1;
   std::chrono::milliseconds move_overhead_{ 30 };

   SearchLimits limits_;
   InfoHandler on_info_;
   clock::time_point start_time_;
   // Don't start a new iteration after the first, abort after the second
   std::optional<int64_t> soft_limit_ms_;
   std::optional<int64_t> hard_limit_ms_;

   std::thread thread_;
   std::mutex mutex_;
   std::condition_variable wake_up_;
   // The threads must stop, because of `stop()` or because a limit was reached
   std::atomic<bool> stop_{ false };
   // `stop()` was called
   std::atomic<bool> stop_requested_{ false };
   std::atomic<bool> pondering_{ false };
   std::atomic<bool> searching_{ false };
};

} // namespace Chess
