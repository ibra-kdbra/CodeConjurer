/*
This was made by ibra-kdbra 
https://github.com/ibra-kdbra
I'm trying to build this with all programming languages I konw.
*/

#include "bitboard.hpp"

namespace Chess
{

// Found by trying random sparse numbers until each of them maps every set of
// blockers to a slot without destructive collision. The tests verify them.
static constexpr std::array<Bitboard, 64> rook_magics {
   0x1080004008801020ull, 0x0840092002C03000ull, 0x1900200010400900ull, 0x0880100008000480ull,
   0x4200100420080200ull, 0x8100020100080400ull, 0x0200040110886200ull, 0x0200008040220411ull,
   0x0404800084400220ull, 0x0000401000402000ull, 0x0086001081220440ull, 0x0408800800100280ull,
   0x000A001201040820ull, 0x8848800200840080ull, 0x4001000100040200ull, 0x0442000102105084ull,
   0x9080010020804100ull, 0x0040404000201009ull, 0x0000808010002009ull, 0x2200090021D00100ull,
   0x0008008008040080ull, 0x0004004002010040ull, 0x0011040008015042ull, 0x00000A0001768104ull,
   0x0000800080204009ull, 0x2010004140002001ull, 0x9800200280100080ull, 0x1000100080080080ull,
   0x0442000A00049020ull, 0x2100040080020080ull, 0x0800120400900148ull, 0x0010040A00128541ull,
   0x2800804000800030ull, 0x1010002000400041ull, 0x4000200011004100ull, 0x0610008410800800ull,
   0x0400802402800800ull, 0xC100020080800400ull, 0x0002000802000401ull, 0x0182085882000401ull,
   0x0220204000808000ull, 0x2860100040024022ull, 0x0001002004110040ull, 0x99101042000A0020ull,
   0x0004080004008080ull, 0x0010040002008080ull, 0x2012004881020004ull, 0x8300842444820011ull,
   0x0088403882010200ull, 0x0820400080210100ull, 0x0110910040A00300ull, 0x0801100280080480ull,
   0x0242009008200600ull, 0x1002000489500200ull, 0x0040800200010080ull, 0x0091800041000080ull,
   0x0000209300488001ull, 0x04C1002414824001ull, 0x020020000B001041ull, 0x7000100004200901ull,
   0x8002002004100802ull, 0x30010002084C0007ull, 0x0888221800813004ull, 0x4000002840840112ull,
};
static constexpr std::array<Bitboard, 64> bishop_magics {
   0xA010041108003100ull, 0x006082020A002900ull, 0x6810010619200000ull, 0x08281A0520000408ull,
   0x0001104001000400ull, 0x0018901008048400ull, 0x00040A0210245280ull, 0x000200210808A402ull,
   0x9140048410821200ull, 0x0800091010820041ull, 0x20504804832202C0ull, 0x0100091401081000ull,
   0x8021011140000012ull, 0x0810020804450400ull, 0x208B0542109008A2ull, 0x0080084A08040204ull,
   0x0040E2A80811244Cull, 0x2505022008008108ull, 0x0430220100420040ull, 0x010A040420220040ull,
   0x1105000290400000ull, 0x0093001200822120ull, 0x4000A62048043004ull, 0x280120048A015004ull,
   0x006090002A020814ull, 0x44042000240800D0ull, 0x01102800040A4400ull, 0x1004080080220040ull,
   0x0001001011004024ull, 0x0010044000805040ull, 0x0914041200820100ull, 0x0004821012821480ull,
   0x0024040500C05021ull, 0x0088611002080200ull, 0x0116080A00040020ull, 0x4000020080080080ull,
   0x2450450140840040ull, 0x0000880201484100ull, 0x0222020404020092ull, 0x8081110600002E00ull,
   0x2842101105000801ull, 0x1100809008001025ull, 0x00020202221C0400ull, 0x0422014022009020ull,
   0x0210046102100C00ull, 0xC004008082029102ull, 0x00AA461801101200ull, 0x0404080080201108ull,
   0x020542108C205002ull, 0x0410544804100100ull, 0x0040910841100000ull, 0x0400200042021100ull,
   0x00004204850400C0ull, 0x0200100410A42102ull, 0x1040020801210102ull, 0x0805040410420000ull,
   0x2884804130100200ull, 0x800C262201242000ull, 0x1058000194108800ull, 0x0014221054420204ull,
   0x0104000012A02200ull, 0x0200881003300100ull, 0x0140400202840100ull, 0x0402020801010201ull,
};

// Sum over all the squares of 2^(number of relevant blockers)
static constexpr size_t rook_table_size   = 102400;
static constexpr size_t bishop_table_size = 5248;

static std::array<Bitboard, rook_table_size + bishop_table_size> slider_attacks;
AttackTables attack_tables;

static Bitboard step(Square sq, int file_diff, int rank_diff) {
   const int file = get_file(sq) + file_diff;
   const int rank = get_rank(sq) + rank_diff;
   if (file < 0 || file > 7 || rank < 0 || rank > 7) return 0;
   return sqbb(make_square(file, rank));
}

Bitboard slow_sliding_attacks(Square sq, PieceType pt, Bitboard occ) {
   static constexpr int directions[2][4][2] = {
      { { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 } },   // Rook
      { { 1, 1 }, { -1, 1 }, { 1, -1 }, { -1, -1 } }, // Bishop
   };
   Bitboard res = 0;
   for (const auto& d: directions[pt == Bishop]) {
      for (int i = 1; i < 8; ++i) {
         const Bitboard target = step(sq, i * d[0], i * d[1]);
         res |= target;
         if (!target || target & occ) break;
      }
   }
   return res;
}

static Bitboard* fill_magic(Magic& m, Square sq, PieceType pt, Bitboard magic, Bitboard* table) {
   // A piece on the edge of the board blocks nothing, unless the slider is on that edge
   const Bitboard edges = ((rank_bb(rank1) | rank_bb(rank8)) & ~rank_bb(sq))
                        | ((file_bb(fileA) | file_bb(fileH)) & ~file_bb(sq));
   m.mask    = slow_sliding_attacks(sq, pt, 0) & ~edges;
   m.magic   = magic;
   m.shift   = 64 - popcnt(m.mask);
   m.attacks = table;

   // Go through all the subsets of the mask (Carry-Rippler trick)
   Bitboard occ = 0;
   do {
      table[(occ * magic) >> m.shift] = slow_sliding_attacks(sq, pt, occ);
      occ = (occ - m.mask) & m.mask;
   } while (occ);
   return table + (1ull << popcnt(m.mask));
}

bool fill_attack_tables() {
   Bitboard* table = slider_attacks.data();
   for (Square sq = A1; sq <= H8; ++sq) {
      table = fill_magic(attack_tables.rook[sq], sq, Rook, rook_magics[sq], table);
   }
   for (Square sq = A1; sq <= H8; ++sq) {
      table = fill_magic(attack_tables.bishop[sq], sq, Bishop, bishop_magics[sq], table);
   }
   assert(table == slider_attacks.data() + slider_attacks.size());

   for (Square sq = A1; sq <= H8; ++sq) {
      attack_tables.pawn[White][sq] = pawns_attacks_bb(White, sqbb(sq));
      attack_tables.pawn[Black][sq] = pawns_attacks_bb(Black, sqbb(sq));
      attack_tables.king[sq] = 0;
      attack_tables.knight[sq] = 0;
      for (int x = -2; x <= 2; ++x) {
         for (int y = -2; y <= 2; ++y) {
            if (x*x + y*y == 5) attack_tables.knight[sq] |= step(sq, x, y);
            if (x*x + y*y == 1 || x*x + y*y == 2) attack_tables.king[sq] |= step(sq, x, y);
         }
      }
   }

   for (Square sq1 = A1; sq1 <= H8; ++sq1) {
      for (Square sq2 = A1; sq2 <= H8; ++sq2) {
         attack_tables.between[sq1][sq2] = sqbb(sq2);
         attack_tables.line[sq1][sq2] = 0;
         if (sq1 == sq2) continue;
         for (auto pt: { Rook, Bishop }) {
            if (!(slow_sliding_attacks(sq1, pt, 0) & sqbb(sq2))) continue;
            attack_tables.between[sq1][sq2] |= slow_sliding_attacks(sq1, pt, sqbb(sq2)) & slow_sliding_attacks(sq2, pt, sqbb(sq1));
            attack_tables.line[sq1][sq2] = (slow_sliding_attacks(sq1, pt, 0) & slow_sliding_attacks(sq2, pt, 0)) | sqbb(sq1) | sqbb(sq2);
         }
      }
   }
   return true;
}

} // namespace Chess
