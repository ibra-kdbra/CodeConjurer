#include "chess3d/rules/bits.hpp"

namespace chess {

namespace {

bool onBoard(int file, int rank) { return file >= 0 && file < 8 && rank >= 0 && rank < 8; }

SquareSet steps(Square s, const int (*offsets)[2], int n) {
    SquareSet set = 0;
    for (int i = 0; i < n; ++i) {
        const int file = fileOf(s) + offsets[i][0];
        const int rank = rankOf(s) + offsets[i][1];
        if (onBoard(file, rank)) set |= bit(makeSquare(file, rank));
    }
    return set;
}

/// All squares from s in one direction, up to the edge or up to and including the first blocker.
SquareSet ray(Square s, int df, int dr, SquareSet blockers) {
    SquareSet set = 0;
    int file = fileOf(s) + df;
    int rank = rankOf(s) + dr;
    while (onBoard(file, rank)) {
        const SquareSet here = bit(makeSquare(file, rank));
        set |= here;
        if (blockers & here) break;
        file += df;
        rank += dr;
    }
    return set;
}

}  // namespace

const BoardGeometry geometry;

BoardGeometry::BoardGeometry() {
    static const int knightSteps[8][2] = {{1, 2}, {2, 1}, {2, -1}, {1, -2}, {-1, -2}, {-2, -1}, {-2, 1}, {-1, 2}};
    static const int kingSteps[8][2] = {{1, 0}, {1, 1}, {0, 1}, {-1, 1}, {-1, 0}, {-1, -1}, {0, -1}, {1, -1}};
    static const int whitePawn[2][2] = {{-1, 1}, {1, 1}};
    static const int blackPawn[2][2] = {{-1, -1}, {1, -1}};

    for (Square s = 0; s < 64; ++s) {
        pawn[0][s] = steps(s, whitePawn, 2);
        pawn[1][s] = steps(s, blackPawn, 2);
        knight[s] = steps(s, knightSteps, 8);
        king[s] = steps(s, kingSteps, 8);
        file[s] = ray(s, 0, 1, 0) | ray(s, 0, -1, 0);
        diagonal[s] = ray(s, 1, 1, 0) | ray(s, -1, -1, 0);
        antiDiagonal[s] = ray(s, 1, -1, 0) | ray(s, -1, 1, 0);
        for (Square t = 0; t < 64; ++t) between[s][t] = line[s][t] = 0;
        for (const auto& step : kingSteps) {
            const SquareSet ahead = ray(s, step[0], step[1], 0);
            const SquareSet behind = ray(s, -step[0], -step[1], 0);
            SquareSet passed = 0;
            for (int n = 1; onBoard(fileOf(s) + n * step[0], rankOf(s) + n * step[1]); ++n) {
                const Square t = makeSquare(fileOf(s) + n * step[0], rankOf(s) + n * step[1]);
                between[s][t] = passed;
                line[s][t] = ahead | behind | bit(s);
                passed |= bit(t);
            }
        }
    }
    for (int f = 0; f < 8; ++f) {
        for (int inner = 0; inner < 64; ++inner) {
            const SquareSet blockers = static_cast<SquareSet>(inner) << 1;
            rank[f][inner] = static_cast<std::uint8_t>((ray(f, 1, 0, blockers) | ray(f, -1, 0, blockers)) & 0xff);
        }
    }
}

}  // namespace chess
