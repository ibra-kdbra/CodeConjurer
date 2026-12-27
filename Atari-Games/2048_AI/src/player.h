#pragma once

#include "board.h"
#include "rating.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <exception>
#include <memory>
#include <optional>
#include <string>

namespace ai2048 {

/// Thrown out of a long calculation when the stop flag is set.
class Cancelled : public std::exception {
public:
    const char* what() const noexcept override { return "cancelled"; }
};

/// The value of each move, empty for a move that is not possible.
using MoveValues = std::array<std::optional<double>, 4>;

/// Somebody who chooses moves. An object belongs to one thread.
class Player {
public:
    virtual ~Player() = default;

    /// The name in tables, with the parameters. It can be used as the text for choose_player() again.
    virtual std::string name() const = 0;

    /// Starts the random numbers of the player again. Without this call every object has its own accidental seed.
    virtual void begin_game(std::uint64_t seed) { static_cast<void>(seed); }

    /// A possible move, or nothing if the board is finished.
    virtual std::optional<Move> choose(Board board) = 0;

    /// What choose() compares. Empty for players that do not calculate values.
    virtual std::optional<MoveValues> values(Board board)
    {
        static_cast<void>(board);
        return std::nullopt;
    }

    /// While the flag is true, choose() and values() may throw Cancelled.
    void set_stop(const std::atomic<bool>* stop) { stop_ = stop; }

protected:
    /// Players that calculate for a long time call this in between.
    void check_stop() const
    {
        if (stop_ != nullptr && stop_->load(std::memory_order_relaxed))
            throw Cancelled();
    }

private:
    const std::atomic<bool>* stop_ = nullptr;
};

/// A seed that no other call in this process gets, and that is different in the next run.
std::uint64_t accidental_seed();

/// The first possible move of an order that is always the same.
class OrderedPlayer : public Player {
public:
    std::string name() const override { return "ordered"; }
    std::optional<Move> choose(Board board) override;
};

/// Up, right, down, left in turn; a move that is not possible is left out.
class RotatingPlayer : public Player {
public:
    std::string name() const override { return "rotating"; }
    void begin_game(std::uint64_t) override { next_ = 0; }
    std::optional<Move> choose(Board board) override;

private:
    std::size_t next_ = 0;
};

/// Any possible move.
class RandomPlayer : public Player {
public:
    std::string name() const override { return "random"; }
    void begin_game(std::uint64_t seed) override { random_ = Random(seed); }
    std::optional<Move> choose(Board board) override;

private:
    Random random_{accidental_seed()};
};

/// Left or up at random, the others only if both are not possible.
class SpamCornerPlayer : public Player {
public:
    std::string name() const override { return "spam_corner"; }
    void begin_game(std::uint64_t seed) override { random_ = Random(seed); }
    std::optional<Move> choose(Board board) override;

private:
    Random random_{accidental_seed()};
};

/// Limits for all players; other values are refused with std::invalid_argument and a message that names the range.
constexpr int largest_depth = 8;
constexpr int largest_trials = 1000000;
constexpr double most_positions = 1e9; // that random trials may rate for one move
constexpr double smallest_probability = 1e-9;
constexpr int smallest_memory = 1, largest_memory = 65536, default_memory = 64; // megabytes

/// Plays `trials` random games after each move and takes the one with the best average of points.
class MonteCarloPlayer : public Player {
public:
    explicit MonteCarloPlayer(int trials);
    std::string name() const override;
    void begin_game(std::uint64_t seed) override { random_ = Random(seed); }
    std::optional<Move> choose(Board board) override;
    std::optional<MoveValues> values(Board board) override;

private:
    int trials_;
    Random random_{accidental_seed()};
};

/// Looks `depth` moves ahead, with `trials` random new tiles after each move.
class RandomTrialsPlayer : public Player {
public:
    RandomTrialsPlayer(int depth, int trials, RatingKind rating);
    std::string name() const override;
    void begin_game(std::uint64_t seed) override { random_ = Random(seed); }
    std::optional<Move> choose(Board board) override;
    std::optional<MoveValues> values(Board board) override;

private:
    double after_move(Board board, int depth);
    double before_move(Board board, int depth);

    int depth_, trials_;
    Rating rating_;
    Random random_{accidental_seed()};
};

/// The first move with the largest value.
std::optional<Move> best_of(const MoveValues& values);

} // namespace ai2048
