#include "rating.h"

#include <algorithm>
#include <mutex>

namespace ai2048 {

namespace {

using Row = std::array<int, 4>;
using Weights = std::array<std::array<int, 4>, 4>;

// The weight of each cell for one view; the rating is the sum of weight times tile value, for the best view.

/// Each step away from the corner is worth half as much.
constexpr Weights corner_weights = {{{32, 16, 8, 4}, {16, 8, 4, 2}, {8, 4, 2, 1}, {4, 2, 1, 0}}};

/// Like the corner, but steeper from row to row than from column to column.
constexpr Weights skewed_corner_weights = {{{64, 32, 16, 8}, {24, 12, 6, 4}, {9, 5, 3, 2}, {4, 2, 1, 0}}};

/// A path to and fro through all cells, each about two thirds of the one before.
constexpr Weights full_wall_weights = {{{512, 341, 228, 152}, {30, 45, 67, 101}, {20, 13, 9, 6}, {1, 2, 3, 4}}};

/// The same with three cells in each row; the last column stays free for new tiles.
constexpr Weights wall_gap_weights = {{{512, 341, 228, 0}, {67, 101, 152, 0}, {45, 30, 20, 0}, {6, 9, 13, 0}}};


Row cells_of(int number)
{
    return {number >> 12 & 15, number >> 8 & 15, number >> 4 & 15, number & 15};
}

std::int32_t weighted(const Row& row, const std::array<int, 4>& weights)
{
    std::int32_t sum = 0;
    for (std::size_t i = 0; i < 4; ++i)
        sum += static_cast<std::int32_t>(tile_value(row[i])) * weights[i];
    return sum;
}

/// Every tile counts with the points that it took to make it: half in its row and half in its column.
std::int32_t row_score(const Row& row)
{
    std::int32_t sum = 0;
    for (const int power : row)
        if (power > 0)
            sum += (power - 1) * static_cast<std::int32_t>(tile_value(power)) / 2;
    return sum;
}

/// Free cells, and pairs of neighbours that would make one free.
std::int32_t row_room(const Row& row)
{
    std::int32_t cells = 0;
    int pairs = 0;
    for (std::size_t i = 0; i < 4; ++i) {
        cells += row[i] == 0;
        pairs += i > 0 && row[i] != 0 && row[i] == row[i - 1];
    }
    return 500 * cells + 1000 * pairs; // a free cell is counted in its row and in its column, a pair only once
}

/// Room as above, less the smaller one of all rises and all falls along the line. Large tiles count more: a power p
/// has the height p * p * p.
std::int32_t row_order(const Row& row)
{
    int rises = 0, falls = 0;
    for (std::size_t i = 1; i < 4; ++i) {
        const auto height = [](int power) { return power * power * power; };
        const int step = height(row[i]) - height(row[i - 1]);
        (step > 0 ? rises : falls) += std::abs(step);
    }
    return row_room(row) - 20 * std::min(rises, falls);
}

const Weights* weights_of(RatingKind kind)
{
    switch (kind) {
    case RatingKind::corner:
        return &corner_weights;
    case RatingKind::wall_gap:
        return &wall_gap_weights;
    case RatingKind::full_wall:
    case RatingKind::strict_wall:
        return &full_wall_weights;
    case RatingKind::skewed_corner:
        return &skewed_corner_weights;
    default:
        return nullptr;
    }
}

} // namespace

std::shared_ptr<const Rating::Tables> Rating::make_tables(RatingKind kind)
{
    auto tables = std::make_shared<Tables>();
    tables->outer.resize(65536);
    tables->inner.resize(65536);
    if (kind == RatingKind::strict_wall)
        tables->orders.resize(65536);
    const Weights* weights = weights_of(kind);
    for (std::size_t number = 0; number < 65536; ++number) {
        const Row row = cells_of(static_cast<int>(number));
        const Row back = {row[3], row[2], row[1], row[0]};
        if (weights != nullptr) {
            tables->outer[number] = {weighted(row, (*weights)[0]), weighted(back, (*weights)[0]),
                                     weighted(row, (*weights)[3]), weighted(back, (*weights)[3])};
            tables->inner[number] = {weighted(row, (*weights)[1]), weighted(back, (*weights)[1]),
                                     weighted(row, (*weights)[2]), weighted(back, (*weights)[2])};
        } else {
            const std::int32_t value = kind == RatingKind::score ? row_score(row)
                                       : kind == RatingKind::merge ? row_room(row)
                                                                   : row_order(row);
            tables->outer[number].fill(value);
            tables->inner[number].fill(value);
        }
        if (!tables->orders.empty()) {
            for (std::size_t direction = 0; direction < 2; ++direction) {
                const Row& line = direction == 0 ? row : back;
                Order order = {static_cast<std::uint8_t>(line[0]), static_cast<std::uint8_t>(line[3]), 4, 0};
                for (std::size_t i = 3; i >= 1; --i)
                    if (line[i] > line[i - 1])
                        order.wrong = static_cast<std::uint8_t>(i);
                if (order.wrong < 4)
                    order.wrong_power = static_cast<std::uint8_t>(line[order.wrong]);
                tables->orders[number][direction] = order;
            }
        }
    }
    return tables;
}

Rating::Rating(RatingKind kind)
    : kind_(kind), adds_lines_(weights_of(kind) == nullptr)
{
    // All players share the tables, which take 2 MB (strict wall 2.5 MB) per rating.
    static std::mutex mutex;
    static std::array<std::shared_ptr<const Tables>, rating_count> made;
    const std::lock_guard<std::mutex> lock(mutex);
    std::shared_ptr<const Tables>& tables = made[static_cast<std::size_t>(kind)];
    if (!tables)
        tables = make_tables(kind);
    tables_ = tables;
}

std::int64_t Rating::strict_wall(Board board, Board turned) const
{
    std::int64_t best = INT64_MIN;
    for (const Board side : {board, turned}) {
        for (const bool upwards : {false, true}) {
            std::array<std::size_t, 4> rows;
            for (std::size_t i = 0; i < 4; ++i)
                rows[i] = side >> (16 * (upwards ? i : 3 - i)) & 0xFFFF;
            for (std::size_t direction = 0; direction < 2; ++direction) {
                std::int64_t sum = tables_->outer[rows[0]][direction] + tables_->inner[rows[1]][direction]
                                   + tables_->inner[rows[2]][direction + 2] + tables_->outer[rows[3]][direction + 2];
                int before = largest_power;
                for (std::size_t i = 0; i < 4; ++i) {
                    // The path goes to and fro, so every second row is read backwards.
                    const Order& order = tables_->orders[rows[i]][direction ^ (i & 1)];
                    const std::size_t wrong = order.first > before ? 0 : order.wrong;
                    if (wrong < 4) {
                        const int power = wrong == 0 ? order.first : order.wrong_power;
                        const std::size_t column = i % 2 == 0 ? wrong : 3 - wrong;
                        // The first tile out of order does not count.
                        sum -= static_cast<std::int64_t>(full_wall_weights[i][column]) * tile_value(power);
                        break;
                    }
                    before = order.last;
                }
                best = std::max(best, sum);
            }
        }
    }
    return best;
}

const char* name_of(RatingKind kind)
{
    static constexpr const char* names[] = {"score",     "merge",       "corner",        "wall_gap",
                                            "full_wall", "strict_wall", "skewed_corner", "monotonicity"};
    return names[static_cast<int>(kind)];
}

const char* explanation_of(RatingKind kind)
{
    static constexpr const char* texts[] = {
        "the points that the tiles are worth",
        "free cells and equal neighbours",
        "large tiles near one corner",
        "a falling order to and fro in three columns, the fourth stays free",
        "a falling order to and fro through all cells, beginning along a wall",
        "like full_wall, but the first tile out of order does not count",
        "like corner, but the weights fall faster to one side than to the other",
        "rows and columns that only rise or only fall, and free cells",
    };
    return texts[static_cast<int>(kind)];
}

std::string plain_word(const std::string& text)
{
    std::string result;
    for (const char sign : text) {
        if (sign >= 'A' && sign <= 'Z')
            result += static_cast<char>(sign - 'A' + 'a');
        else
            result += sign == ' ' || sign == '-' ? '_' : sign;
    }
    return result;
}

std::optional<RatingKind> rating_of(const std::string& name)
{
    for (int number = 0; number < rating_count; ++number)
        if (plain_word(name) == name_of(static_cast<RatingKind>(number)))
            return static_cast<RatingKind>(number);
    return std::nullopt;
}

} // namespace ai2048
