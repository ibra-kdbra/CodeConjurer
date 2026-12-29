// The worth of a position without looking at any move.
#pragma once

#include "chess3d/rules/position.hpp"

namespace chess {

/// Scores are hundredths of a pawn. A mate in n half-moves is mateScore - n, so that no evaluation comes near it.
constexpr int mateScore = 32000;
constexpr int mateRange = mateScore - 1000;
constexpr bool isMateScore(int score) { return score > mateRange || score < -mateRange; }

/// The value of a piece in the middle game, also used to put captures in order.
constexpr int pieceValue(Kind k) {
    constexpr int values[] = {100, 310, 325, 500, 960, 0, 0};
    return values[index(k)];
}

/// From the point of view of the side to move; the same position with colours exchanged has the same value.
int evaluate(const Position& position);

}  // namespace chess
