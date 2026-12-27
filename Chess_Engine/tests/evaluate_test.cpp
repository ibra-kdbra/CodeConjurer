#include <gtest/gtest.h>

#include "evaluate.hpp"
#include "search.hpp"
#include "test_utils.hpp"

using namespace test;

TEST(Evaluate, ColorsAreSymmetric) {
   Evaluator evaluator;
   for (const std::string& fen: varied_positions) {
      random_games(fen, 60, 200, [&](Position& pos, Move) {
         const std::string mirrored = mirror_fen(pos.fen());
         ASSERT_EQ(evaluator.evaluate(pos), evaluator.evaluate(Position{ mirrored })) << pos.fen();
      });
   }
}

TEST(Evaluate, CacheDoesNotChangeTheScore) {
   // A single entry is replaced all the time, a large cache nearly never
   Evaluator small{ 1 };
   Evaluator large;
   for (const std::string& fen: varied_positions) {
      random_games(fen, 60, 200, [&](Position& pos, Move) {
         const int score = evaluate(pos);
         ASSERT_EQ(small.evaluate(pos), score) << pos.fen();
         ASSERT_EQ(large.evaluate(pos), score) << pos.fen();
         ASSERT_FALSE(is_mate_score(score)) << pos.fen();
      });
   }
}

static int white_score(const std::string& fen) {
   const Position pos{ fen };
   return pos.side_to_move() == White ? evaluate(pos) : -evaluate(pos);
}

TEST(Evaluate, KnowsWhatIsGood) {
   // One more piece
   EXPECT_GT(white_score("rnbqkb1r/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1"), 200);
   // A passed pawn is better when it's advanced
   EXPECT_GT(white_score("4k3/8/2P5/8/8/8/8/4K3 w - - 0 1"), white_score("4k3/8/8/8/2P5/8/8/4K3 w - - 0 1"));
   // Doubled and isolated pawns
   EXPECT_GT(white_score("4k3/ppp5/8/8/8/8/PPP5/4K3 w - - 0 1"), white_score("4k3/ppp5/8/8/8/P7/P1P5/4K3 w - - 0 1"));
}

TEST(Evaluate, PiecesUnderAttack) {
   // The rook is attacked by the knight in the first position, the second one has
   // it on the other side of the board: everything else is the same
   EXPECT_GT(white_score("r7/4p3/1N4k1/8/8/8/4P3/4K3 w - - 0 1"), white_score("7r/4p3/1N4k1/8/8/8/4P3/4K3 w - - 0 1") + 5);
   // The same with a pawn attacking a bishop
   EXPECT_GT(white_score("6k1/4p3/b7/1P6/8/8/4P3/4K3 w - - 0 1"), white_score("6k1/4p3/7b/1P6/8/8/4P3/4K3 w - - 0 1") + 5);
}

TEST(Evaluate, EndgamesThatCanNotBeWon) {
   // Rook against bishop, two knights
   EXPECT_LT(white_score("4k3/8/8/3b4/8/8/8/R3K3 w - - 0 1"), 100);
   EXPECT_LT(white_score("4k3/8/8/8/8/8/8/1N2K1N1 w - - 0 1"), 50);
   // A lonely minor piece, with or without the enemy having pawns
   EXPECT_LE(white_score("4k3/p7/8/8/8/8/8/4KN2 w - - 0 1"), 0);
   EXPECT_GT(white_score("4k3/8/8/8/8/8/8/R3K3 w - - 0 1"), 400);
}

TEST(Evaluate, LoneKingIsDrivenToTheRightCorner) {
   // The bishop moves on dark squares: A1 and H8 are the corners to look for
   const int dark_corner = white_score("7k/8/5K2/8/3BN3/8/8/8 w - - 0 1");
   const int light_corner = white_score("k7/8/2K5/8/3BN3/8/8/8 w - - 0 1");
   EXPECT_GT(dark_corner, light_corner + 50);
   const int center = white_score("8/8/2K5/4k3/8/8/8/3BN3 w - - 0 1");
   EXPECT_GT(light_corner, center);
}
