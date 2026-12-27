#include <chrono>
#include <filesystem>
#include <fstream>
#include <future>
#include <optional>
#include <random>
#include <thread>

#if __has_include(<unistd.h>)
#include <unistd.h>
#endif

#include <gtest/gtest.h>

#include "search.hpp"
#include "test_utils.hpp"

using namespace test;
using namespace std::chrono_literals;

static SearchLimits depth_limit(int depth) {
   SearchLimits limits;
   limits.depth = depth;
   return limits;
}

// Each move of a line has to be legal in the position reached by the previous ones
static void expect_legal_line(const Position& start, const std::vector<Move>& line) {
   Position pos = start;
   for (const Move m: line) {
      ASSERT_TRUE(legal_moves(pos).contains(m)) << pos.fen() << " " << move_to_string(m);
      pos.make(m);
   }
}

struct MateCase {
   std::string fen;
   int moves;
   std::string best;
};

TEST(Search, FindsMates) {
   const std::vector<MateCase> mates {
      { "r1bqkb1r/pppp1ppp/2n2n2/4p2Q/2B1P3/8/PPPP1PPP/RNB1K1NR w KQkq - 4 4", 1, "h5f7" },
      { "6k1/5ppp/8/8/8/8/8/R3K3 w Q - 0 1", 1, "a1a8" },
      { "2rr3k/pp3pp1/1nnqbN1p/3pN3/2pP4/2P3Q1/PPB4P/R4RK1 w - - 0 1", 2, "g3g6" },
      { "r1bq2rk/pp3pbp/2p1p1pQ/7P/3P4/2PB1N2/PP3PPR/2KR4 w - - 0 1", 2, "h6h7" },
      { "5k2/6pp/p1qN4/1p1p4/3P4/2PKP2Q/PP3r2/3R4 b - - 0 1", 2, "c6c4" },
      // Smothered mate
      { "5r1k/6pp/7N/3Q4/8/8/8/6K1 w - - 0 1", 2, "d5g8" },
      // A problem by Paul Morphy
      { "kbK5/pp6/1P6/8/8/8/8/R7 w - - 0 1", 2, "a1a6" },
      { "r5rk/5p1p/5R2/4B3/8/8/7P/7K w - - 0 1", 3, "f6a6" },
   };
   for (const auto& test: mates) {
      Engine engine{ 4 };
      const int score = mate_score - (2 * test.moves - 1);
      const Position pos{ test.fen };
      const SearchResult result = engine.search(pos, depth_limit(14));
      EXPECT_EQ(result.score, score) << test.fen;
      EXPECT_EQ(mate_distance(result.score), test.moves);
      EXPECT_EQ(move_to_string(result.best), test.best) << test.fen;

      // The same for the other color, with the limit made for that
      SearchLimits limits;
      limits.mate = test.moves;
      const Position mirrored{ mirror_fen(test.fen) };
      EXPECT_EQ(engine.search(mirrored, limits).score, score) << mirrored.fen();

      // It doesn't exist with one move less
      if (test.moves > 1) {
         limits.mate = test.moves - 1;
         EXPECT_LE(engine.search(pos, limits).score, score) << test.fen;
      }

      // The loser sees it coming
      Position lost = pos;
      lost.make(result.best);
      const SearchResult answer = engine.search(lost, depth_limit(12));
      EXPECT_EQ(answer.score, -mate_score + 2 * (test.moves - 1)) << lost.fen();
      EXPECT_EQ(mate_distance(answer.score), -(test.moves - 1));
      EXPECT_EQ(bool(answer.best), test.moves > 1);
   }
}

// Try everything, without any cleverness
static bool can_force_mate(Position& pos, int moves) {
   for (const Move m: legal_moves(pos)) {
      pos.make(m);
      const MoveList answers = legal_moves(pos);
      bool mate = answers.empty() ? pos.in_check() : moves > 1;
      for (int i = 0; mate && i < answers.size(); ++i) {
         pos.make(answers[i]);
         mate = can_force_mate(pos, moves - 1);
         pos.unmake();
      }
      pos.unmake();
      if (mate) return true;
   }
   return false;
}

TEST(Search, MateLimitAgreesWithBruteForce) {
   Engine engine{ 1 };
   int with_mate = 0;
   int without_mate = 0;
   for (const char* fen: { "4k3/8/8/8/8/2r5/4q3/K7 b - - 0 1", "3k4/8/2K5/8/8/7R/P7/7Q w - - 0 1", "k7/2p5/1pP5/1P6/8/3B4/4K2R/8 w - - 0 1" }) {
      random_games(fen, 12, 12, [&](Position& pos, Move) {
         // The naive search doesn't know the rules about draws
         if (pos.fifty_move_counter() > 90 || pos.count_repetitions() || pos.is_insufficient_material()) return;
         const Position start{ pos.fen() };
         SearchLimits limits;
         limits.mate = 2;
         const int score = engine.search(start, limits).score;
         const bool expected = can_force_mate(pos, 2);
         (expected ? with_mate : without_mate)++;
         ASSERT_EQ(score >= mate_score - 3, expected) << pos.fen();
      });
   }
   EXPECT_GT(with_mate, 10);
   EXPECT_GT(without_mate, 10);
}

TEST(Search, FindsTactics) {
   struct { const char* fen; int depth; const char* best; } tests[] = {
      // Win a rook with a fork
      { "r3k3/8/8/1N6/8/8/8/4K3 w - - 0 1", 6, "b5c7" },
      // The saavedra position: promoting to a queen is stalemate after Rc4+
      { "8/2P5/8/8/3r4/8/2K5/k7 w - - 0 1", 10, "c7c8r" },
      // The same with checkmate after the promotion
      { "K7/2k5/8/8/8/8/6p1/8 b - - 0 1", 1, "g2g1r" },
      { "K7/2k5/8/8/8/8/6p1/8 b - - 0 1", 2, "g2g1r" },
      // Perpetual check is the only way not to lose
      { "6k1/6p1/6Q1/8/8/1r6/qr6/7K w - - 0 1", 8, "g6e8" },
   };
   for (const auto& test: tests) {
      Engine engine{ 4 };
      EXPECT_EQ(move_to_string(engine.search(Position{ test.fen }, depth_limit(test.depth)).best), test.best) << test.fen;
      const Position mirrored{ mirror_fen(test.fen) };
      engine.clear();
      std::string best = test.best;
      best[1] = char('1' + '8' - best[1]);
      best[3] = char('1' + '8' - best[3]);
      EXPECT_EQ(move_to_string(engine.search(mirrored, depth_limit(test.depth)).best), best) << mirrored.fen();
   }
}

TEST(Search, KnowsTheDraws) {
   Engine engine{ 4 };
   // Perpetual check
   EXPECT_EQ(engine.search(Position{ "6k1/6p1/6Q1/8/8/1r6/qr6/7K w - - 0 1" }, depth_limit(10)).score, 0);
   // The next move is the last one before the 50 move rule applies
   EXPECT_EQ(engine.search(Position{ "7k/8/8/8/8/8/1R6/K7 w - - 99 100" }, depth_limit(6)).score, 0);
   // Unless it gives checkmate
   EXPECT_EQ(engine.search(Position{ "k7/8/1K6/8/8/8/8/7R w - - 99 100" }, depth_limit(6)).score, mate_score - 1);
   // The last pawn can be taken: what is left can't win
   EXPECT_EQ(engine.search(Position{ "4k3/8/8/8/8/3p4/8/2B1K3 w - - 0 1" }, depth_limit(6)).score, 0);
   // Stalemate
   const SearchResult stalemate = engine.search(Position{ "7k/8/5KQ1/8/8/8/8/8 b - - 0 1" }, depth_limit(6));
   EXPECT_FALSE(stalemate.best);
   EXPECT_EQ(stalemate.score, 0);
}

TEST(Search, StillPlaysWhenTheGameCouldBeDeclaredDrawn) {
   // The rules let the players go on until someone claims the draw
   Engine engine{ 4 };
   EXPECT_TRUE(engine.search(Position{ "7k/8/8/8/8/8/1R6/K7 w - - 120 100" }, depth_limit(4)).best);
   Position pos;
   for (int i = 0; i < 3; ++i) {
      for (const char* m: { "g1f3", "g8f6", "f3g1", "f6g8" }) pos.make(move_from_string(pos, m));
   }
   EXPECT_TRUE(engine.search(pos, depth_limit(4)).best);
}

TEST(Search, AvoidsRepetitionWhenWinning) {
   // White has a queen more, and already saw the position twice
   Position pos{ "6k1/5ppp/8/8/8/8/3Q1PPP/6K1 w - - 0 1" };
   for (const char* m: { "d2d4", "g8f8", "d4d2", "f8g8", "d2d4", "g8f8", "d4d2", "f8g8" }) {
      pos.make(move_from_string(pos, m));
   }
   pos.make(move_from_string(pos, "d2d4"));
   pos.make(move_from_string(pos, "g8f8"));
   // d4d2 would allow a third repetition
   Engine engine{ 4 };
   const SearchResult result = engine.search(pos, depth_limit(8));
   EXPECT_GT(result.score, 500);
   EXPECT_NE(move_to_string(result.best), "d4d2");
}

TEST(Search, WinsBasicEndgames) {
   // Against the best defence that the engine itself can find
   for (const char* fen: { "8/8/8/4k3/8/8/8/3QK3 w - - 0 1", "8/8/8/4k3/8/8/8/R3K3 w - - 0 1" }) {
      Engine engine{ 4 };
      Position pos{ fen };
      int plies = 0;
      while (!legal_moves(pos).empty() && plies < 100) {
         pos.make(engine.search(pos, depth_limit(9)).best);
         ++plies;
      }
      EXPECT_TRUE(legal_moves(pos).empty() && pos.in_check()) << pos.fen();
      EXPECT_LT(plies, 100) << fen;
   }
}

TEST(Search, IsDeterministic) {
   Engine first{ 8 };
   Engine second{ 8 };
   for (const std::string& fen: varied_positions) {
      const Position pos{ fen };
      const SearchResult a = first.search(pos, depth_limit(8));
      const SearchResult b = second.search(pos, depth_limit(8));
      EXPECT_EQ(a.nodes, b.nodes) << fen;
      EXPECT_EQ(a.best, b.best) << fen;
      EXPECT_EQ(a.score, b.score) << fen;
      // Even after other searches, once they are forgotten
      second.search(Position{ kiwipete }, depth_limit(6));
      second.clear();
      first.clear();
   }
}

TEST(Search, RespectsNodeAndDepthLimits) {
   Engine engine{ 4 };
   for (const uint64_t nodes: { 1u, 2u, 100u, 12345u }) {
      SearchLimits limits;
      limits.nodes = nodes;
      const SearchResult result = engine.search(Position{ kiwipete }, limits);
      EXPECT_EQ(result.nodes, nodes);
      EXPECT_TRUE(legal_moves(Position{ kiwipete }).contains(result.best));
   }
   int deepest = 0;
   const SearchResult result = engine.search(Position{}, depth_limit(5), [&](const SearchInfo& info) { deepest = info.depth; });
   EXPECT_EQ(result.depth, 5);
   EXPECT_EQ(deepest, 5);
}

TEST(Search, ReportsLegalLines) {
   Engine engine{ 4 };
   engine.set_multipv(3);
   for (const std::string& fen: varied_positions) {
      const Position pos{ fen };
      std::vector<SearchInfo> last;
      uint64_t previous_nodes = 0;
      engine.search(pos, depth_limit(7), [&](const SearchInfo& info) {
         ASSERT_FALSE(info.pv.empty());
         expect_legal_line(pos, info.pv);
         EXPECT_GE(info.nodes, previous_nodes);
         previous_nodes = info.nodes;
         if (info.multipv == 1) last.clear();
         last.push_back(info);
      });
      ASSERT_EQ(last.size(), std::min<size_t>(3, legal_moves(pos).size())) << fen;
      for (size_t i = 1; i < last.size(); ++i) {
         EXPECT_GE(last[i - 1].score, last[i].score) << fen;
         EXPECT_NE(last[i - 1].pv[0], last[i].pv[0]) << fen;
      }
   }
}

// Interfaces show the last line received, and some tools judge the game with it: it
// must be about the move that is played, even if an iteration was interrupted
TEST(Search, LastReportIsAboutTheAnswer) {
   Engine engine{ 4 };
   for (const int lines: { 1, 2 }) {
      engine.set_multipv(lines);
      for (const std::string& fen: varied_positions) {
         const Position pos{ fen };
         for (uint64_t nodes = 1; nodes < 6000; nodes += 1 + nodes / 5) {
            SearchLimits limits;
            limits.nodes = nodes;
            engine.clear();
            std::optional<SearchInfo> last;
            const SearchResult result = engine.search(pos, limits, [&](const SearchInfo& info) {
               expect_legal_line(pos, info.pv);
               if (info.multipv == 1) last = info;
            });
            ASSERT_TRUE(last) << fen << ", nodes " << nodes;
            ASSERT_EQ(last->pv.at(0), result.best) << fen << ", nodes " << nodes;
            ASSERT_EQ(last->score, result.score) << fen << ", nodes " << nodes;
            ASSERT_EQ(last->nodes, result.nodes) << fen << ", nodes " << nodes;
            ASSERT_GE(last->depth, 1);
         }
      }
   }
   // The first look at the moves is enough to see this one
   SearchLimits limits;
   limits.nodes = 1;
   EXPECT_EQ(engine.search(Position{ "6k1/5ppp/8/8/8/8/8/R3K3 w Q - 0 1" }, limits).score, mate_score - 1);
}

TEST(Search, OnlyLooksAtTheRequestedMoves) {
   Engine engine{ 4 };
   const Position pos;
   SearchLimits limits = depth_limit(6);
   limits.search_moves = { move_from_string(pos, "a2a3"), move_from_string(pos, "h2h3") };
   const Move best = engine.search(pos, limits).best;
   EXPECT_TRUE(best == limits.search_moves[0] || best == limits.search_moves[1]);
}

TEST(Search, TableSizeOnlyChangesTheSpeed) {
   Engine engine{ 1 };
   EXPECT_EQ(engine.set_hash_size(3), 3u);
   EXPECT_TRUE(engine.search(Position{}, depth_limit(6)).best);
   EXPECT_EQ(engine.set_hash_size(0), 1u);
   EXPECT_TRUE(engine.search(Position{}, depth_limit(6)).best);
}

// Result of a search running in the background
struct Background {
   explicit Background(Engine& engine, const Position& pos, const SearchLimits& limits) {
      engine.start(pos, limits, {}, [this](const SearchResult& result) { promise.set_value(result); });
   }
   bool is_done() { return future.wait_for(0s) == std::future_status::ready; }

   std::promise<SearchResult> promise;
   std::future<SearchResult> future = promise.get_future();
};

TEST(Search, StopsQuicklyFromAnotherThread) {
   for (const int threads: { 1, 3 }) {
      Engine engine{ 4 };
      engine.set_threads(threads);
      for (int i = 0; i < 20; ++i) {
         SearchLimits limits;
         limits.infinite = true;
         Background search{ engine, Position{ varied_positions[i % 4] }, limits };
         // Including stops that arrive before the search has really started
         std::this_thread::sleep_for(std::chrono::milliseconds{ i });
         EXPECT_FALSE(search.is_done());
         const auto before = std::chrono::steady_clock::now();
         engine.stop();
         const SearchResult result = search.future.get();
         const auto latency = std::chrono::steady_clock::now() - before;
         // It normally takes less than one millisecond, the rest is for busy or instrumented runs
         EXPECT_LT(latency, 500ms);
         EXPECT_TRUE(legal_moves(Position{ varied_positions[i % 4] }).contains(result.best));
      }
   }
}

TEST(Search, InfiniteSearchWaitsForStop) {
   Engine engine{ 1 };
   SearchLimits limits;
   limits.infinite = true;
   // Finished immediately, but the interface doesn't expect an answer yet
   limits.depth = 1;
   Background search{ engine, Position{}, limits };
   std::this_thread::sleep_for(50ms);
   EXPECT_FALSE(search.is_done());
   EXPECT_TRUE(engine.is_searching());
   engine.stop();
   EXPECT_TRUE(search.future.get().best);
}

TEST(Search, NothingToSearchWaitsToo) {
   // Checkmate: the interface asked for an infinite analysis, and will say "stop"
   Engine engine{ 1 };
   const Position mated{ "rnb1kbnr/pppp1ppp/8/4p3/6Pq/5P2/PPPPP2P/RNBQKBNR w KQkq - 1 3" };
   SearchLimits limits;
   limits.infinite = true;
   Background search{ engine, mated, limits };
   std::this_thread::sleep_for(50ms);
   EXPECT_FALSE(search.is_done());
   engine.stop();
   const SearchResult result = search.future.get();
   EXPECT_FALSE(result.best);
   EXPECT_EQ(result.score, -mate_score);

   limits = {};
   limits.ponder = true;
   Background pondering{ engine, mated, limits };
   std::this_thread::sleep_for(20ms);
   EXPECT_FALSE(pondering.is_done());
   engine.ponderhit();
   EXPECT_FALSE(pondering.future.get().best);
}

TEST(Search, PonderingWaitsForPonderhit) {
   Engine engine{ 1 };
   SearchLimits limits;
   limits.ponder = true;
   limits.movetime = 1ms;
   Background search{ engine, Position{}, limits };
   std::this_thread::sleep_for(50ms);
   EXPECT_FALSE(search.is_done());
   engine.ponderhit();
   EXPECT_TRUE(search.future.get().best);

   // The same when there is nothing left to think about
   limits.movetime.reset();
   limits.nodes = 10;
   Background short_search{ engine, Position{}, limits };
   std::this_thread::sleep_for(20ms);
   EXPECT_FALSE(short_search.is_done());
   engine.ponderhit();
   EXPECT_TRUE(short_search.future.get().best);
}

TEST(Search, RespectsTheClock) {
   Engine engine{ 4 };
   auto time_for = [&](const SearchLimits& limits) {
      const auto before = std::chrono::steady_clock::now();
      EXPECT_TRUE(engine.search(Position{ kiwipete }, limits).best);
      return std::chrono::steady_clock::now() - before;
   };
   SearchLimits limits;
   limits.movetime = 50ms;
   const auto movetime = time_for(limits);
   EXPECT_GE(movetime, 49ms);
   EXPECT_LT(movetime, 550ms);

   limits = {};
   limits.time[White] = 1s;
   limits.time[Black] = 1h;
   // The margin is large enough for a busy machine
   EXPECT_LT(time_for(limits), 900ms);

   // There is nearly no time left: anything legal will do
   limits.time[White] = 1ms;
   EXPECT_LT(time_for(limits), 500ms);
}

TEST(Search, SeveralThreads) {
   Engine engine{ 4 };
   engine.set_threads(4);
   for (const std::string& fen: varied_positions) {
      const Position pos{ fen };
      const SearchResult result = engine.search(pos, depth_limit(8));
      EXPECT_TRUE(legal_moves(pos).contains(result.best)) << fen;
      EXPECT_EQ(result.depth, 8);
   }
   const SearchResult mate = engine.search(Position{ "r5rk/5p1p/5R2/4B3/8/8/7P/7K w - - 0 1" }, depth_limit(9));
   EXPECT_EQ(mate.score, mate_score - 5);
   // Back to a single thread
   engine.set_threads(0);
   EXPECT_TRUE(engine.search(Position{}, depth_limit(4)).best);
}

TEST(TranspositionTable, NeverAsksForMoreThanTheMachineHas) {
   const size_t max = TranspositionTable::max_megabytes();
   EXPECT_GE(max, 1u);
#ifdef _SC_PHYS_PAGES
   EXPECT_LT(max, size_t(sysconf(_SC_PHYS_PAGES)) / 1024 * size_t(sysconf(_SC_PAGESIZE)) / 1024);
#endif
   EXPECT_LE(max, TranspositionTable::group_megabytes());
   std::ifstream info{ "/proc/meminfo" };
   for (std::string line; std::getline(info, line); ) {
      // Programs start and stop meanwhile, 3/4 leaves enough margin
      if (line.compare(0, 13, "MemAvailable:") == 0) {
         EXPECT_LE(max, std::stoull(line.substr(13)) / 1024);
      }
   }
}

// A container has less memory than the machine, and the program is killed if it uses more
TEST(TranspositionTable, KnowsTheLimitOfTheContainer) {
   namespace fs = std::filesystem;
   const fs::path dir = fs::path{ testing::TempDir() } / ("chess_groups_" + std::to_string(std::random_device{}()));
   const auto write = [&](const std::string& name, const std::string& text) {
      fs::create_directories((dir / name).parent_path());
      std::ofstream{ dir / name } << text << '\n';
   };
   const auto limit = [&](const std::string& groups) {
      write("groups", groups);
      return TranspositionTable::group_megabytes((dir / "groups").string(), dir.string());
   };
   constexpr size_t unlimited = size_t(1) << 30;
   write("a/memory.max", "268435456");
   write("a/b/memory.max", "max");
   write("a/b/c/memory.max", "104857600");
   write("memory/memory.limit_in_bytes", "9223372036854771712");
   write("memory/x/memory.limit_in_bytes", "52428800");
   EXPECT_GT(limit("0::/"), unlimited);
   EXPECT_EQ(limit("0::/a"), 256u);
   EXPECT_EQ(limit("0::/a/b"), 256u) << "the outer group has a limit";
   EXPECT_EQ(limit("0::/a/b/c"), 100u);
   EXPECT_EQ(limit("4:cpu,memory:/x\n3:cpuset:/\n0::/"), 50u);
   EXPECT_GT(limit("4:memory:/"), unlimited);
   EXPECT_GT(limit("4:cpu:/x"), unlimited);
   for (const char* junk: { "", ":", "::", "junk", "0::", "0::/no/such/group", "0::a", "memory" }) {
      EXPECT_GT(limit(junk), unlimited) << junk;
   }
   // Inside a container the limit is in the root
   write("memory.max", "209715200");
   EXPECT_EQ(limit("0::/seen/from/outside"), 200u);
   fs::remove_all(dir);
   EXPECT_GT(TranspositionTable::group_megabytes("no such file", "no such directory"), unlimited);
}

TEST(TranspositionTable, StoresAndAdjustsMates) {
   TranspositionTable table{ 1 };
   TTData data;
   EXPECT_FALSE(table.probe(1234, 0, data));

   const Move m{ E2, E4 };
   // Mate in 7 plies from the root found 3 plies later: 4 plies from there...
   table.store(1234, 3, { m, mate_score - 7, -55, 9, ExactBound });
   ASSERT_TRUE(table.probe(1234, 5, data));
   // ... that's to say 9 plies from the root if it is reached after 5
   EXPECT_EQ(data.score, mate_score - 9);
   EXPECT_EQ(data.move, m);
   EXPECT_EQ(data.eval, -55);
   EXPECT_EQ(data.depth, 9);
   EXPECT_EQ(data.bound, ExactBound);

   table.store(42, 3, { Move{}, -mate_score + 7, 0, 1, UpperBound });
   ASSERT_TRUE(table.probe(42, 1, data));
   EXPECT_EQ(data.score, -mate_score + 5);
   table.store(43, 3, { Move{}, -123, 0, 1, LowerBound });
   ASSERT_TRUE(table.probe(43, 1, data));
   EXPECT_EQ(data.score, -123);
   EXPECT_FALSE(table.probe(44, 1, data));

   table.clear();
   EXPECT_FALSE(table.probe(1234, 0, data));
}

TEST(TranspositionTable, ReplacesOldAndShallowEntries) {
   TranspositionTable table{ 1 };
   // All in the same bucket, because the index comes from the upper bits
   table.store(1, 0, { Move{ A2, A3 }, 0, 0, 20, ExactBound });
   for (Key key = 2; key <= 40; ++key) table.store(key, 0, { Move{}, 0, 0, 1, UpperBound });
   TTData data;
   EXPECT_TRUE(table.probe(1, 0, data));
   EXPECT_TRUE(table.probe(40, 0, data));

   // A shallow search of the same position doesn't erase the deep one, but it does later
   table.store(1, 0, { Move{}, 5, 0, 1, UpperBound });
   ASSERT_TRUE(table.probe(1, 0, data));
   EXPECT_EQ(data.depth, 20);
   table.new_search();
   table.store(1, 0, { Move{}, 5, 0, 1, UpperBound });
   ASSERT_TRUE(table.probe(1, 0, data));
   EXPECT_EQ(data.depth, 1);
   // The move is still good to know
   EXPECT_EQ(data.move, (Move{ A2, A3 }));

   table.store(50, 0, { Move{}, 0, 0, 10, ExactBound });
   for (int i = 0; i < 5; ++i) table.new_search();
   for (Key key = 60; key < 64; ++key) table.store(key, 0, { Move{}, 0, 0, 1, UpperBound });
   EXPECT_FALSE(table.probe(50, 0, data));
}
