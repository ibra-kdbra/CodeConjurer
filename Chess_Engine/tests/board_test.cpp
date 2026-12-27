#include <sstream>

#include <gtest/gtest.h>

#include "board.hpp"
#include "debug.hpp"
#include "search.hpp"
#include "test_utils.hpp"

using namespace Chess;

static void play(Board& b, const std::vector<std::string>& moves) {
   for (const auto& str: moves) {
      const Move m = move_from_string(b.position(), str);
      ASSERT_EQ(b.make_move(m), NoErr) << str;
   }
}

TEST(Board, Queries) {
   Board b{ "r3k2r/1P6/8/8/8/8/4K3/8 w kq - 0 1" };
   EXPECT_EQ(b.get_state(), Playing);
   EXPECT_EQ(b.side_to_move(), White);
   EXPECT_EQ(b.get_piece_type(B7), Pawn);
   EXPECT_EQ(b.get_piece_color(B7), White);
   EXPECT_EQ(b.get_piece_type(A1), NoType);
   EXPECT_EQ(b.get_piece_color(A1), NoColor);
   EXPECT_EQ(b.get_piece_type(NoSquare), NoType);
   EXPECT_EQ(b.get_pieceBB_index(E8), BK);
   EXPECT_EQ(b.get_pieces(Black, Rook), sqbb(A8) | sqbb(H8));
   EXPECT_EQ(b.get_pieces(White), b.white_pieces());
   EXPECT_FALSE(b.in_check());

   EXPECT_TRUE(b.is_valid_move(B7, B8));
   EXPECT_TRUE(b.is_promotion(B7, B8));
   EXPECT_FALSE(b.is_capture(B7, B8));
   EXPECT_TRUE(b.is_capture(B7, A8));
   EXPECT_FALSE(b.is_valid_move(B7, C8));
   EXPECT_FALSE(b.is_promotion(E2, E3));
   // Each target only once, even if there are four promotions
   EXPECT_EQ(b.get_possible_moves(B7), (std::vector<Square>{ A8, B8 }));
   EXPECT_TRUE(b.get_possible_moves(A8).empty());
   EXPECT_TRUE(b.get_possible_moves(NoSquare).empty());
}

TEST(Board, MakeAndUnmake) {
   Board b;
   EXPECT_EQ(b.unmake_move(), NoMoveToUnmake);
   EXPECT_EQ(b.make_move(E2, E5), InvalidMove);
   EXPECT_EQ(b.make_move(E7, E5), InvalidMove);
   EXPECT_EQ(b.make_move(NoSquare, E5), InvalidMove);
   EXPECT_EQ(b.make_move(Move{}), InvalidMove);
   EXPECT_EQ(b.fen(), standard_chess);

   EXPECT_EQ(b.make_move(E2, E4), NoErr);
   EXPECT_EQ(b.fen(), "rnbqkbnr/pppppppp/8/8/4P3/8/PPPP1PPP/RNBQKBNR b KQkq - 0 1");
   EXPECT_EQ(b.move_history().size(), 1u);
   EXPECT_EQ(b.unmake_move(), NoErr);
   EXPECT_EQ(b.fen(), standard_chess);
   EXPECT_TRUE(b.move_history().empty());
}

TEST(Board, Promotion) {
   const std::string fen = "8/1P2k3/8/8/8/8/4K3/8 w - - 0 1";
   Board b{ fen };
   for (auto [type, result]: { std::pair{ Queen, 'Q' }, { Rook, 'R' }, { Bishop, 'B' }, { Knight, 'N' } }) {
      EXPECT_EQ(b.make_move(B7, B8, type), NoErr);
      EXPECT_EQ(b.fen()[1], result);
      EXPECT_EQ(b.unmake_move(), NoErr);
      EXPECT_EQ(b.fen(), fen);
   }
   for (auto type: { King, Pawn, NoType }) {
      EXPECT_EQ(b.make_move(B7, B8, type), InvalidMove);
      EXPECT_EQ(b.make_move(Move{ B7, B8, Promotion, type }), InvalidMove);
      EXPECT_EQ(b.fen(), fen);
   }
   // The type is ignored by the other moves
   EXPECT_EQ(b.make_move(E2, E3, King), NoErr);
}

TEST(Board, Checkmate) {
   Board b;
   play(b, { "f2f3", "e7e5", "g2g4", "d8h4" });
   EXPECT_EQ(b.get_state(), Checkmate);
   EXPECT_EQ(b.side_to_move(), White);
   EXPECT_TRUE(b.in_check());
   EXPECT_TRUE(b.get_moves().empty());
   EXPECT_EQ(b.make_move(E2, E3), GameOver);
   // Back to the game
   EXPECT_EQ(b.unmake_move(), NoErr);
   EXPECT_EQ(b.get_state(), Playing);
   EXPECT_EQ(b.make_move(D8, E7), NoErr);
}

TEST(Board, Stalemate) {
   Board b{ "7k/8/5KQ1/8/8/8/8/8 b - - 0 1" };
   EXPECT_EQ(b.get_state(), Draw);
   EXPECT_EQ(b.get_draw_reason(), Stalemate);
   EXPECT_FALSE(b.in_check());
}

TEST(Board, ThreefoldRepetition) {
   Board b;
   play(b, { "g1f3", "g8f6", "f3g1", "f6g8", "g1f3", "g8f6", "f3g1" });
   EXPECT_EQ(b.get_state(), Playing);
   // The starting position, for the third time
   EXPECT_EQ(b.make_move(F6, G8), NoErr);
   EXPECT_EQ(b.get_state(), Draw);
   EXPECT_EQ(b.get_draw_reason(), Repetition);
   EXPECT_EQ(b.make_move(E2, E4), GameOver);
   EXPECT_EQ(b.unmake_move(), NoErr);
   EXPECT_EQ(b.get_state(), Playing);
}

TEST(Board, RepetitionCountsFromTheFirstTime) {
   // The position that follows a pawn move is there for the first time, even if
   // the pawn could have been taken en passant from another square
   for (const std::vector<std::string>& start: std::vector<std::vector<std::string>>{ { "e2e3", "e7e6" }, { "e2e4", "e7e5" } }) {
      Board b;
      play(b, start);
      play(b, { "g1f3", "g8f6", "f3g1", "f6g8", "g1f3", "g8f6", "f3g1" });
      EXPECT_EQ(b.get_state(), Playing);
      EXPECT_EQ(b.make_move(F6, G8), NoErr);
      EXPECT_EQ(b.get_draw_reason(), Repetition) << start[0];
   }
}

TEST(Board, TakingBackAMoveKeepsTheRepetitions) {
   Board b;
   play(b, { "g1f3", "g8f6", "f3g1", "f6g8", "g1f3", "g8f6", "f3g1", "f6g8" });
   ASSERT_EQ(b.unmake_move(), NoErr);
   // A pawn move that is taken back doesn't erase what came before it
   play(b, { "e7e5" });
   ASSERT_EQ(b.unmake_move(), NoErr);
   EXPECT_EQ(b.make_move(F6, G8), NoErr);
   EXPECT_EQ(b.get_draw_reason(), Repetition);
}

TEST(Board, LoadingForgetsThePreviousGame) {
   Board b{ "4k3/8/8/8/8/8/8/R3K3 w Q - 99 80" };
   b.load_fen("4k3/8/8/8/8/8/8/R3K3 w Q -");
   EXPECT_EQ(b.make_move(A1, A2), NoErr);
   EXPECT_EQ(b.get_state(), Playing);
   EXPECT_EQ(b.fen(), "4k3/8/8/8/8/8/R7/4K3 b - - 1 1");
}

TEST(Board, FiftyMoveRule) {
   Board b{ "4k3/8/8/8/8/8/4P3/R3K3 w - - 98 80" };
   EXPECT_EQ(b.make_move(A1, A2), NoErr);
   EXPECT_EQ(b.get_state(), Playing);
   EXPECT_EQ(b.make_move(E8, E7), NoErr);
   EXPECT_EQ(b.get_state(), Draw);
   EXPECT_EQ(b.get_draw_reason(), FiftyMoveRule);

   // A pawn move starts the count again
   EXPECT_EQ(b.unmake_move(), NoErr);
   EXPECT_EQ(b.unmake_move(), NoErr);
   EXPECT_EQ(b.make_move(E2, E3), NoErr);
   EXPECT_EQ(b.position().fifty_move_counter(), 0);

   // The game may have gone on after them if nobody claimed the draw
   EXPECT_EQ(Board{ "4k3/8/8/8/8/8/8/R3K3 w Q - 101 80" }.get_draw_reason(), FiftyMoveRule);

   // Checkmate wins, even if it comes with the last of the 50 moves
   b.load_fen("k7/8/1K6/8/8/8/8/7R w - - 99 100");
   EXPECT_EQ(b.make_move(H1, H8), NoErr);
   EXPECT_EQ(b.get_state(), Checkmate);
}

TEST(Board, InsufficientMaterial) {
   Board b{ "4k3/8/8/8/8/8/3n4/4K3 w - - 0 1" };
   EXPECT_EQ(b.get_state(), Draw);
   EXPECT_EQ(b.get_draw_reason(), InsufficientMaterial);
}

TEST(Board, TakingTheLastPieceEndsTheGame) {
   Board b{ "4k3/8/8/8/8/8/3q4/4K3 w - - 0 1" };
   EXPECT_EQ(b.get_state(), Playing);
   EXPECT_EQ(b.make_move(E1, D2), NoErr);
   EXPECT_EQ(b.get_draw_reason(), InsufficientMaterial);
}

TEST(Board, InvalidFenLeavesTheBoardUntouched) {
   EXPECT_THROW(Board{ "8/8/8/8/8/8/8/8 w - - 0 1" }, FenError);
   Board b;
   ASSERT_EQ(b.make_move(E2, E4), NoErr);
   const std::string before = b.fen();
   EXPECT_THROW(b.load_fen("not a fen string"), FenError);
   EXPECT_EQ(b.fen(), before);
   EXPECT_EQ(b.move_history().size(), 1u);
   b.load_fen(standard_chess);
   EXPECT_EQ(b.get_state(), Playing);
   EXPECT_TRUE(b.move_history().empty());
}

TEST(Debug, Printing) {
   std::ostringstream os;
   print_board(os, Position{});
   EXPECT_NE(os.str().find("8  r n b q k b n r\n"), std::string::npos);
   EXPECT_NE(os.str().find(standard_chess), std::string::npos);
   os.str("");
   os << E4 << ' ' << NoSquare << ' ' << White;
   EXPECT_EQ(os.str(), "e4 No Square White");
   os.str("");
   print_bb(os, sqbb(A1) | sqbb(H8));
   EXPECT_EQ(os.str().substr(0, 9), ".......1\n");
   EXPECT_EQ(pt_to_str(Queen), "Queen");
   EXPECT_EQ(pt_to_str(NoType), "");
}

TEST(Debug, ScoresAreShownFromTheSideOfWhite) {
   EXPECT_EQ(describe_score(35, White), "+0.35");
   EXPECT_EQ(describe_score(35, Black), "-0.35");
   EXPECT_EQ(describe_score(-1205, Black), "+12.05");
   EXPECT_EQ(describe_score(-7, White), "-0.07");
   EXPECT_EQ(describe_score(0, Black), "+0.00");
   EXPECT_EQ(describe_score(mate_score - 5, White), "white mates in 3");
   EXPECT_EQ(describe_score(mate_score - 5, Black), "black mates in 3");
   EXPECT_EQ(describe_score(-mate_score + 4, White), "black mates in 2");
   EXPECT_EQ(describe_score(-mate_score + 4, Black), "white mates in 2");
}
