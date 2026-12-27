#include <set>
#include <type_traits>

#include <gtest/gtest.h>

#include "bitboard.hpp"
#include "test_utils.hpp"

using namespace test;

// Computing a square outside of the board has to be harmless, but it would be
// undefined behaviour if the enumeration had no fixed type
static_assert(std::is_same_v<std::underlying_type_t<Square>, int>);
static_assert(!is_ok(A1 - 1) && !is_ok(H8 + 100) && sqbb(A1 - 9) == 0);

TEST(Fen, RoundTrip) {
   EXPECT_EQ(Position{}.fen(), standard_chess);
   for (const char* fen: {
      "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1",
      "8/8/8/8/8/4k3/8/4K2R w K - 99 150",
      "r3k2r/8/8/8/8/8/8/R3K2R b Qk - 12 34",
      // En passant is possible
      "rnbqkbnr/ppp1pppp/8/8/3pP3/8/PPPP1PPP/RNBQKBNR b KQkq e3 0 3",
      "4k3/8/8/2pP4/8/8/8/4K3 w - c6 0 2",
   }) {
      EXPECT_EQ(Position{ fen }.fen(), fen);
   }
}

TEST(Fen, OptionalClocks) {
   EXPECT_EQ(Position{ "4k3/8/8/8/8/8/8/4K3 w - -" }.fen(), "4k3/8/8/8/8/8/8/4K3 w - - 0 1");
   EXPECT_EQ(Position{ "4k3/8/8/8/8/8/8/4K3 b - - 7" }.fen(), "4k3/8/8/8/8/8/8/4K3 b - - 7 1");
   EXPECT_EQ(Position{ "  4k3/8/8/8/8/8/8/4K3  w - -  7 0 \n" }.fen(), "4k3/8/8/8/8/8/8/4K3 w - - 7 1");
}

TEST(Fen, ImpossibleRightsAreIgnored) {
   // No rook on H1, no king on E8
   EXPECT_EQ(Position{ "r2k3r/8/8/8/8/8/8/R3K3 w KQkq - 0 1" }.fen(), "r2k3r/8/8/8/8/8/8/R3K3 w Q - 0 1");
   // Nothing can capture on E3
   EXPECT_EQ(Position{ "rnbqkbnr/pppppppp/8/8/4P3/8/PPPP1PPP/RNBQKBNR b KQkq e3 0 1" }.enpassant_square(), NoSquare);
   // There is no pawn to capture
   EXPECT_EQ(Position{ "4k3/8/8/8/3p4/8/8/4K3 b - e3 0 1" }.enpassant_square(), NoSquare);
   // The wrong side
   EXPECT_EQ(Position{ "4k3/8/8/8/3pP3/8/8/4K3 w - e3 0 1" }.enpassant_square(), NoSquare);
   // The capture would leave the king in check along the rank
   EXPECT_EQ(Position{ "7k/8/8/K1Pp3r/8/8/8/8 w - d6 0 2" }.enpassant_square(), NoSquare);
   EXPECT_EQ(Position{ "7k/8/8/2Pp3r/K7/8/8/8 w - d6 0 2" }.enpassant_square(), D6);
}

TEST(Fen, InvalidStringsAreRefused) {
   for (const std::string fen: {
      "", " ", "junk", "startpos",
      // Missing and extra fields
      "4k3/8/8/8/8/8/8/4K3",
      "4k3/8/8/8/8/8/8/4K3 w -",
      "4k3/8/8/8/8/8/8/4K3 w - - 0 1 x",
      // Wrong number of squares or ranks
      "4k3/8/8/8/8/8/4K3 w - - 0 1",
      "4k3/8/8/8/8/8/8/8/4K3 w - - 0 1",
      "4k3/8/8/8/8/8/8/4K2 w - - 0 1",
      "4k3/8/8/8/8/8/8/4K4 w - - 0 1",
      "4k3/ppppppppp/8/8/8/8/8/4K3 w - - 0 1",
      "4k3/88/8/8/8/8/8/4K3 w - - 0 1",
      "4k3/8/8/8/8/8/8/4K3/ w - - 0 1",
      "4k3/9/8/8/8/8/8/4K3 w - - 0 1",
      "4k3/0/8/8/8/8/8/4K3 w - - 0 1",
      "4k3/x7/8/8/8/8/8/4K3 w - - 0 1",
      // Impossible material
      "8/8/8/8/8/8/8/4K3 w - - 0 1",
      "4k3/8/8/8/8/8/8/8 w - - 0 1",
      "4k3/8/8/8/8/8/8/3KK3 w - - 0 1",
      "4k3/8/8/8/8/P7/PPPPPPPP/4K3 w - - 0 1",
      "4k3/8/8/8/8/Q7/PPPPPPPP/3QK3 w - - 0 1",
      "4k3/8/8/8/QQQQQQQQ/QQQQQQQQ/8/4K3 b - - 0 1",
      "P3k3/8/8/8/8/8/8/4K3 w - - 0 1",
      "4k3/8/8/8/8/8/8/p3K3 w - - 0 1",
      // The king that isn't playing is in check
      "4k3/8/8/8/8/8/8/4RK2 w - - 0 1",
      "8/8/8/3kK3/8/8/8/8 w - - 0 1",
      // Other fields
      "4k3/8/8/8/8/8/8/4K3 x - - 0 1",
      "4k3/8/8/8/8/8/8/4K3 white - - 0 1",
      "r3k2r/8/8/8/8/8/8/R3K2R w KK - 0 1",
      "r3k2r/8/8/8/8/8/8/R3K2R w HAha - 0 1",
      "4k3/8/8/8/8/8/8/4K3 w - e9 0 1",
      "4k3/8/8/8/8/8/8/4K3 w - e4 0 1",
      "4k3/8/8/8/8/8/8/4K3 w - i6 0 1",
      "4k3/8/8/8/8/8/8/4K3 w - e66 0 1",
      "4k3/8/8/8/8/8/8/4K3 w - - -1 1",
      "4k3/8/8/8/8/8/8/4K3 w - - x 1",
      "4k3/8/8/8/8/8/8/4K3 w - - 0 99999999999999999999",
   }) {
      EXPECT_THROW(Position{ fen }, FenError) << "'" << fen << "'";
   }
   EXPECT_THROW(Position{ std::string(100000, '/') }, FenError);
   // The messages end up in a terminal: nothing of the input may control it
   for (const char* fen: { "\x1b[2J w - - 0 1", "4k3/8/8/8/8/8/8/4K3 \x1b[2J - - 0 1", "4k3/8/8/8/8/8/8/4K3 w \x1b[2J - 0 1",
                           "4k3/8/8/8/8/8/8/4K3 w - \x1b[2J 0 1", "4k3/8/8/8/8/8/8/4K3 w - - \x1b[2J 1", "4k3/8/8/8/8/8/8/4K3 w - - 0 \x1b[2J" }) {
      try {
         Position{ fen };
         ADD_FAILURE() << "accepted: " << fen + 1;
      }
      catch (const FenError& e) {
         EXPECT_EQ(std::string(e.what()).find('\x1b'), std::string::npos) << e.what();
      }
   }
   EXPECT_THROW(Position{ std::string("4k3/8/8/8/8/8/8/4K3 w - - 0 1\0\xFF", 32) }, FenError);
}

// Cut, duplicate and replace characters of valid strings: the result must be
// either refused, or usable
TEST(Fen, DamagedStringsNeverBreakAnything) {
   std::mt19937 random{ 2024 };
   const std::string alphabet = "KQRBNPkqrbnp12345678/ w-b0abcdefgh\xFF";
   int accepted = 0;
   for (int i = 0; i < 20000; ++i) {
      std::string fen = varied_positions[random() % varied_positions.size()];
      for (unsigned edits = 1 + random() % 3; edits--; ) {
         const size_t at = random() % fen.size();
         switch (random() % 3) {
            case 0: fen.erase(at, 1); break;
            case 1: fen.insert(at, 1, alphabet[random() % alphabet.size()]); break;
            case 2: fen[at] = alphabet[random() % alphabet.size()]; break;
         }
      }
      try {
         Position pos{ fen };
         ++accepted;
         perft(pos, 2);
         EXPECT_EQ(Position{ pos.fen() }.key(), pos.key()) << fen;
      }
      catch (const FenError&) {}
   }
   // Make sure that both cases are really tested
   EXPECT_GT(accepted, 500);
   EXPECT_LT(accepted, 19500);
}

TEST(Position, IncrementalValuesMatchTheRecomputedOnes) {
   for (const std::string& fen: varied_positions) {
      random_games(fen, 40, 150, [](Position& pos, Move m) {
         const std::string before = pos.fen();
         const Key key = pos.key();
         const Score score = pos.piece_square_score();
         pos.make(m);
         ASSERT_EQ(pos.key(), pos.compute_key()) << before << " " << move_to_string(m);
         ASSERT_EQ(pos.pawn_key(), pos.compute_pawn_key()) << before << " " << move_to_string(m);
         ASSERT_EQ(pos.piece_square_score(), pos.compute_piece_square_score()) << before << " " << move_to_string(m);
         ASSERT_EQ(pos.phase(), pos.compute_phase()) << before << " " << move_to_string(m);
         // Loading the position from scratch gives the same thing
         const Position copy{ pos.fen() };
         ASSERT_EQ(copy.key(), pos.key()) << before << " " << move_to_string(m);
         ASSERT_EQ(copy.checkers(), pos.checkers());

         pos.unmake();
         ASSERT_EQ(pos.fen(), before) << move_to_string(m);
         ASSERT_EQ(pos.key(), key);
         ASSERT_EQ(pos.piece_square_score(), score);
      });
   }
}

TEST(Position, NullMove) {
   Position pos{ "rnbqkbnr/ppp1pppp/8/8/3pP3/8/PPPP1PPP/RNBQKBNR b KQkq e3 0 3" };
   const std::string before = pos.fen();
   const Key key = pos.key();
   pos.make_null();
   EXPECT_EQ(pos.key(), pos.compute_key());
   EXPECT_NE(pos.key(), key);
   EXPECT_EQ(pos.fen(), "rnbqkbnr/ppp1pppp/8/8/3pP3/8/PPPP1PPP/RNBQKBNR w KQkq - 1 4");
   pos.unmake_null();
   EXPECT_EQ(pos.fen(), before);
   EXPECT_EQ(pos.key(), key);
}

TEST(Position, KeyDependsOnWhatCanBePlayed) {
   const std::string board = "r3k2r/8/8/8/8/8/8/R3K2R";
   std::set<Key> keys;
   for (const char* rest: { " w KQkq -", " b KQkq -", " w KQ -", " w kq -", " w Kq -", " w - -" }) {
      keys.insert(Position{ board + rest }.key());
   }
   EXPECT_EQ(keys.size(), 6u);

   // A useless en passant square doesn't make the position different...
   EXPECT_EQ(Position{ "4k3/8/8/8/4P3/8/8/4K3 b - e3" }.key(), Position{ "4k3/8/8/8/4P3/8/8/4K3 b - -" }.key());
   // ... but a real one does
   EXPECT_NE(Position{ "4k3/8/8/8/3pP3/8/8/4K3 b - e3" }.key(), Position{ "4k3/8/8/8/3pP3/8/8/4K3 b - -" }.key());

   // The same position reached in two different ways
   auto play = [](const std::vector<std::string>& moves) {
      Position pos;
      for (const auto& m: moves) pos.make(move_from_string(pos, m));
      return pos.key();
   };
   EXPECT_EQ(play({ "g1f3", "g8f6", "b1c3" }), play({ "b1c3", "g8f6", "g1f3" }));
   EXPECT_EQ(play({ "e2e4", "e7e5", "g1f3" }), play({ "g1f3", "e7e5", "e2e4" }));
}

TEST(Position, GivesCheckIsRightAboutTheNextPosition) {
   std::vector<std::string> positions = varied_positions;
   // Castling, en passant and promotions giving direct or discovered checks
   positions.push_back("5k2/8/8/8/8/8/8/4K2R w K - 0 1");
   positions.push_back("3k4/8/8/8/8/8/8/R3K3 w Q - 0 1");
   positions.push_back("8/8/8/1k1pP2R/8/8/8/4K3 w - d6 0 1");
   positions.push_back("8/8/2k5/3pP3/8/8/8/4K2B w - d6 0 1");
   positions.push_back("2k5/P7/8/8/8/8/8/4K3 w - - 0 1");
   for (const std::string& fen: positions) {
      random_games(fen, 30, 100, [](Position& pos, Move) {
         for (const Move m: legal_moves(pos)) {
            const bool expected = pos.gives_check(m);
            pos.make(m);
            const bool in_check = pos.in_check();
            // The one who played can't be in check
            const bool left_in_check = pos.is_attacked(pos.king_square(~pos.side_to_move()), pos.side_to_move(), pos.pieces());
            pos.unmake();
            ASSERT_EQ(expected, in_check) << pos.fen() << " " << move_to_string(m);
            ASSERT_FALSE(left_in_check) << pos.fen() << " " << move_to_string(m);
         }
      });
   }
}

// The generator used by quiescence search gives a part of the whole list
TEST(MoveGen, CapturesAreASubset) {
   for (const std::string& fen: varied_positions) {
      random_games(fen, 30, 100, [](Position& pos, Move) {
         MoveList captures;
         generate_legal_moves<Captures>(pos, captures);
         int expected = 0;
         for (const Move m: legal_moves(pos)) {
            const bool wanted = m.type() == Promotion ? m.promotion() == Queen : pos.is_capture(m);
            expected += wanted;
            ASSERT_EQ(captures.contains(m), wanted) << pos.fen() << " " << move_to_string(m);
         }
         ASSERT_EQ(captures.size(), expected) << pos.fen();
      });
   }
}

TEST(MoveGen, CastlingRules) {
   auto castles = [](const std::string& fen) {
      const Position pos{ fen };
      std::string res;
      for (const Move m: legal_moves(pos)) if (m.type() == Castling) res += move_to_string(m) + " ";
      return res;
   };
   EXPECT_EQ(castles("4k3/8/8/8/8/8/8/R3K2R w KQ - 0 1"), "e1g1 e1c1 ");
   EXPECT_EQ(castles("4k3/8/8/8/8/8/8/R3K2R w - - 0 1"), "");
   // In check, through check, into check
   EXPECT_EQ(castles("4k3/8/8/8/4r3/8/8/R3K2R w KQ - 0 1"), "");
   EXPECT_EQ(castles("4k3/8/8/8/5r2/8/8/R3K2R w KQ - 0 1"), "e1c1 ");
   EXPECT_EQ(castles("4k3/8/8/8/6r1/8/8/R3K2R w KQ - 0 1"), "e1c1 ");
   EXPECT_EQ(castles("4k3/8/8/8/3r4/8/8/R3K2R w KQ - 0 1"), "e1g1 ");
   // Only the king is concerned: attacks on the rook or on B1 don't matter
   EXPECT_EQ(castles("4k3/8/8/8/1r5r/8/8/R3K2R w KQ - 0 1"), "e1g1 e1c1 ");
   // But nothing can be on B1
   EXPECT_EQ(castles("4k3/8/8/8/8/8/8/RN2K2R w KQ - 0 1"), "e1g1 ");
   // Pawns attack squares that they can't move to
   EXPECT_EQ(castles("4k3/8/8/8/8/8/6p1/R3K2R w KQ - 0 1"), "e1c1 ");
}

TEST(MoveGen, Promotions) {
   const Position pos{ "3n1k2/2P5/8/8/8/8/8/4K3 w - - 0 1" };
   std::set<std::string> moves;
   for (const Move m: legal_moves(pos)) if (m.type() == Promotion) moves.insert(move_to_string(m));
   const std::set<std::string> expected { "c7c8q", "c7c8r", "c7c8b", "c7c8n", "c7d8q", "c7d8r", "c7d8b", "c7d8n" };
   EXPECT_EQ(moves, expected);

   Position next = pos;
   next.make(move_from_string(next, "c7d8n"));
   EXPECT_EQ(next.fen(), "3N1k2/8/8/8/8/8/8/4K3 b - - 0 1");
}

TEST(MoveGen, MoveNotation) {
   const Position pos;
   EXPECT_EQ(move_to_string(move_from_string(pos, "e2e4")), "e2e4");
   for (const char* str: { "e2e5", "", "e2", "e2e4q", "E2E4", "0000", "e7e5", "junk" }) {
      EXPECT_FALSE(move_from_string(pos, str)) << str;
   }
   EXPECT_EQ(move_to_string(Move{}), "0000");
}

// What the exchange is worth if both sides capture with their least valuable
// piece and stop when it isn't profitable, written in the most obvious way
static int naive_exchange(const Position& pos, Square target, Bitboard occ, PieceColor side, int on_target) {
   static constexpr int value[] = { 320, 330, 500, 950, 0, 100 };
   const Bitboard attackers = pos.attackers_to(target, occ) & occ;
   for (auto pt: { Pawn, Knight, Bishop, Rook, Queen, King }) {
      const Bitboard candidates = attackers & pos.pieces(side, pt);
      if (!candidates) continue;
      if (pt == King && attackers & pos.pieces(~side)) return 0;
      const Bitboard next = occ & ~sqbb(lsb(candidates));
      return std::max(0, on_target - naive_exchange(pos, target, next, ~side, value[pt]));
   }
   return 0;
}

TEST(Position, StaticExchangeEvaluation) {
   static constexpr int value[] = { 320, 330, 500, 950, 0, 100, 0, 0 };
   int captures = 0;
   for (const std::string& fen: varied_positions) {
      random_games(fen, 30, 100, [&](Position& pos, Move) {
         for (const Move m: legal_moves(pos)) {
            // The naive version doesn't know about them
            if (m.type() == Castling || m.type() == En_passant || m.type() == Promotion) continue;
            const PieceType captured = type_of(pos.piece_on(m.to()));
            captures += captured != NoType;
            const Bitboard occ = (pos.pieces() ^ sqbb(m.from())) & ~sqbb(m.to());
            const int expected = value[captured]
               - naive_exchange(pos, m.to(), occ, ~pos.side_to_move(), value[type_of(pos.piece_on(m.from()))]);
            ASSERT_TRUE(pos.see_ge(m, expected)) << pos.fen() << " " << move_to_string(m) << " " << expected;
            ASSERT_FALSE(pos.see_ge(m, expected + 1)) << pos.fen() << " " << move_to_string(m) << " " << expected;
         }
      });
   }
   EXPECT_GT(captures, 1000);
}

TEST(Draws, Repetition) {
   Position pos;
   EXPECT_EQ(pos.count_repetitions(), 0);
   for (int round = 1; round <= 2; ++round) {
      for (const char* m: { "g1f3", "g8f6", "f3g1", "f6g8" }) pos.make(move_from_string(pos, m));
      // The starting position counts
      EXPECT_EQ(pos.count_repetitions(), round);
   }
   // For a search started now, one more repetition before the root is needed...
   EXPECT_TRUE(pos.is_repetition(0));
   pos.unmake();
   EXPECT_FALSE(pos.is_repetition(0));
   // ... but one is enough after the root
   EXPECT_TRUE(pos.is_repetition(8));
}

TEST(Draws, RepetitionNeedsTheSameRights) {
   // The king loses the right to castle: the board looks the same, but isn't
   Position pos{ "4k3/8/8/8/8/8/8/4K2R w K - 0 1" };
   for (const char* m: { "e1f1", "e8f8", "f1e1", "f8e8" }) pos.make(move_from_string(pos, m));
   EXPECT_EQ(pos.count_repetitions(), 0);
   for (const char* m: { "e1f1", "e8f8", "f1e1", "f8e8" }) pos.make(move_from_string(pos, m));
   EXPECT_EQ(pos.count_repetitions(), 1);

   // En passant was possible the first time
   Position ep{ "4k3/8/8/8/3pP3/8/8/4K3 b - e3 0 1" };
   for (const char* m: { "e8f8", "e1f1", "f8e8", "f1e1" }) ep.make(move_from_string(ep, m));
   EXPECT_EQ(ep.count_repetitions(), 0);
}

TEST(Draws, InsufficientMaterial) {
   auto drawn = [](const std::string& pieces) { return Position{ pieces + " w - - 0 1" }.is_insufficient_material(); };
   EXPECT_TRUE(drawn("4k3/8/8/8/8/8/8/4K3"));
   EXPECT_TRUE(drawn("4k3/8/8/8/8/8/8/4KN2"));
   EXPECT_TRUE(drawn("4kb2/8/8/8/8/8/8/4K3"));
   // Bishops on squares of the same color, whatever their number
   EXPECT_TRUE(drawn("4kb2/8/8/8/8/8/8/2B1K3"));
   EXPECT_TRUE(drawn("4kb2/8/8/8/8/B7/8/2B1K3"));
   EXPECT_FALSE(drawn("4kb2/8/8/8/8/8/8/4KB2"));
   EXPECT_FALSE(drawn("4k3/8/8/8/8/8/8/2B1KB2"));
   EXPECT_FALSE(drawn("4k3/8/8/8/8/8/8/4KNN1"));
   EXPECT_FALSE(drawn("4kb2/8/8/8/8/8/8/4KN2"));
   EXPECT_FALSE(drawn("4k3/8/8/8/8/8/P7/4K3"));
   EXPECT_FALSE(drawn("4k3/8/8/8/8/8/8/R3K3"));
}
