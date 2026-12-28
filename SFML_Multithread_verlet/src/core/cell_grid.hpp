#pragma once

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

#include "verlet/task_pool.hpp"
#include "verlet/vec2.hpp"

namespace verlet {

/// Sorts discs into the cells of a uniform grid. A cell can hold any number of discs, and the memory grows with
/// discs + cells only: all lists are parts of one array (counting sort).
///
/// The order is unique, by cell and then by disc number, so it does not depend on the threads that did the work.
///
/// The cells form strips along the shorter side of the box, and the cells of a strip are neighbours in memory. A disc
/// can only touch discs of its own strip and of the two strips beside it.
class CellGrid {
public:
    /// Points must lie in [0, width] x [0, height]. Two points less than `reach` apart always end up in the same or in
    /// neighbouring cells.
    void sort(TaskPool& pool, const std::vector<Vec2>& points, const std::vector<std::uint32_t>& numbers, double width,
              double height, double reach);

    /// order()[k] is the index in `points` of the disc in place k.
    const std::vector<std::uint32_t>& order() const { return order_; }
    std::size_t cells() const { return std::size_t{strips_} * strip_length_; }

    /// Calls visit(a, b) exactly once for every two places in the sorted order whose cells touch or are the same.
    ///
    /// Two calls that run at the same time never share a disc, and the calls that share one always come in the same
    /// order, whatever the number of threads: strip n is only concerned with itself and strip n + 1, so all strips with
    /// even numbers can work side by side, and after them all with odd numbers.
    template <class Visit>
    void for_each_pair(TaskPool& pool, Visit&& visit) const {
        const std::size_t strips_per_task = 1 + min_cells_per_task / strip_length_;
        for (const std::size_t first : {0u, 1u}) {
            const std::size_t count = (strips_ + 1 - first) / 2;
            pool.for_ranges(count, strips_per_task, [&](std::size_t begin, std::size_t end) {
                for (std::size_t k = begin; k < end; ++k) pairs_of_strip(first + 2 * k, visit);
            });
        }
    }

private:
    static constexpr std::size_t min_cells_per_task = 128;

    void choose_size(std::size_t discs, double width, double height, double reach);
    std::uint32_t cell_of(Vec2 point) const;

    template <class Visit>
    void pairs_of_strip(std::size_t strip, Visit& visit) const {
        const std::size_t length = strip_length_;
        const std::uint32_t* const here = first_.data() + strip * length;
        const std::uint32_t* const beside = strip + 1 < strips_ ? here + length : nullptr;
        for (std::size_t cell = 0; cell < length; ++cell) {
            const std::uint32_t begin = here[cell];
            const std::uint32_t end = here[cell + 1];
            if (begin == end) continue;
            const std::uint32_t next_end = here[std::min(cell + 2, length)];
            const std::uint32_t beside_begin = beside ? beside[cell == 0 ? 0 : cell - 1] : 0;
            const std::uint32_t beside_end = beside ? beside[std::min(cell + 2, length)] : 0;
            for (std::uint32_t a = begin; a < end; ++a) {
                for (std::uint32_t b = a + 1; b < next_end; ++b) visit(a, b);
                for (std::uint32_t b = beside_begin; b < beside_end; ++b) visit(a, b);
            }
        }
    }

    std::uint32_t strips_ = 1;
    std::uint32_t strip_length_ = 1;  // cells
    bool strips_stand_ = false;       // strips run along y
    double per_x_ = 0.0;              // cells per length unit
    double per_y_ = 0.0;
    std::vector<std::uint32_t> first_;  // place of the first disc of each cell; one entry more than cells
    std::vector<std::uint32_t> order_;
    std::vector<std::uint32_t> cell_of_point_;
    std::unique_ptr<std::atomic<std::uint32_t>[]> counter_;
    std::size_t counter_size_ = 0;
};

}  // namespace verlet
