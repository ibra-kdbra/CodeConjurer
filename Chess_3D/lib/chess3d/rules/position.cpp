#include "chess3d/rules/position.hpp"

#include <array>
#include <cstdlib>
#include <vector>

namespace chess {

namespace {

constexpr std::uint64_t nextRandom(std::uint64_t& state) {
    state += 0x9e3779b97f4a7c15ULL;
    std::uint64_t z = state;
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
    return z ^ (z >> 31);
}

struct Keys {
    std::uint64_t piece[2][6][64] = {};
    std::uint64_t castling[16] = {};
    std::uint64_t enPassantFile[8] = {};
    std::uint64_t blackToMove = 0;
};

constexpr Keys makeKeys() {
    Keys keys;
    std::uint64_t state = 0x3d3d3d;
    for (auto& color : keys.piece)
        for (auto& kind : color)
            for (auto& square : kind) square = nextRandom(state);
    for (auto& rights : keys.castling) rights = nextRandom(state);
    for (auto& file : keys.enPassantFile) file = nextRandom(state);
    keys.blackToMove = nextRandom(state);
    return keys;
}

constexpr Keys keys = makeKeys();

/// The rights that are lost when something leaves a square or arrives there. A capture of the rook is an arrival.
constexpr std::array<std::uint8_t, 64> makeRightsTouched() {
    std::array<std::uint8_t, 64> touched{};
    touched[makeSquare(4, 0)] = WhiteShort | WhiteLong;
    touched[makeSquare(7, 0)] = WhiteShort;
    touched[makeSquare(0, 0)] = WhiteLong;
    touched[makeSquare(4, 7)] = BlackShort | BlackLong;
    touched[makeSquare(7, 7)] = BlackShort;
    touched[makeSquare(0, 7)] = BlackLong;
    return touched;
}

constexpr std::array<std::uint8_t, 64> rightsTouched = makeRightsTouched();

std::vector<std::string_view> splitFields(std::string_view text) {
    std::vector<std::string_view> fields;
    std::size_t i = 0;
    while (i < text.size()) {
        while (i < text.size() && text[i] == ' ') ++i;
        const std::size_t start = i;
        while (i < text.size() && text[i] != ' ') ++i;
        if (i > start) fields.push_back(text.substr(start, i - start));
    }
    return fields;
}

/// Quotes a piece of the input for a message, without control characters.
std::string quoted(std::string_view text) {
    std::string result = "'";
    for (char c : text) result += (static_cast<unsigned char>(c) < 32 || static_cast<unsigned char>(c) == 127) ? '?' : c;
    return result + "'";
}

bool readCounter(std::string_view text, int& value) {
    if (text.empty()) return false;
    int result = 0;
    for (char c : text) {
        if (c < '0' || c > '9') return false;
        if (result <= Position::maximumCounter) result = result * 10 + (c - '0');
    }
    value = result;
    return result <= Position::maximumCounter;
}

}  // namespace

std::string squareName(Square s) {
    return {static_cast<char>('a' + fileOf(s)), static_cast<char>('1' + rankOf(s))};
}

Position::Position(Empty) {}

Position::Position() {
    static constexpr Kind backRank[8] = {Kind::Rook, Kind::Knight, Kind::Bishop, Kind::Queen,
                                         Kind::King, Kind::Bishop, Kind::Knight, Kind::Rook};
    for (int file = 0; file < 8; ++file) {
        put(makeSquare(file, 0), {backRank[file], Color::White});
        put(makeSquare(file, 1), {Kind::Pawn, Color::White});
        put(makeSquare(file, 6), {Kind::Pawn, Color::Black});
        put(makeSquare(file, 7), {backRank[file], Color::Black});
    }
    castling_ = WhiteShort | WhiteLong | BlackShort | BlackLong;
    key_ = computeKey();
}

void Position::put(Square s, Piece p) {
    board_[s] = p;
    kinds_[index(p.kind)] |= bit(s);
    colors_[index(p.color)] |= bit(s);
    key_ ^= keys.piece[index(p.color)][index(p.kind)][s];
}

void Position::remove(Square s) {
    const Piece p = board_[s];
    board_[s] = Piece{};
    kinds_[index(p.kind)] &= ~bit(s);
    colors_[index(p.color)] &= ~bit(s);
    key_ ^= keys.piece[index(p.color)][index(p.kind)][s];
}

std::uint64_t Position::computeKey() const {
    std::uint64_t key = keys.castling[castling_];
    for (Square s = 0; s < 64; ++s)
        if (board_[s]) key ^= keys.piece[index(board_[s].color)][index(board_[s].kind)][s];
    if (enPassant_ != noSquare) key ^= keys.enPassantFile[fileOf(enPassant_)];
    if (turn_ == Color::Black) key ^= keys.blackToMove;
    return key;
}

bool Position::repeats(const Position& other) const {
    if (key_ != other.key_ || turn_ != other.turn_ || castling_ != other.castling_ || enPassant_ != other.enPassant_) return false;
    for (int k = 0; k < 6; ++k)
        if (kinds_[k] != other.kinds_[k]) return false;
    return colors_[0] == other.colors_[0] && colors_[1] == other.colors_[1];
}

SquareSet Position::attackers(Square s, Color by, SquareSet occupied) const {
    const SquareSet queens = kinds_[index(Kind::Queen)];
    const SquareSet found = (geometry.pawn[index(opposite(by))][s] & kinds_[index(Kind::Pawn)]) |
                            (geometry.knight[s] & kinds_[index(Kind::Knight)]) | (geometry.king[s] & kinds_[index(Kind::King)]) |
                            (rookAttacks(s, occupied) & (kinds_[index(Kind::Rook)] | queens)) |
                            (bishopAttacks(s, occupied) & (kinds_[index(Kind::Bishop)] | queens));
    return found & colors_[index(by)];
}

bool Position::enPassantIsLegal(Square from, Square target, Color by) const {
    // Two pawns leave their squares at once, so the pin of a single piece does not say enough: look at the board after the capture.
    const Square captured = by == Color::White ? target - 8 : target + 8;
    const SquareSet after = (occupied() ^ bit(from) ^ bit(captured)) | bit(target);
    return (attackers(kingSquare(by), opposite(by), after) & ~bit(captured)) == 0;
}

void Position::setEnPassant(Square target) {
    if (enPassant_ != noSquare) key_ ^= keys.enPassantFile[fileOf(enPassant_)];
    enPassant_ = noSquare;
    if (target == noSquare) return;
    SquareSet candidates = geometry.pawn[index(opposite(turn_))][target] & pieces(turn_, Kind::Pawn);
    while (candidates) {
        if (enPassantIsLegal(popLowest(candidates), target, turn_)) {
            enPassant_ = static_cast<std::int8_t>(target);
            key_ ^= keys.enPassantFile[fileOf(target)];
            return;
        }
    }
}

void Position::generate(MoveList& list, bool noisyOnly) const {
    const Color us = turn_;
    const Color them = opposite(us);
    const SquareSet own = pieces(us);
    const SquareSet enemy = pieces(them);
    const SquareSet all = own | enemy;
    const SquareSet wanted = noisyOnly ? enemy : ~own;
    const Square king = kingSquare(us);

    SquareSet kingTargets = geometry.king[king] & wanted;
    while (kingTargets) {
        const Square to = popLowest(kingTargets);
        // The king does not hide the squares behind him from a line piece.
        if (!attackers(to, them, all ^ bit(king))) list.add({king, to});
    }

    const SquareSet checkers = attackers(king, them, all);
    if (count(checkers) > 1) return;
    // In check every other piece has to capture the attacker or step between.
    const SquareSet allowed = checkers ? checkers | geometry.between[king][lowest(checkers)] : ~SquareSet{0};

    const SquareSet pinned = pinnedPieces();
    const auto addFrom = [&](Square from, SquareSet targets) {
        targets &= wanted & allowed;
        if (pinned & bit(from)) targets &= geometry.line[king][from];
        while (targets) list.add({from, popLowest(targets)});
    };
    for (SquareSet set = pieces(us, Kind::Knight) & ~pinned; set;) {
        const Square from = popLowest(set);
        addFrom(from, geometry.knight[from]);
    }
    const SquareSet queens = kinds_[index(Kind::Queen)];
    for (SquareSet set = own & (kinds_[index(Kind::Bishop)] | queens); set;) {
        const Square from = popLowest(set);
        addFrom(from, bishopAttacks(from, all));
    }
    for (SquareSet set = own & (kinds_[index(Kind::Rook)] | queens); set;) {
        const Square from = popLowest(set);
        addFrom(from, rookAttacks(from, all));
    }

    const int forward = us == Color::White ? 8 : -8;
    const int lastRank = us == Color::White ? 7 : 0;
    const int startRank = us == Color::White ? 1 : 6;
    for (SquareSet set = pieces(us, Kind::Pawn); set;) {
        const Square from = popLowest(set);
        SquareSet targets = geometry.pawn[index(us)][from] & enemy;
        const Square step = from + forward;
        const bool promotes = rankOf(step) == lastRank;
        if (!(all & bit(step)) && (!noisyOnly || promotes)) {
            targets |= bit(step);
            if (rankOf(from) == startRank && !(all & bit(step + forward))) targets |= bit(step + forward);
        }
        targets &= allowed;
        if (pinned & bit(from)) targets &= geometry.line[king][from];
        while (targets) {
            const Square to = popLowest(targets);
            if (promotes) {
                for (Kind kind : {Kind::Queen, Kind::Rook, Kind::Bishop, Kind::Knight}) list.add({from, to, Move::Promotion, kind});
            } else {
                list.add({from, to});
            }
        }
    }
    if (enPassant_ != noSquare) {
        for (SquareSet set = geometry.pawn[index(them)][enPassant_] & pieces(us, Kind::Pawn); set;) {
            const Square from = popLowest(set);
            if (enPassantIsLegal(from, enPassant_, us)) list.add({from, enPassant_, Move::EnPassant});
        }
    }

    if (noisyOnly || checkers) return;
    const int home = us == Color::White ? 0 : 56;
    const auto free = [&](SquareSet squares) { return (all & squares) == 0; };
    const auto safe = [&](Square a, Square b) { return !attackers(a, them, all) && !attackers(b, them, all); };
    if ((castling_ & (us == Color::White ? WhiteShort : BlackShort)) && free(SquareSet{0x60} << home) && safe(home + 5, home + 6))
        list.add({home + 4, home + 6, Move::Castling});
    if ((castling_ & (us == Color::White ? WhiteLong : BlackLong)) && free(SquareSet{0x0e} << home) && safe(home + 3, home + 2))
        list.add({home + 4, home + 2, Move::Castling});
}

SquareSet Position::pinnedPieces() const {
    const Square king = kingSquare(turn_);
    const SquareSet own = pieces(turn_);
    const SquareSet enemy = pieces(opposite(turn_));
    const SquareSet queens = kinds_[index(Kind::Queen)];
    SquareSet snipers = ((rookAttacks(king, enemy) & (kinds_[index(Kind::Rook)] | queens)) |
                         (bishopAttacks(king, enemy) & (kinds_[index(Kind::Bishop)] | queens))) &
                        enemy;
    SquareSet pinned = 0;
    while (snipers) {
        const SquareSet blockers = geometry.between[king][popLowest(snipers)] & own;
        if (count(blockers) == 1) pinned |= blockers;
    }
    return pinned;
}

bool Position::hasLegalMove() const {
    // Nearly always some piece can simply step forward; only the rare rest needs the complete list.
    if (!inCheck()) {
        const SquareSet free = ~pinnedPieces();
        const SquareSet pawns = pieces(turn_, Kind::Pawn) & free;
        if ((turn_ == Color::White ? pawns << 8 : pawns >> 8) & ~occupied()) return true;
        for (SquareSet set = pieces(turn_, Kind::Knight) & free; set;)
            if (geometry.knight[popLowest(set)] & ~pieces(turn_)) return true;
    }
    MoveList list;
    generate(list, false);
    return !list.empty();
}

bool Position::isLegal(Move m) const {
    MoveList list;
    generate(list, false);
    return list.contains(m);
}

void Position::play(Move m) {
    const Square from = m.from();
    const Square to = m.to();
    const Piece moving = board_[from];
    const Color us = turn_;
    const int forward = us == Color::White ? 8 : -8;
    const bool capture = isCapture(m);

    remove(from);
    if (m.sort() == Move::EnPassant)
        remove(to - forward);
    else if (capture)
        remove(to);
    put(to, m.sort() == Move::Promotion ? Piece{m.promotion(), us} : moving);
    if (m.sort() == Move::Castling) {
        const bool isShort = to > from;
        remove(isShort ? to + 1 : to - 2);
        put(isShort ? to - 1 : to + 1, {Kind::Rook, us});
    }

    if (const std::uint8_t lost = castling_ & (rightsTouched[static_cast<std::size_t>(from)] | rightsTouched[static_cast<std::size_t>(to)])) {
        key_ ^= keys.castling[castling_];
        castling_ = static_cast<std::uint8_t>(castling_ & ~lost);
        key_ ^= keys.castling[castling_];
    }
    const bool irreversible = capture || moving.kind == Kind::Pawn;
    quiet_ = irreversible ? 0 : (quiet_ < maximumCounter ? quiet_ + 1 : quiet_);
    if (us == Color::Black && number_ < maximumCounter) ++number_;
    turn_ = opposite(us);
    key_ ^= keys.blackToMove;
    setEnPassant(moving.kind == Kind::Pawn && std::abs(to - from) == 16 ? from + forward : noSquare);
}

void Position::pass() {
    turn_ = opposite(turn_);
    key_ ^= keys.blackToMove;
    if (quiet_ < maximumCounter) ++quiet_;
    setEnPassant(noSquare);
}

bool Position::isDead() const {
    if (kinds_[index(Kind::Pawn)] | kinds_[index(Kind::Rook)] | kinds_[index(Kind::Queen)]) return false;
    const SquareSet bishops = kinds_[index(Kind::Bishop)];
    const SquareSet knights = kinds_[index(Kind::Knight)];
    if (knights) return count(knights | bishops) == 1;
    return (bishops & lightSquares) == 0 || (bishops & ~lightSquares) == 0;
}

std::string Position::fen() const {
    std::string text;
    for (int rank = 7; rank >= 0; --rank) {
        int empty = 0;
        for (int file = 0; file < 8; ++file) {
            const Piece p = board_[makeSquare(file, rank)];
            if (!p) {
                ++empty;
                continue;
            }
            if (empty) text += static_cast<char>('0' + empty);
            empty = 0;
            const char letter = letterOf(p.kind);
            text += p.color == Color::White ? letter : static_cast<char>(letter + ('a' - 'A'));
        }
        if (empty) text += static_cast<char>('0' + empty);
        if (rank) text += '/';
    }
    text += turn_ == Color::White ? " w " : " b ";
    if (!castling_) text += '-';
    for (int i = 0; i < 4; ++i)
        if (castling_ & (1 << i)) text += "KQkq"[i];
    text += ' ';
    text += enPassant_ == noSquare ? "-" : squareName(enPassant_);
    return text + ' ' + std::to_string(quiet_) + ' ' + std::to_string(number_);
}

std::optional<Position> Position::fromFen(std::string_view text, std::string& error) {
    const auto fail = [&error](std::string message) {
        error = std::move(message);
        return std::nullopt;
    };
    if (text.size() > maximumFenLength) return fail("the text is longer than " + std::to_string(maximumFenLength) + " characters");
    const auto fields = splitFields(text);
    if (fields.size() != 4 && fields.size() != 6)
        return fail("expected 6 fields (or 4 without the counters), found " + std::to_string(fields.size()));

    Position p{Empty{}};
    int rank = 7;
    int file = 0;
    bool afterDigit = false;
    for (char c : fields[0]) {
        const std::string where = "rank " + std::to_string(rank + 1);
        if (c == '/') {
            if (file != 8) return fail(where + " has " + std::to_string(file) + " squares instead of 8");
            if (rank == 0) return fail("there are more than 8 ranks");
            --rank;
            file = 0;
            afterDigit = false;
            continue;
        }
        if (c >= '1' && c <= '8') {
            if (afterDigit) return fail(where + " has two digits side by side");
            afterDigit = true;
            file += c - '0';
            if (file > 8) return fail(where + " has more than 8 squares");
            continue;
        }
        afterDigit = false;
        const bool black = c >= 'a' && c <= 'z';
        const Kind kind = kindOf(black ? static_cast<char>(c - 'a' + 'A') : c);
        if (kind == Kind::None || c == ' ') return fail("unknown piece " + quoted({&c, 1}) + " on " + where);
        if (file > 7) return fail(where + " has more than 8 squares");
        if (kind == Kind::Pawn && (rank == 0 || rank == 7)) return fail("a pawn stands on " + where);
        p.put(makeSquare(file, rank), {kind, black ? Color::Black : Color::White});
        ++file;
    }
    if (rank != 0) return fail("there are only " + std::to_string(8 - rank) + " ranks instead of 8");
    if (file != 8) return fail("rank 1 has " + std::to_string(file) + " squares instead of 8");
    for (Color c : {Color::White, Color::Black}) {
        const int kings = count(p.pieces(c, Kind::King));
        if (kings != 1) return fail(std::string(c == Color::White ? "White" : "Black") + " has " + std::to_string(kings) + " kings instead of 1");
    }

    if (fields[1] != "w" && fields[1] != "b") return fail("the side to move is " + quoted(fields[1]) + ", expected w or b");
    p.turn_ = fields[1] == "w" ? Color::White : Color::Black;
    if (p.attacked(p.kingSquare(opposite(p.turn_)), p.turn_))
        return fail(std::string(p.turn_ == Color::White ? "Black" : "White") + " is in check although the other side is to move");

    if (fields[2] != "-") {
        for (char c : fields[2]) {
            const std::size_t i = std::string_view("KQkq").find(c);
            if (i == std::string_view::npos) return fail("unknown castling right " + quoted({&c, 1}));
            const auto right = static_cast<std::uint8_t>(1 << i);
            if (p.castling_ & right) return fail("the castling right " + quoted({&c, 1}) + " is given twice");
            const Color color = i < 2 ? Color::White : Color::Black;
            const int home = i < 2 ? 0 : 56;
            const Square rook = home + (i % 2 == 0 ? 7 : 0);
            if (p.at(home + 4) != Piece{Kind::King, color} || p.at(rook) != Piece{Kind::Rook, color})
                return fail("the castling right " + quoted({&c, 1}) + " needs a king on " + squareName(home + 4) + " and a rook on " +
                            squareName(rook));
            p.castling_ |= right;
        }
    }

    Square target = noSquare;
    if (fields[3] != "-") {
        const std::string_view name = fields[3];
        if (name.size() != 2 || name[0] < 'a' || name[0] > 'h' || name[1] < '1' || name[1] > '8')
            return fail("the en passant square is " + quoted(name) + ", expected a square or -");
        target = makeSquare(name[0] - 'a', name[1] - '1');
        const bool white = p.turn_ == Color::White;
        const std::string what = "the en passant square " + squareName(target);
        if (rankOf(target) != (white ? 5 : 2)) return fail(what + " is on the wrong rank for the side to move");
        const int back = white ? 8 : -8;
        if (p.at(target - back) != Piece{Kind::Pawn, opposite(p.turn_)}) return fail(what + " has no pawn in front of it");
        if (p.at(target) || p.at(target + back)) return fail(what + " does not fit: the way of the pawn is not empty");
    }

    if (fields.size() == 6) {
        const std::string range = ", expected a number from 0 to " + std::to_string(maximumCounter);
        if (!readCounter(fields[4], p.quiet_)) return fail("the half-move counter is " + quoted(fields[4]) + range);
        if (!readCounter(fields[5], p.number_)) return fail("the move number is " + quoted(fields[5]) + range);
        if (p.number_ == 0) p.number_ = 1;
    }
    p.key_ = p.computeKey();
    p.setEnPassant(target);
    return p;
}

std::uint64_t perft(const Position& position, int depth) {
    if (depth <= 0) return 1;
    MoveList list;
    position.legalMoves(list);
    if (depth == 1) return static_cast<std::uint64_t>(list.size());
    std::uint64_t total = 0;
    for (Move m : list) {
        Position next = position;
        next.play(m);
        total += perft(next, depth - 1);
    }
    return total;
}

}  // namespace chess
