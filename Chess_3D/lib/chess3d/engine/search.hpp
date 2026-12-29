// Looks for the best move.
#pragma once

#include <cstdint>
#include <functional>
#include <vector>

#include "chess3d/engine/evaluate.hpp"

namespace chess {

/// How much a search may look at, and how well it plays.
struct Limits {
    static constexpr int maximumDepth = 64;

    int depth = maximumDepth;
    double seconds = 0;       // upper limit for the whole answer, 0 for none
    std::uint64_t nodes = 0;  // 0 for none
    /// Every line is followed to the full depth. Otherwise lines that look bad are followed less far, which reaches about twice the depth.
    bool complete = true;
    /// Each move at the start gets a random bonus of up to this many hundredths of a pawn. Never hides a mate.
    int error = 0;
    std::uint64_t seed = 0;
};

constexpr int lowestLevel = 1;
constexpr int highestLevel = 10;
constexpr int usualLevel = 5;

/// The limits of a level from 1 to 10.
Limits levelLimits(int level);

struct Report {
    Move move;  // no move only if there is no legal one
    int score = 0;  // from the point of view of the side to move
    int depth = 0;  // the last depth that was completed, 0 if no search was necessary
    std::uint64_t nodes = 0;
    double seconds = 0;
};

/// "+0.25", "-3.10", "mate 2", "mate -3". Mates are counted in moves; a minus sign means that the side to move is mated.
std::string scoreText(int score);

class Search {
public:
    explicit Search(std::size_t tableMegabytes = 32);

    /// `history` is the game so far, the position to think about comes last. The search ends early when `stopped` returns true; it is
    /// asked every few hundred microseconds. With the same input and without a time limit the answer is always the same.
    Report run(const std::vector<Position>& history, const Limits& limits, const std::function<bool()>& stopped = {});

private:
    enum class Bound : std::uint8_t { None, Exact, Lower, Upper };

    struct Entry {
        std::uint64_t key = 0;
        Move move;
        std::int16_t score = 0;
        std::int8_t depth = 0;
        Bound bound = Bound::None;
        std::uint8_t age = 0;
    };

    /// What is needed at one distance from the start. Kept outside the stack because threads can have small ones.
    struct Frame {
        Position position;
        MoveList moves;
        int order[MoveList::capacity];
        Move killers[2];
    };

    struct RootMove {
        Move move;
        int bonus = 0;
    };

    static constexpr int maximumPly = 250;
    static constexpr int infinite = mateScore + 1;

    int node(int ply, int depth, int alpha, int beta, bool mayPass);
    int quiet(int ply, int alpha, int beta);
    bool drawn(int ply);
    bool improveRoot(std::vector<RootMove>& moves, int depth, int floor, Report& report);
    void orderMoves(int ply, Move first);
    Move pickMove(int ply, int from);
    void enter(int ply, Move move);
    void remember(int ply, Move move, int depth);
    bool outOfTime();

    Entry& entryFor(std::uint64_t key) { return table_[static_cast<std::size_t>(key & (table_.size() - 1))]; }

    std::vector<Entry> table_;
    std::vector<Frame> frames_;
    std::vector<std::uint64_t> keys_;  // of the game and of the line that is being looked at
    std::size_t rootKey_ = 0;          // the place of the start position in keys_
    int history_[2][64][64] = {};
    std::uint8_t age_ = 0;

    Limits limits_;
    const std::function<bool()>* stopped_ = nullptr;
    double startTime_ = 0;
    double deadline_ = 0;
    std::uint64_t nodes_ = 0;
    std::uint64_t pathDraws_ = 0;  // draws that depend on the moves before, not only on the position
    int rootDepth_ = 0;
    bool stop_ = false;
};

/// The material that the side to move wins or loses when both sides capture on the target square as long as it pays.
int exchangeValue(const Position& position, Move move);

}  // namespace chess
