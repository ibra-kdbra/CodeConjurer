#pragma once

#include "player.h"

#include <vector>

/// Players that look at every possible new tile.
///
/// The value of a board after a move is its rating at depth 1. At depth d it is the average (expectimax) or the smallest
/// (minimax) value over all new tiles of the best move after it, seen with depth d-1. A finished position is worth its
/// rating less finished_penalty.
namespace ai2048 {

/// Depth 0 stands for this number, which is larger when there are fewer free cells and more different tiles; -1 is one
/// more. The parameter is the board before the move.
int depth_for(Board board, int depth);

/// Remembers values that were calculated before. An entry only depends on the position and the way that is left, never
/// on the search that made it, so it stays correct for ever.
class ValueCache {
public:
    explicit ValueCache(int megabytes);

    struct Entry {
        Board board = 0;
        std::uint64_t rest = 0; // what else the value depends on, never 0
        double value = 0;
    };

    /// Uses only the first 2^bits places: a small search is faster in a small part of the memory.
    void use_bits(int bits);
    Entry& place(Board board, std::uint64_t rest) { return entries_[Random::mix(board ^ rest * 0x9E3779B97F4A7C15u) & mask_]; }

private:
    std::vector<Entry> entries_;
    int most_bits_ = 0;
    std::uint64_t mask_ = 0;
};

class MinimaxPlayer : public Player {
public:
    MinimaxPlayer(int depth, RatingKind rating);
    std::string name() const override;
    std::optional<Move> choose(Board board) override;
    std::optional<MoveValues> values(Board board) override;

private:
    std::int64_t after_move(Board board, int depth, std::int64_t low, std::int64_t high);
    std::int64_t before_move(Board board, int depth, std::int64_t low, std::int64_t high);

    int depth_;
    Rating rating_;
};

class ExpectimaxPlayer : public Player {
public:
    ExpectimaxPlayer(int depth, RatingKind rating, int memory = default_memory);
    std::string name() const override;
    std::optional<Move> choose(Board board) override { return best_of(*values(board)); }
    std::optional<MoveValues> values(Board board) override;

private:
    double after_move(Board board, int depth);
    double before_move(Board board, int depth);

    int depth_;
    Rating rating_;
    ValueCache cache_;
};

/// Goes on as long as the new tiles on the way are together more likely than the limit, and at most
/// `largest_depth` moves deep.
class LikelyExpectimaxPlayer : public Player {
public:
    LikelyExpectimaxPlayer(double probability, RatingKind rating, int memory = default_memory);
    std::string name() const override;
    std::optional<Move> choose(Board board) override { return best_of(*values(board)); }
    std::optional<MoveValues> values(Board board) override;

private:
    double after_move(Board board, float probability, int depth);
    double before_move(Board board, float probability, int depth);

    double limit_;
    Rating rating_;
    ValueCache cache_;
};

} // namespace ai2048
