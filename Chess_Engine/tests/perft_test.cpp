#include <gtest/gtest.h>

#include "test_utils.hpp"

using namespace test;

/*
  Counts published on https://www.chessprogramming.org/Perft_Results for the
  usual positions, and by Martin Sedlak for the ones about a single rule:
  http://www.talkchess.com/forum/viewtopic.php?t=47318
*/
struct PerftCase {
   const char* name;
   std::string fen;
   // From depth 1
   std::vector<uint64_t> nodes;
   // Expected at the depth following `nodes`, only checked by --extended
   uint64_t extended = 0;
};

// Shown by GoogleTest instead of the bytes of the structure
void PrintTo(const PerftCase& test, std::ostream* os) { *os << test.fen; }

class Perft : public testing::TestWithParam<PerftCase> {};

TEST_P(Perft, MatchesTheKnownCount) {
   const PerftCase& test = GetParam();
   for (const std::string& fen: { test.fen, mirror_fen(test.fen) }) {
      Position pos{ fen };
      for (size_t i = 0; i < test.nodes.size(); ++i) {
         EXPECT_EQ(perft(pos, int(i) + 1), test.nodes[i]) << fen << " at depth " << i + 1;
      }
      if (extended_tests && test.extended) {
         EXPECT_EQ(perft(pos, int(test.nodes.size()) + 1), test.extended) << fen;
      }
      // Everything was put back in its place
      EXPECT_EQ(pos.fen(), Position{ fen }.fen());
   }
}

INSTANTIATE_TEST_SUITE_P(Published, Perft, testing::Values(
   PerftCase{ "Initial", standard_chess, { 20, 400, 8902, 197281, 4865609 }, 119060324 },
   PerftCase{ "Kiwipete", kiwipete, { 48, 2039, 97862, 4085603 }, 193690690 },
   PerftCase{ "Position3", "8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1", { 14, 191, 2812, 43238, 674624, 11030083 }, 178633661 },
   PerftCase{ "Position4", "r3k2r/Pppp1ppp/1b3nbN/nP6/BBP1P3/q4N2/Pp1P2PP/R2Q1RK1 w kq - 0 1", { 6, 264, 9467, 422333 }, 15833292 },
   PerftCase{ "Position5", "rnbq1k1r/pp1Pbppp/2p5/8/2B5/8/PPP1NnPP/RNBQK2R w KQ - 1 8", { 44, 1486, 62379, 2103487 }, 89941194 },
   PerftCase{ "Position6", "r4rk1/1pp1qppp/p1np1n2/2b1p1B1/2B1P1b1/P1NP1N2/1PP1QPPP/R4RK1 w - - 0 10", { 46, 2079, 89890, 3894594 }, 164075551 },
   PerftCase{ "MostMoves", "R6R/3Q4/1Q4Q1/4Q3/2Q4Q/Q4Q2/pp1Q4/kBNN1KB1 w - - 0 1", { 218 } }
), [](const auto& info) { return info.param.name; });

// Not published: this one was compared with Stockfish 16. The last count doesn't fit in 32 bits.
INSTANTIATE_TEST_SUITE_P(Large, Perft, testing::Values(
   PerftCase{ "SevenQueens", "qqqqkqqq/8/8/8/8/8/8/QQQQKQQQ w - - 0 1", { 99, 7373, 578938, 43179100 }, 3314904304 }
), [](const auto& info) { return info.param.name; });

struct RuleCase {
   const char* name;
   std::string fen;
   int depth;
   uint64_t nodes;
};
void PrintTo(const RuleCase& test, std::ostream* os) { *os << test.fen; }

class PerftRules : public testing::TestWithParam<RuleCase> {};

TEST_P(PerftRules, MatchesTheKnownCount) {
   const RuleCase& test = GetParam();
   for (const std::string& fen: { test.fen, mirror_fen(test.fen) }) {
      Position pos{ fen };
      EXPECT_EQ(perft(pos, test.depth), test.nodes) << fen;
   }
}

INSTANTIATE_TEST_SUITE_P(Published, PerftRules, testing::Values(
   RuleCase{ "EnPassantExposesKingOnRank", "3k4/3p4/8/K1P4r/8/8/8/8 b - - 0 1", 6, 1134888 },
   RuleCase{ "EnPassantExposesKingOnDiagonal", "8/8/1k6/2b5/2pP4/8/5K2/8 b - d3 0 1", 6, 1440467 },
   RuleCase{ "ShortCastlingGivesCheck", "5k2/8/8/8/8/8/8/4K2R w K - 0 1", 6, 661072 },
   RuleCase{ "LongCastlingGivesCheck", "3k4/8/8/8/8/8/8/R3K3 w Q - 0 1", 6, 803711 },
   RuleCase{ "LostCastlingRights", "r3k2r/1b4bq/8/8/8/8/7B/R3K2R w KQkq - 0 1", 4, 1274206 },
   RuleCase{ "CastlingThroughCheck", "r3k2r/8/3Q4/8/8/5q2/8/R3K2R b KQkq - 0 1", 4, 1720476 },
   RuleCase{ "PromotionOutOfCheck", "2K2r2/4P3/8/8/8/8/8/3k4 w - - 0 1", 6, 3821001 },
   RuleCase{ "DiscoveredCheck", "8/8/1P2K3/8/2n5/1q6/8/5k2 b - - 0 1", 5, 1004658 },
   RuleCase{ "PromotionGivesCheck", "4k3/1P6/8/8/8/8/K7/8 w - - 0 1", 6, 217342 },
   RuleCase{ "UnderPromotionGivesCheck", "8/P1k5/K7/8/8/8/8/8 w - - 0 1", 6, 92683 },
   RuleCase{ "SelfStalemate", "K1k5/8/P7/8/8/8/8/8 w - - 0 1", 6, 2217 },
   RuleCase{ "StalemateAndCheckmate", "8/k1P5/8/1K6/8/8/8/8 w - - 0 1", 7, 567584 },
   RuleCase{ "DoubleCheck", "8/8/2k5/5q2/5n2/8/5K2/8 b - - 0 1", 4, 23527 }
), [](const auto& info) { return info.param.name; });

// Positions that the first version of the program counted wrong, or crashed on. The
// counts are those of python-chess, and of Stockfish for the last one.
INSTANTIATE_TEST_SUITE_P(OnceWrong, PerftRules, testing::Values(
   // The king can go where the other one could castle, castling doesn't capture
   RuleCase{ "CastlingIsNotAnAttack", "rn2k3/1K6/8/8/8/8/8/8 w q - 0 1", 1, 4 },
   // En passant with rooks on both sides of the king, or on the harmless one
   RuleCase{ "EnPassantBetweenTwoRooks", "4k3/6p1/8/r1PK1P1r/8/8/8/8 b - - 0 1", 2, 169 },
   RuleCase{ "EnPassantOnTheOtherSideOfTheKing", "4k3/1p6/8/P3KPPr/8/8/8/8 b - - 0 1", 2, 138 },
   RuleCase{ "EnPassantSquareOfTheFen", "4k3/8/8/3pP3/8/6P1/8/4K3 w - d6 0 1", 1, 8 },
   RuleCase{ "UselessEnPassantSquare", "rnbqkbnr/pppppppp/8/8/4P3/8/PPPP1PPP/RNBQKBNR b KQkq e3 0 1", 1, 20 },
   RuleCase{ "CastlingRightsWithoutRooks", "4k3/8/8/8/8/8/8/4K3 w KQ - 0 1", 1, 5 },
   RuleCase{ "CastlingRightsWithoutTheKingInPlace", "4k3/8/8/8/8/8/6K1/7R w K - 0 1", 1, 21 },
   // Perft counts moves: neither the 50 move rule nor repetitions stop it
   RuleCase{ "LastMoveBeforeTheFiftyMoveRule", "4k3/8/8/8/8/8/8/R3K3 w Q - 99 80", 2, 71 },
   RuleCase{ "AfterTheFiftyMoveRule", "4k3/8/8/8/8/8/8/R3K3 w Q - 101 80", 2, 71 },
   RuleCase{ "WithRepetitions", "k7/8/8/8/8/8/8/K7 w - - 0 1", 8, 441258 }
), [](const auto& info) { return info.param.name; });

TEST(Perft, CanBeStopped) {
   Position pos;
   const std::atomic<bool> stop{ true };
   EXPECT_EQ(perft(pos, 10, &stop), 0u);
   EXPECT_EQ(pos.fen(), standard_chess);
}
