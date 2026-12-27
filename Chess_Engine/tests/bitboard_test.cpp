#include <gtest/gtest.h>

#include "bitboard.hpp"

using namespace Chess;

// Each set of relevant blockers, plus random ones that must be ignored
TEST(Bitboard, MagicAttacksMatchTheSlowOnes) {
   uint64_t noise = 0x9E3779B97F4A7C15ull;
   for (Square sq = A1; sq <= H8; ++sq) {
      for (auto pt: { Rook, Bishop }) {
         const Magic& magic = pt == Rook ? attack_tables.rook[sq] : attack_tables.bishop[sq];
         Bitboard subset = 0;
         do {
            noise = noise * 6364136223846793005ull + 1442695040888963407ull;
            const Bitboard occ = subset | (noise & ~magic.mask);
            ASSERT_EQ(piece_attacks(pt, sq, occ), slow_sliding_attacks(sq, pt, occ))
               << "square " << sq << ", occupied " << occ;
            subset = (subset - magic.mask) & magic.mask;
         } while (subset);
      }
   }
}

TEST(Bitboard, CountsAndScans) {
   EXPECT_EQ(popcnt(0), 0);
   EXPECT_EQ(popcnt(~0ull), 64);
   for (Square sq = A1; sq <= H8; ++sq) {
      EXPECT_EQ(popcnt(sqbb(sq)), 1);
      EXPECT_EQ(popcnt(sqbb(sq) - 1), int(sq));
      EXPECT_EQ(lsb(~0ull << sq), sq);
      EXPECT_EQ(more_than_one(sqbb(sq)), false);
      EXPECT_EQ(more_than_one(sqbb(sq) | 1), sq != A1);
   }
   Bitboard bb = sqbb(C3) | sqbb(H8);
   EXPECT_EQ(pop_lsb(bb), C3);
   EXPECT_EQ(pop_lsb(bb), H8);
   EXPECT_EQ(bb, 0u);
}

TEST(Bitboard, KnownAttacks) {
   EXPECT_EQ(knight_attacks(A1), sqbb(B3) | sqbb(C2));
   EXPECT_EQ(knight_attacks(H8), sqbb(G6) | sqbb(F7));
   EXPECT_EQ(popcnt(knight_attacks(D4)), 8);
   EXPECT_EQ(king_attacks(A8), sqbb(A7) | sqbb(B7) | sqbb(B8));
   EXPECT_EQ(popcnt(king_attacks(E4)), 8);
   EXPECT_EQ(pawn_attacks(White, A2), sqbb(B3));
   EXPECT_EQ(pawn_attacks(Black, H7), sqbb(G6));
   EXPECT_EQ(pawn_attacks(Black, D4), sqbb(C3) | sqbb(E3));
   EXPECT_EQ(rook_attacks(A1, sqbb(A3) | sqbb(C1)), sqbb(A2) | sqbb(A3) | sqbb(B1) | sqbb(C1));
}

TEST(Bitboard, LinesAndSquaresBetween) {
   EXPECT_EQ(between_bb(A1, D4), sqbb(B2) | sqbb(C3) | sqbb(D4));
   EXPECT_EQ(between_bb(H1, E1), sqbb(G1) | sqbb(F1) | sqbb(E1));
   EXPECT_EQ(between_bb(A1, B2), sqbb(B2));
   // Not aligned
   EXPECT_EQ(between_bb(A1, B3), sqbb(B3));
   EXPECT_EQ(line_bb(A1, H2), 0u);
   EXPECT_EQ(line_bb(C3, F3), rank_bb(rank3));
   EXPECT_EQ(line_bb(B7, B2), file_bb(fileB));
   EXPECT_EQ(popcnt(line_bb(B2, D4)), 8);
}
