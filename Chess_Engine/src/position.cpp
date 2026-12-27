#include "position.hpp"

#include <algorithm>
#include <sstream>

#include "move_gen.hpp"
#include "psqt.hpp"
#include "zobrist.hpp"

using std::string;

namespace Chess
{

using Zobrist::keys;

// Castling rights lost when a piece leaves or reaches a square
static constexpr std::array<CastlingRights, 64> make_lost_rights() {
   std::array<CastlingRights, 64> res{};
   res[A1] = White_OOO;
   res[E1] = WhiteCastling;
   res[H1] = White_OO;
   res[A8] = Black_OOO;
   res[E8] = BlackCastling;
   res[H8] = Black_OO;
   return res;
}
static constexpr std::array<CastlingRights, 64> lost_rights = make_lost_rights();

// Rough values, as expected in static exchange evaluation (ordered as PieceType)
static constexpr std::array<int, 8> see_value { 320, 330, 500, 950, 0, 100, 0, 0 };

static constexpr char piece_chars[] = "NBRQKPnbrqkp";

Position::Position() : Position(standard_chess) {}

Position::Position(const string& fen) {
   // Enough for most games and any search without a reallocation
   states_.reserve(512);
   states_.emplace_back();
   load(fen);
}

static int parse_clock(const string& str, const char* name) {
   if (str.empty() || str.size() > 4 || str.find_first_not_of("0123456789") != string::npos) {
      throw FenError{ string("the ") + name + " must be a number from 0 to 9999" };
   }
   return std::stoi(str);
}

void Position::load(const string& fen) {
   // Longer than any valid string, no need to look further
   if (fen.size() > 256) throw FenError{ "the string is too long" };

   std::istringstream stream{ fen };
   std::vector<string> fields;
   for (string field; stream >> field; ) fields.push_back(field);
   if (fields.size() < 4 || fields.size() > 6) {
      throw FenError{ "expected 4 to 6 fields, got " + std::to_string(fields.size()) };
   }

   // Pieces
   on_square_.fill(invalid_index);
   State& st = states_.back();
   int file = 0;
   int rank = 7;
   for (const char c: fields[0]) {
      if (c == '/') {
         if (file != 8) throw FenError{ "rank " + std::to_string(rank + 1) + " doesn't have 8 squares" };
         if (rank == 0) throw FenError{ "more than 8 ranks" };
         file = 0;
         --rank;
      }
      else if (c >= '1' && c <= '8') {
         file += c - '0';
      }
      else {
         const char* p = std::find(piece_chars, piece_chars + 12, c);
         if (p == piece_chars + 12) throw FenError{ "invalid character in the piece placement" };
         if (file < 8) put_piece(PieceBBIndex(p - piece_chars), make_square(file, rank));
         ++file;
      }
      if (file > 8) throw FenError{ "rank " + std::to_string(rank + 1) + " has more than 8 squares" };
   }
   if (rank != 0 || file != 8) throw FenError{ "the piece placement is incomplete" };

   for (auto c: { White, Black }) {
      const string name = c == White ? "white" : "black";
      const int pawns = popcnt(pieces(c, Pawn));
      if (popcnt(pieces(c, King)) != 1) throw FenError{ name + " must have exactly one king" };
      if (pawns > 8) throw FenError{ name + " has more than 8 pawns" };
      const int promoted = std::max(0, popcnt(pieces(c, Knight)) - 2)
                         + std::max(0, popcnt(pieces(c, Bishop)) - 2)
                         + std::max(0, popcnt(pieces(c, Rook))   - 2)
                         + std::max(0, popcnt(pieces(c, Queen))  - 1);
      if (promoted > 8 - pawns) throw FenError{ name + " has too many pieces" };
   }
   if (pieces(Pawn) & (rank_bb(rank1) | rank_bb(rank8))) {
      throw FenError{ "pawns can't be on the first or the last rank" };
   }

   // Side to move
   if (fields[1] == "w") color_to_play_ = White;
   else if (fields[1] == "b") color_to_play_ = Black;
   else throw FenError{ "the side to move must be 'w' or 'b'" };

   const PieceColor us = color_to_play_;
   if (is_attacked(king_square(~us), us, pieces())) {
      throw FenError{ string("it is ") + (us == White ? "white" : "black") + "'s turn, but the enemy king is in check" };
   }

   // Castling rights
   if (fields[2] != "-") {
      struct Castle { char c; CastlingRights right; Square king; Square rook; };
      static constexpr Castle castles[] = {
         { 'K', White_OO, E1, H1 }, { 'Q', White_OOO, E1, A1 },
         { 'k', Black_OO, E8, H8 }, { 'q', Black_OOO, E8, A8 },
      };
      CastlingRights seen = NoCastling;
      for (const char c: fields[2]) {
         const auto* castle = std::find_if(std::begin(castles), std::end(castles), [&](const Castle& x){ return x.c == c; });
         if (castle == std::end(castles) || seen & castle->right) {
            throw FenError{ "castling rights must be '-' or a combination of 'KQkq'" };
         }
         seen |= castle->right;
         const PieceColor color = castle->right & WhiteCastling ? White : Black;
         if (piece_on(castle->king) == piece_index(color, King) && piece_on(castle->rook) == piece_index(color, Rook)) {
            st.castling_rights |= castle->right;
         }
      }
   }

   // En passant (uppercase was accepted by the previous versions)
   if (fields[3] != "-") {
      const string& ep = fields[3];
      const int ep_file = (ep[0] | 32) - 'a';
      if (ep.size() != 2 || ep_file < 0 || ep_file > 7 || (ep[1] != '3' && ep[1] != '6')) {
         throw FenError{ "the en passant square must be '-' or a square of the third or sixth rank" };
      }
      const Square sq = make_square(ep_file, ep[1] - '1');
      if (relative_rank(us, sq) == rank6
         && piece_on(sq) == invalid_index
         && piece_on(sq + 8 * pawn_direction(us)) == invalid_index
         && piece_on(sq - 8 * pawn_direction(us)) == piece_index(~us, Pawn)
         && has_legal_enpassant(sq, us)
      ) {
         st.enpassant_square = sq;
      }
   }

   // Clocks
   if (fields.size() > 4) st.fifty_move_counter = parse_clock(fields[4], "fifty move counter");
   // Some programs write 0, there is no reason to refuse it
   if (fields.size() > 5) fullmove_number_ = std::max(1, parse_clock(fields[5], "move number"));

   st.checkers = attackers_to(king_square(us), pieces()) & pieces(~us);
   st.key = compute_key();
   st.pawn_key = compute_pawn_key();
   st.psq = compute_piece_square_score();
   st.phase = compute_phase();
}

string Position::fen() const {
   std::ostringstream res;
   for (int rank = 7; rank >= 0; --rank) {
      int empty = 0;
      for (int file = 0; file < 8; ++file) {
         const PieceBBIndex piece = piece_on(make_square(file, rank));
         if (piece == invalid_index) {
            ++empty;
            continue;
         }
         if (empty) res << empty;
         empty = 0;
         res << piece_chars[piece];
      }
      if (empty) res << empty;
      if (rank) res << '/';
   }
   res << (color_to_play_ == White ? " w " : " b ");

   const CastlingRights cr = castling_rights();
   if (cr & White_OO)  res << 'K';
   if (cr & White_OOO) res << 'Q';
   if (cr & Black_OO)  res << 'k';
   if (cr & Black_OOO) res << 'q';
   if (!cr) res << '-';

   const Square ep = enpassant_square();
   if (ep == NoSquare) res << " -";
   else res << ' ' << char('a' + get_file(ep)) << char('1' + get_rank(ep));
   res << ' ' << fifty_move_counter() << ' ' << fullmove_number_;
   return res.str();
}

void Position::put_piece(PieceBBIndex piece, Square sq) {
   by_piece_[piece] |= 1ull << sq;
   by_color_[color_of(piece)] |= 1ull << sq;
   on_square_[sq] = piece;
}

void Position::remove_piece(Square sq) {
   const PieceBBIndex piece = on_square_[sq];
   by_piece_[piece] ^= 1ull << sq;
   by_color_[color_of(piece)] ^= 1ull << sq;
   on_square_[sq] = invalid_index;
}

void Position::move_piece(Square from, Square to) {
   const PieceBBIndex piece = on_square_[from];
   const Bitboard both = 1ull << from | 1ull << to;
   by_piece_[piece] ^= both;
   by_color_[color_of(piece)] ^= both;
   on_square_[from] = invalid_index;
   on_square_[to] = piece;
}

Bitboard Position::attackers_to(Square sq, Bitboard occ) const {
   return (pawn_attacks(Black, sq) & pieces(White, Pawn))
        | (pawn_attacks(White, sq) & pieces(Black, Pawn))
        | (knight_attacks(sq) & pieces(Knight))
        | (king_attacks(sq) & pieces(King))
        | (rook_attacks(sq, occ) & (pieces(Rook) | pieces(Queen)))
        | (bishop_attacks(sq, occ) & (pieces(Bishop) | pieces(Queen)));
}

bool Position::is_attacked(Square sq, PieceColor by, Bitboard occ) const {
   return pawn_attacks(~by, sq) & pieces(by, Pawn)
       || knight_attacks(sq) & pieces(by, Knight)
       || king_attacks(sq) & pieces(by, King)
       || rook_attacks(sq, occ) & (pieces(by, Rook) | pieces(by, Queen))
       || bishop_attacks(sq, occ) & (pieces(by, Bishop) | pieces(by, Queen));
}

Bitboard Position::pinned() const {
   const PieceColor us = color_to_play_;
   const Square king = king_square(us);
   // Sliders that would attack the king if our pieces weren't there
   Bitboard snipers = pieces(~us) & (
      (rook_attacks(king, pieces(~us)) & (pieces(Rook) | pieces(Queen)))
    | (bishop_attacks(king, pieces(~us)) & (pieces(Bishop) | pieces(Queen)))
   );
   Bitboard res = 0;
   while (snipers) {
      const Bitboard blockers = between_bb(king, pop_lsb(snipers)) & pieces(us);
      if (!more_than_one(blockers)) res |= blockers;
   }
   return res;
}

bool Position::has_legal_enpassant(Square ep, PieceColor by) const {
   const Square taken = ep - 8 * pawn_direction(by);
   const Square king = king_square(by);
   Bitboard candidates = pawn_attacks(~by, ep) & pieces(by, Pawn);
   while (candidates) {
      // Two pawns leave their squares at once, so pins aren't enough to tell
      const Bitboard occ = (pieces() ^ sqbb(pop_lsb(candidates)) ^ sqbb(taken)) | sqbb(ep);
      if (!(attackers_to(king, occ) & pieces(~by) & ~sqbb(taken))) return true;
   }
   return false;
}

CheckInfo Position::check_info() const {
   const PieceColor us = color_to_play_;
   const Square king = king_square(~us);
   CheckInfo info;
   info.enemy_king = king;
   for (auto pt: { Knight, Bishop, Rook, Queen }) info.squares[pt] = piece_attacks(pt, king, pieces());
   info.squares[Pawn] = pawn_attacks(~us, king);

   // Unlike a pin, the slider and the blocker have the same color: look for the
   // sliders with an x-ray through the first pieces met
   const Bitboard rook_blockers = rook_attacks(king, pieces()) & pieces(us);
   const Bitboard bishop_blockers = bishop_attacks(king, pieces()) & pieces(us);
   Bitboard snipers = pieces(us) & (
      ((rook_attacks(king, pieces() ^ rook_blockers) & ~info.squares[Rook]) & (pieces(Rook) | pieces(Queen)))
    | ((bishop_attacks(king, pieces() ^ bishop_blockers) & ~info.squares[Bishop]) & (pieces(Bishop) | pieces(Queen)))
   );
   while (snipers) {
      const Square sniper = pop_lsb(snipers);
      info.discoverers |= between_bb(king, sniper) & ~sqbb(sniper) & pieces(us);
   }
   return info;
}

bool Position::gives_check(Move m, const CheckInfo& info) const {
   const PieceColor us = color_to_play_;
   const Square king = info.enemy_king;
   const Square from = m.from();
   const Square to = m.to();
   if (m.type() == Normal) {
      return info.squares[type_of(piece_on(from))] & sqbb(to)
          || (info.discoverers & sqbb(from) && !(line_bb(king, from) & sqbb(to)));
   }

   // Several squares change at once, look at the resulting position
   Bitboard occ = (pieces() ^ sqbb(from)) | sqbb(to);
   PieceType pt = Pawn;
   Square attacker = to;
   if (m.type() == Promotion) pt = m.promotion();
   else if (m.type() == En_passant) occ ^= sqbb(to - 8 * pawn_direction(us));
   else {
      const Square rook_from = to > from ? to + 1 : to - 2;
      attacker = to > from ? to - 1 : to + 1;
      occ ^= sqbb(rook_from) | sqbb(attacker);
      pt = Rook;
   }
   const Bitboard attacks = pt == Pawn ? pawn_attacks(us, attacker) : piece_attacks(pt, attacker, occ);
   if (attacks & sqbb(king)) return true;
   // Discovered checks: a slider that sees the king through the squares left empty
   const Bitboard others = pieces(us) & occ & ~sqbb(to);
   return (rook_attacks(king, occ) & others & (pieces(Rook) | pieces(Queen)))
       || (bishop_attacks(king, occ) & others & (pieces(Bishop) | pieces(Queen)));
}

bool Position::see_ge(Move m, int threshold) const {
   // Castling can't win or lose anything
   if (m.type() == Castling) return threshold <= 0;

   const Square from = m.from();
   const Square to = m.to();
   int gain = see_value[type_of(piece_on(to))];
   int on_target = see_value[type_of(piece_on(from))];
   Bitboard occ = pieces() ^ sqbb(from);
   if (m.type() == En_passant) {
      gain = see_value[Pawn];
      occ ^= sqbb(to - 8 * pawn_direction(color_to_play_));
   }
   else if (m.type() == Promotion) {
      on_target = see_value[m.promotion()];
      gain += on_target - see_value[Pawn];
   }

   // Not enough even if the piece isn't taken back
   int balance = gain - threshold;
   if (balance < 0) return false;
   // Enough even if the piece is lost for nothing
   balance -= on_target;
   if (balance >= 0) return true;

   const Bitboard rooks = pieces(Rook) | pieces(Queen);
   const Bitboard bishops = pieces(Bishop) | pieces(Queen);
   occ &= ~sqbb(to);
   Bitboard attackers = attackers_to(to, occ | sqbb(to));
   PieceColor side = ~color_to_play_;
   while (true) {
      attackers &= occ;
      const Bitboard mine = attackers & pieces(side);
      if (!mine) break;

      // Capture with the least valuable piece
      PieceType pt = King;
      for (auto candidate: { Pawn, Knight, Bishop, Rook, Queen }) {
         if (mine & pieces(side, candidate)) {
            pt = candidate;
            break;
         }
      }
      // The king can't capture a protected piece
      if (pt == King && attackers & pieces(~side)) break;

      side = ~side;
      // `balance` is negative for the side that has just been captured
      balance = -balance - 1 - see_value[pt];
      if (balance >= 0) break;

      occ ^= sqbb(lsb(mine & pieces(~side, pt)));
      // Sliders hidden behind the one that moved
      if (pt == Pawn || pt == Bishop || pt == Queen) attackers |= bishop_attacks(to, occ) & bishops;
      if (pt == Rook || pt == Queen) attackers |= rook_attacks(to, occ) & rooks;
   }
   // The side that has nothing left to capture with loses the exchange
   return side != color_to_play_;
}

void Position::make(Move m) {
   const PieceColor us = color_to_play_;
   const PieceColor them = ~us;
   const Square from = m.from();
   const Square to = m.to();
   const PieceBBIndex piece = on_square_[from];
   const PieceType pt = type_of(piece);
   assert(piece != invalid_index && color_of(piece) == us);

   State st = states_.back();
   st.move = m;
   st.captured = invalid_index;
   ++st.fifty_move_counter;
   ++st.plies_from_null;
   st.key ^= keys.side_to_move;
   if (st.enpassant_square != NoSquare) {
      st.key ^= keys.enpassant[get_file(st.enpassant_square)];
      st.enpassant_square = NoSquare;
   }

   if (m.type() == Castling) {
      const Square rook_from = to > from ? to + 1 : to - 2;
      const Square rook_to   = to > from ? to - 1 : to + 1;
      const PieceBBIndex rook = piece_index(us, Rook);
      move_piece(rook_from, rook_to);
      st.key ^= keys.psq[rook][rook_from] ^ keys.psq[rook][rook_to];
      st.psq += piece_square_table[rook][rook_to] - piece_square_table[rook][rook_from];
   }
   else {
      const Square taken_sq = m.type() == En_passant ? to - 8 * pawn_direction(us) : to;
      const PieceBBIndex taken = on_square_[taken_sq];
      if (taken != invalid_index) {
         st.captured = taken;
         st.fifty_move_counter = 0;
         st.key ^= keys.psq[taken][taken_sq];
         if (type_of(taken) == Pawn) st.pawn_key ^= keys.psq[taken][taken_sq];
         st.psq -= piece_square_table[taken][taken_sq];
         st.phase -= phase_weight[type_of(taken)];
         remove_piece(taken_sq);
      }
   }

   move_piece(from, to);
   st.key ^= keys.psq[piece][from] ^ keys.psq[piece][to];
   st.psq += piece_square_table[piece][to] - piece_square_table[piece][from];

   if (pt == Pawn) {
      st.fifty_move_counter = 0;
      st.pawn_key ^= keys.psq[piece][from] ^ keys.psq[piece][to];
      if (m.type() == Promotion) {
         const PieceBBIndex promoted = piece_index(us, m.promotion());
         remove_piece(to);
         put_piece(promoted, to);
         st.key ^= keys.psq[piece][to] ^ keys.psq[promoted][to];
         st.pawn_key ^= keys.psq[piece][to];
         st.psq += piece_square_table[promoted][to] - piece_square_table[piece][to];
         st.phase += phase_weight[m.promotion()];
      }
   }

   const CastlingRights lost = st.castling_rights & (lost_rights[from] | lost_rights[to]);
   if (lost) {
      st.key ^= keys.castling_rights[st.castling_rights];
      st.castling_rights ^= lost;
      st.key ^= keys.castling_rights[st.castling_rights];
   }

   // Two positions are the same only if the same moves are possible, that's why
   // the en passant square is forgotten if nothing can be captured there
   if (pt == Pawn && (from ^ to) == 16) {
      const Square ep = from + 8 * pawn_direction(us);
      if (pawn_attacks(us, ep) & pieces(them, Pawn) && has_legal_enpassant(ep, them)) {
         st.enpassant_square = ep;
         st.key ^= keys.enpassant[get_file(ep)];
      }
   }

   color_to_play_ = them;
   if (us == Black) ++fullmove_number_;
   st.checkers = attackers_to(king_square(them), pieces()) & pieces(us);
   states_.push_back(st);
}

void Position::unmake() {
   assert(states_.size() > 1);
   const Move m = states_.back().move;
   const PieceBBIndex captured = states_.back().captured;
   states_.pop_back();

   color_to_play_ = ~color_to_play_;
   const PieceColor us = color_to_play_;
   if (us == Black) --fullmove_number_;
   const Square from = m.from();
   const Square to = m.to();

   if (m.type() == Promotion) {
      remove_piece(to);
      put_piece(piece_index(us, Pawn), to);
   }
   move_piece(to, from);
   if (m.type() == Castling) {
      if (to > from) move_piece(to - 1, to + 1);
      else move_piece(to + 1, to - 2);
   }
   else if (captured != invalid_index) {
      put_piece(captured, m.type() == En_passant ? to - 8 * pawn_direction(us) : to);
   }
}

void Position::make_null() {
   assert(!in_check());
   State st = states_.back();
   st.move = Move{};
   st.captured = invalid_index;
   ++st.fifty_move_counter;
   st.plies_from_null = 0;
   st.key ^= keys.side_to_move;
   if (st.enpassant_square != NoSquare) {
      st.key ^= keys.enpassant[get_file(st.enpassant_square)];
      st.enpassant_square = NoSquare;
   }
   if (color_to_play_ == Black) ++fullmove_number_;
   color_to_play_ = ~color_to_play_;
   states_.push_back(st);
}

void Position::unmake_null() {
   assert(states_.size() > 1 && !states_.back().move);
   states_.pop_back();
   color_to_play_ = ~color_to_play_;
   if (color_to_play_ == Black) --fullmove_number_;
}

int Position::count_repetitions() const {
   const int last = int(states_.size()) - 1;
   const int window = std::min({ state().fifty_move_counter, state().plies_from_null, last });
   int res = 0;
   // The same player must be to move, and coming back takes at least two moves
   for (int i = 4; i <= window; i += 2) {
      if (states_[last - i].key == state().key) ++res;
   }
   return res;
}

bool Position::is_repetition(int ply) const {
   const int last = int(states_.size()) - 1;
   const int window = std::min({ state().fifty_move_counter, state().plies_from_null, last });
   int count = 0;
   for (int i = 4; i <= window; i += 2) {
      if (states_[last - i].key == state().key && (i < ply || ++count == 2)) return true;
   }
   return false;
}

bool Position::is_insufficient_material() const {
   if (pieces(Pawn) | pieces(Rook) | pieces(Queen)) return false;
   if (popcnt(pieces()) <= 3) return true;
   if (pieces(Knight)) return false;
   // Only bishops: nobody can win if they are all on squares of the same color
   constexpr Bitboard dark_squares = 0xAA55AA55AA55AA55ull;
   const Bitboard bishops = pieces(Bishop);
   return !(bishops & dark_squares) || !(bishops & ~dark_squares);
}

Key Position::compute_key() const {
   Key k = color_to_play_ == Black ? keys.side_to_move : 0;
   if (enpassant_square() != NoSquare) k ^= keys.enpassant[get_file(enpassant_square())];
   k ^= keys.castling_rights[castling_rights()];
   for (Bitboard bb = pieces(); bb; ) {
      const Square sq = pop_lsb(bb);
      k ^= keys.psq[piece_on(sq)][sq];
   }
   return k;
}

Key Position::compute_pawn_key() const {
   Key k = 0;
   for (Bitboard bb = pieces(Pawn); bb; ) {
      const Square sq = pop_lsb(bb);
      k ^= keys.psq[piece_on(sq)][sq];
   }
   return k;
}

Score Position::compute_piece_square_score() const {
   Score res{};
   for (Bitboard bb = pieces(); bb; ) {
      const Square sq = pop_lsb(bb);
      res += piece_square_table[piece_on(sq)][sq];
   }
   return res;
}

int Position::compute_phase() const {
   int res = 0;
   for (auto pt: { Knight, Bishop, Rook, Queen }) res += phase_weight[pt] * popcnt(pieces(pt));
   return res;
}

string move_to_string(Move m) {
   // What the UCI protocol uses when there is no move
   if (!m) return "0000";
   string res;
   for (const Square sq: { m.from(), m.to() }) {
      res += char('a' + get_file(sq));
      res += char('1' + get_rank(sq));
   }
   if (m.type() == Promotion) res += "nbrq"[m.promotion()];
   return res;
}

Move move_from_string(const Position& pos, const string& str) {
   MoveList moves;
   generate_legal_moves(pos, moves);
   for (const Move m: moves) if (move_to_string(m) == str) return m;
   return Move{};
}

} // namespace Chess
