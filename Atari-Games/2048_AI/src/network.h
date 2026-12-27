#pragma once

#include "player.h"

#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

/// An n-tuple network: a table of weights for each of several groups of cells. The value of a board is the sum of one
/// weight from each table for each of the eight views of the board. The number of the weight in its table is made of the
/// tiles in the cells of the group.
namespace ai2048 {

struct NetworkShape {
    /// 2 to 16. A tile with this power or a larger one counts as the power below: with 12, there is no difference
    /// between 2048 and larger tiles.
    int tile_values = 0;
    /// 1 to 255 groups with the same number of cells, 1 to 8. Cells as in board.h.
    std::vector<std::vector<int>> tuples;

    std::uint64_t weights_per_tuple() const;
    std::uint64_t weight_count() const { return weights_per_tuple() * tuples.size(); }
    std::uint64_t bytes() const { return weight_count() * sizeof(float); }
    /// The letters of a record for the cells: "ponlkg,pokjie"
    std::string tuples_text() const;
};

/// Throws WrongUse if the text or the number of tile values cannot be used.
NetworkShape shape_of(const std::string& tuples, int tile_values);

class Network {
public:
    /// All weights are 0. Throws WrongUse if they need more than `megabytes`.
    Network(NetworkShape shape, int megabytes);

    /// Throws FileFailure or InvalidData. The size is checked before memory is taken.
    static Network read(const std::filesystem::path& path, int megabytes);
    /// Throws FileFailure, or InvalidData for weights that read() would refuse.
    void write(const std::filesystem::path& path) const;

    const NetworkShape& shape() const { return shape_; }
    std::vector<float>& weights() { return weights_; }
    const std::vector<float>& weights() const { return weights_; }

    float value(Board board) const
    {
        float sum = 0;
        visit(board, [&](std::size_t place) { sum += weights_[place]; });
        return sum;
    }

    /// Adds the same number to every weight that makes up the value of this board, so that the value grows by `change`.
    void raise(Board board, float change);

private:
    /// What two neighbouring cells add to the number of a weight, for all 256 pairs of tiles.
    struct Part {
        int shift;
        std::array<std::uint32_t, 256> share;
    };
    struct Tuple {
        std::size_t first_weight;
        std::size_t first_part, last_part;
    };

    template <typename Action>
    void visit(Board board, Action action) const
    {
        for (const Board view : views(board)) {
            for (const Tuple& tuple : tuples_) {
                std::size_t place = tuple.first_weight;
                for (std::size_t i = tuple.first_part; i < tuple.last_part; ++i)
                    place += parts_[i].share[view >> parts_[i].shift & 0xFF];
                action(place);
            }
        }
    }

    NetworkShape shape_;
    std::vector<Part> parts_;
    std::vector<Tuple> tuples_;
    std::vector<float> weights_;
};

/// Takes the move with the largest sum of points and value of the network.
class NetworkPlayer : public Player {
public:
    NetworkPlayer(std::string name, std::shared_ptr<const Network> network);
    std::string name() const override { return name_; }
    std::optional<Move> choose(Board board) override { return best_of(*values(board)); }
    std::optional<MoveValues> values(Board board) override;

private:
    std::string name_;
    std::shared_ptr<const Network> network_;
};

/// Learns with temporal differences, TD(0): after each move the value of the position after the move before is brought
/// closer to the points of this move plus the value of the position after it.
class Trainer {
public:
    /// `rate` is the part of the difference that is corrected at once, more than 0 and at most 1. Throws WrongUse.
    Trainer(Network& network, double rate, std::uint64_t seed);

    struct Game {
        std::uint64_t points;
        std::uint64_t moves;
        int largest; // power
    };
    /// Throws InvalidData when the values have become too large for the numbers.
    Game play();

private:
    Network& network_;
    float rate_;
    std::uint64_t seed_, games_ = 0;
};

} // namespace ai2048
