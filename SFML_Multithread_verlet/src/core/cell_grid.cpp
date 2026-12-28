#include "cell_grid.hpp"

#include <algorithm>
#include <cmath>

namespace verlet {
namespace {

constexpr std::size_t discs_per_task = 1024;
constexpr std::size_t cleared_per_task = 16384;
constexpr std::size_t cells_per_task = 512;

}  // namespace

void CellGrid::choose_size(std::size_t discs, double width, double height, double reach) {
    // Cells a hair wider than the reach, so that rounding can never put two close points two cells apart. In a large
    // and nearly empty box the cells grow until their number is in proportion to the number of discs.
    const double limit = 4.0 * static_cast<double>(discs) + 1024.0;
    double columns = 1;
    double rows = 1;
    for (double cell = reach * (1.0 + 1e-6);; cell *= 1.5) {
        columns = std::max(1.0, std::floor(width / cell));
        rows = std::max(1.0, std::floor(height / cell));
        if (columns * rows <= limit) break;
    }
    per_x_ = columns / width;
    per_y_ = rows / height;
    strips_stand_ = columns > rows;
    strips_ = static_cast<std::uint32_t>(std::max(columns, rows));
    strip_length_ = static_cast<std::uint32_t>(std::min(columns, rows));
}

std::uint32_t CellGrid::cell_of(Vec2 point) const {
    const auto column = static_cast<std::uint32_t>(point.x * per_x_);
    const auto row = static_cast<std::uint32_t>(point.y * per_y_);
    // A point on the far wall belongs to the last cell.
    const std::uint32_t strip = std::min(strips_stand_ ? column : row, strips_ - 1);
    const std::uint32_t along = std::min(strips_stand_ ? row : column, strip_length_ - 1);
    return strip * strip_length_ + along;
}

void CellGrid::sort(TaskPool& pool, const std::vector<Vec2>& points, const std::vector<std::uint32_t>& numbers,
                    double width, double height, double reach) {
    const std::size_t count = points.size();
    choose_size(count, width, height, reach);
    cell_of_point_.resize(count);
    order_.resize(count);
    first_.resize(cells() + 1);
    if (cells() > counter_size_) {
        counter_ = std::make_unique<std::atomic<std::uint32_t>[]>(cells());
        counter_size_ = cells();
    }

    std::atomic<std::uint32_t>* counter = counter_.get();
    pool.for_ranges(cells(), cleared_per_task, [&](std::size_t begin, std::size_t end) {
        for (std::size_t c = begin; c < end; ++c) counter[c].store(0, std::memory_order_relaxed);
    });
    pool.for_ranges(count, discs_per_task, [&](std::size_t begin, std::size_t end) {
        for (std::size_t i = begin; i < end; ++i) {
            cell_of_point_[i] = cell_of(points[i]);
            counter[cell_of_point_[i]].fetch_add(1, std::memory_order_relaxed);
        }
    });

    std::uint32_t total = 0;
    for (std::size_t c = 0; c < cells(); ++c) {
        first_[c] = total;
        total += counter[c].load(std::memory_order_relaxed);
        counter[c].store(first_[c], std::memory_order_relaxed);
    }
    first_[cells()] = total;

    // The threads fill a cell in any order. Sorting its discs by number afterwards makes the result unique again.
    pool.for_ranges(count, discs_per_task, [&](std::size_t begin, std::size_t end) {
        for (std::size_t i = begin; i < end; ++i) {
            order_[counter[cell_of_point_[i]].fetch_add(1, std::memory_order_relaxed)] = static_cast<std::uint32_t>(i);
        }
    });
    pool.for_ranges(cells(), cells_per_task, [&](std::size_t begin, std::size_t end) {
        for (std::size_t c = begin; c < end; ++c) {
            if (first_[c + 1] - first_[c] < 2) continue;
            std::sort(order_.begin() + first_[c], order_.begin() + first_[c + 1],
                      [&](std::uint32_t a, std::uint32_t b) { return numbers[a] < numbers[b]; });
        }
    });
}

}  // namespace verlet
