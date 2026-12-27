#pragma once

#include "board.h"

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

/// Ratings: whole numbers that say how good a position looks. Every rating has the same value for all eight turned and
/// mirrored views of a board.
namespace ai2048 {

/// The numbers are part of the interface of the Python module.
enum class RatingKind {
    score,
    merge,
    corner,
    wall_gap,
    full_wall,
    strict_wall,
    skewed_corner,
    monotonicity
};
constexpr int rating_count = 8;

/// A finished position is worth its rating less this number, in every player that looks ahead.
constexpr std::int64_t finished_penalty = 1000000;

class Rating {
public:
    explicit Rating(RatingKind kind);

    RatingKind kind() const { return kind_; }

    std::int64_t operator()(Board board) const
    {
        const Lines& outer = tables_->outer;
        const Lines& inner = tables_->inner;
        const Board turned = transpose(board);
        if (kind_ == RatingKind::strict_wall)
            return strict_wall(board, turned);
        // Two views share the order of the rows and two the order of the cells in a row, so one entry has four sums.
        Sums rows = {}, columns = {};
        add(rows, outer[board >> 48], outer[board & 0xFFFF], inner[board >> 32 & 0xFFFF], inner[board >> 16 & 0xFFFF]);
        add(columns, outer[turned >> 48], outer[turned & 0xFFFF], inner[turned >> 32 & 0xFFFF],
            inner[turned >> 16 & 0xFFFF]);
        if (adds_lines_)
            return static_cast<std::int64_t>(rows[0]) + columns[0];
        std::int32_t best = rows[0];
        for (std::size_t i = 0; i < 4; ++i) {
            best = rows[i] > best ? rows[i] : best;
            best = columns[i] > best ? columns[i] : best;
        }
        return best;
    }

private:
    /// For a row in place 0 (or 1) of the view and in place 3 (or 2), each read forwards and backwards.
    using Sums = std::array<std::int32_t, 4>;
    using Lines = std::vector<Sums>;
    /// What the strict wall has to know about a row in one direction.
    struct Order {
        std::uint8_t first, last; // powers
        std::uint8_t wrong;       // the first cell that is larger than the one before it, 1 to 3, or 4 for none
        std::uint8_t wrong_power;
    };
    struct Tables {
        Lines outer, inner;
        std::vector<std::array<Order, 2>> orders;
    };

    static void add(Sums& sums, const Sums& first, const Sums& last, const Sums& second, const Sums& third)
    {
        for (std::size_t i = 0; i < 4; ++i)
            sums[i] = first[i] + last[i ^ 2] + second[i] + third[i ^ 2];
    }

    static std::shared_ptr<const Tables> make_tables(RatingKind kind);
    std::int64_t strict_wall(Board board, Board turned) const;

    RatingKind kind_;
    bool adds_lines_; // the same number for all views, so rows and columns are added instead of compared
    std::shared_ptr<const Tables> tables_;
};

/// "corner"
const char* name_of(RatingKind kind);
/// One line for people.
const char* explanation_of(RatingKind kind);
/// Capital letters, spaces, '-' and '_' make no difference.
std::optional<RatingKind> rating_of(const std::string& name);

/// Small letters, and '_' for every space or '-'.
std::string plain_word(const std::string& text);

} // namespace ai2048
