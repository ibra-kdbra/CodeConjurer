#include "chess3d/engine/evaluate.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>

namespace chess {

namespace {

/// Two values, for a full board and for an endgame. The position lies somewhere between them.
struct Pair {
    int middle = 0;
    int end = 0;

    constexpr Pair& operator+=(Pair other) {
        middle += other.middle;
        end += other.end;
        return *this;
    }
    friend constexpr Pair operator*(Pair p, int n) { return {p.middle * n, p.end * n}; }
    friend constexpr Pair operator-(Pair a, Pair b) { return {a.middle - b.middle, a.end - b.end}; }
};

constexpr Pair material[6] = {{88, 112}, {315, 300}, {328, 318}, {485, 540}, {980, 970}, {0, 0}};
constexpr int phaseWeight[6] = {0, 1, 1, 2, 4, 0};
constexpr int fullPhase = 24;

/// 0 on the four central squares up to 6 in the corners.
constexpr int centreDistance(Square s) {
    const int f = 2 * fileOf(s) - 7;
    const int r = 2 * rankOf(s) - 7;
    return ((f < 0 ? -f : f) + (r < 0 ? -r : r) - 2) / 2;
}

/// The value of a place for a white piece. Everything follows from simple rules instead of hand-made tables.
constexpr Pair placeValue(Kind kind, Square s) {
    const int file = fileOf(s);
    const int rank = rankOf(s);
    const int far = centreDistance(s);
    const int side = file < 4 ? file : 7 - file;  // 0 at the edge, 3 in the middle
    switch (kind) {
        case Kind::Pawn: {
            const int centre = side == 3 ? 12 : side == 2 ? 5 : 0;
            const int advanced = rank - 1;
            return {centre * (rank >= 3 ? 2 : rank == 2 ? 1 : -1) + advanced * 2, advanced * 6};
        }
        case Kind::Knight: return {22 - 11 * far - (rank == 0 ? 6 : 0), 12 - 8 * far};
        case Kind::Bishop: return {12 - 5 * far - (rank == 0 ? 8 : 0), 6 - 3 * far};
        case Kind::Rook: return {(rank == 6 ? 16 : 0) + (rank == 0 ? 3 * side : 0), rank == 6 ? 14 : 0};
        case Kind::Queen: return {rank == 0 ? 0 : 2 - 2 * far, 14 - 6 * far};
        case Kind::King: {
            // Safe behind the pawns first, in the middle of the board when little is left.
            const int home = rank == 0 ? 0 : -22 * rank;
            const int castled = rank == 0 && (file == 6 || file == 2 || file == 1) ? 28 : rank == 0 && file == 7 ? 18 : 0;
            return {castled + home - (side >= 2 ? 8 : 0), 24 - 12 * far};
        }
        case Kind::None: break;
    }
    return {};
}

constexpr std::array<std::array<Pair, 64>, 6> makePlaces() {
    std::array<std::array<Pair, 64>, 6> places{};
    for (int k = 0; k < 6; ++k)
        for (Square s = 0; s < 64; ++s) places[static_cast<std::size_t>(k)][static_cast<std::size_t>(s)] = placeValue(static_cast<Kind>(k), s);
    return places;
}

constexpr auto places = makePlaces();

SquareSet filesBeside(int file) { return (file > 0 ? fileSet(file - 1) : 0) | (file < 7 ? fileSet(file + 1) : 0); }

/// All ranks in front of a rank, seen from one side.
SquareSet ranksAhead(Color c, int rank) {
    if (c == Color::White) return rank == 7 ? 0 : ~SquareSet{0} << (8 * (rank + 1));
    return rank == 0 ? 0 : ~SquareSet{0} >> (8 * (8 - rank));
}

SquareSet pawnAttacks(Color c, SquareSet pawns) {
    const SquareSet left = pawns & ~fileSet(0);
    const SquareSet right = pawns & ~fileSet(7);
    return c == Color::White ? (left << 7) | (right << 9) : (left >> 9) | (right >> 7);
}

Pair pawnStructure(const Position& p, Color us) {
    static constexpr Pair passedByRank[8] = {{0, 0}, {4, 10}, {6, 18}, {14, 34}, {34, 62}, {66, 110}, {110, 180}, {0, 0}};
    const Color them = opposite(us);
    const SquareSet own = p.pieces(us, Kind::Pawn);
    const SquareSet enemy = p.pieces(them, Kind::Pawn);
    const SquareSet guarded = pawnAttacks(us, own);
    Pair total;
    for (SquareSet set = own; set;) {
        const Square s = popLowest(set);
        const int file = fileOf(s);
        const SquareSet ahead = ranksAhead(us, rankOf(s));
        const SquareSet beside = filesBeside(file);
        if (ahead & fileSet(file) & own) total += {-10, -18};
        if (!(beside & own)) total += {-12, -14};
        if (guarded & bit(s)) total += {8, 6};
        if (!(ahead & (fileSet(file) | beside) & enemy) && !(ahead & fileSet(file) & own)) {
            const int advanced = us == Color::White ? rankOf(s) : 7 - rankOf(s);
            total += passedByRank[advanced];
            const Square step = us == Color::White ? s + 8 : s - 8;
            if (p.at(step)) total += Pair{0, 0} - Pair{passedByRank[advanced].middle / 3, passedByRank[advanced].end / 2};
            if (guarded & bit(s)) total += {4, 10};
        }
    }
    return total;
}

Pair pieceActivity(const Position& p, Color us) {
    const Color them = opposite(us);
    const SquareSet all = p.occupied();
    const SquareSet own = p.pieces(us);
    const SquareSet ownPawns = p.pieces(us, Kind::Pawn);
    const SquareSet enemyPawns = p.pieces(them, Kind::Pawn);
    const SquareSet good = ~(own | pawnAttacks(them, enemyPawns));
    const Square enemyKing = p.kingSquare(them);
    const SquareSet kingZone = geometry.king[enemyKing] | bit(enemyKing);
    Pair total;
    int attackers = 0;
    int pressure = 0;
    const auto look = [&](SquareSet reach, int usual, Pair each, int weight) {
        total += each * (count(reach & good) - usual);
        if (const SquareSet zone = reach & kingZone) {
            ++attackers;
            pressure += weight * count(zone);
        }
    };
    for (SquareSet set = p.pieces(us, Kind::Knight); set;) look(geometry.knight[popLowest(set)], 4, {4, 4}, 5);
    for (SquareSet set = p.pieces(us, Kind::Bishop); set;) look(bishopAttacks(popLowest(set), all), 5, {4, 4}, 5);
    for (SquareSet set = p.pieces(us, Kind::Rook); set;) {
        const Square s = popLowest(set);
        look(rookAttacks(s, all), 6, {2, 4}, 7);
        if (!(fileSet(fileOf(s)) & ownPawns)) total += (fileSet(fileOf(s)) & enemyPawns) ? Pair{12, 6} : Pair{26, 12};
    }
    for (SquareSet set = p.pieces(us, Kind::Queen); set;) look(queenAttacks(popLowest(set), all), 11, {1, 3}, 10);
    if (attackers >= 2) total += {pressure * attackers, 0};
    if (count(p.pieces(us, Kind::Bishop)) >= 2) total += {26, 40};

    // The pawns in front of the own king.
    const Square king = p.kingSquare(us);
    const SquareSet front = ranksAhead(us, rankOf(king));
    const SquareSet cover = front & (filesBeside(fileOf(king)) | fileSet(fileOf(king)));
    const SquareSet near = us == Color::White ? rankSet(std::min(7, rankOf(king) + 1)) | rankSet(std::min(7, rankOf(king) + 2))
                                              : rankSet(std::max(0, rankOf(king) - 1)) | rankSet(std::max(0, rankOf(king) - 2));
    total += {9 * std::min(3, count(cover & near & ownPawns)), 0};
    if (!(front & fileSet(fileOf(king)) & ownPawns)) total += {-20, 0};
    return total;
}

int distance(Square a, Square b) { return std::max(std::abs(fileOf(a) - fileOf(b)), std::abs(rankOf(a) - rankOf(b))); }

/// Helps to give mate to a bare king: he has to be driven to the edge, and with bishop and knight into a corner of the bishop's colour.
int hunt(const Position& p, Color winner) {
    const Square hunted = p.kingSquare(opposite(winner));
    const Square hunter = p.kingSquare(winner);
    int score = 12 * centreDistance(hunted) + 6 * (7 - distance(hunted, hunter));
    const bool bishopAndKnight = !p.pieces(winner, Kind::Pawn) && !p.pieces(winner, Kind::Rook) && !p.pieces(winner, Kind::Queen) &&
                                 count(p.pieces(winner, Kind::Bishop)) == 1 && p.pieces(winner, Kind::Knight);
    if (bishopAndKnight) {
        const bool light = (p.pieces(winner, Kind::Bishop) & lightSquares) != 0;
        const int corner = light ? std::min(distance(hunted, 7), distance(hunted, 56)) : std::min(distance(hunted, 0), distance(hunted, 63));
        score += 25 * (7 - corner);
    }
    return score;
}

}  // namespace

int evaluate(const Position& p) {
    Pair total;
    int phase = 0;
    int force[2] = {0, 0};  // material without pawns
    for (Color c : {Color::White, Color::Black}) {
        Pair side;
        for (int k = 0; k < 6; ++k) {
            SquareSet set = p.pieces(c, static_cast<Kind>(k));
            const int n = count(set);
            side += material[k] * n;
            phase += phaseWeight[k] * n;
            if (k != index(Kind::Pawn)) force[index(c)] += material[k].middle * n;
            while (set) {
                const Square s = popLowest(set);
                side += places[static_cast<std::size_t>(k)][static_cast<std::size_t>(c == Color::White ? s : s ^ 56)];
            }
        }
        side += pawnStructure(p, c);
        side += pieceActivity(p, c);
        total = c == Color::White ? side : total - side;
    }
    phase = std::min(phase, fullPhase);
    int score = (total.middle * phase + total.end * (fullPhase - phase)) / fullPhase;

    const Color better = score >= 0 ? Color::White : Color::Black;
    const int sign = better == Color::White ? 1 : -1;
    const int surplus = force[index(better)] - force[index(opposite(better))];
    if (!p.pieces(better, Kind::Pawn) && surplus < material[index(Kind::Rook)].middle) {
        // Without pawns a minor piece more is hardly ever enough to win.
        score /= 8;
    } else if (count(p.pieces(opposite(better))) == 1 && surplus >= material[index(Kind::Rook)].middle) {
        score += sign * hunt(p, better);
    }
    score = std::clamp(score, -(mateRange - 1), mateRange - 1);
    return (p.turn() == Color::White ? score : -score) + 8;
}

}  // namespace chess
