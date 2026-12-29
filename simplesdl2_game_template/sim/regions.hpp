// The connected parts of the free space for the centre of a unit.
//
// The free space is a closed rectangle without a number of open ones. It can have parts without any width: the gap between
// two obstacles that is exactly as wide as the unit is a line. The space is therefore cut into columns at every vertical
// edge, and the edges themselves are columns too: line, strip, line, strip, ..., line. Inside a column the free places are
// closed intervals of y. Intervals of neighbouring columns that touch belong to the same part.
#pragma once

#include <vector>

#include "grid.hpp"

namespace muster {

class Regions {
public:
    Regions() = default;
    Regions(const Rect& bounds, std::vector<Rect> obstacles);

    // Number of the part that contains the place, -1 if the place is not free.
    int partAt(Point p) const;
    int partCount() const { return static_cast<int>(samples_.size()); }
    // Some place of a part.
    Point sampleOf(int part) const { return samples_[static_cast<std::size_t>(part)]; }

    // The x of all vertical edges, sorted, with those of the bounds.
    const std::vector<double>& edges() const { return edges_; }
    const Rect& bounds() const { return bounds_; }

    struct Interval {
        double low;
        double high;
        int part;
    };
    // The free intervals at one x (inside the bounds), sorted by y.
    template <class Visitor>
    void visitIntervals(double x, Visitor&& visit) const {
        const std::size_t column = columnAt(x);
        for (std::size_t i = starts_[column]; i < starts_[column + 1]; ++i) {
            const Cell& cell = cells_[static_cast<std::size_t>(cellOf_[i])];
            visit(Interval{cell.low, cell.high, cell.part});
        }
    }

private:
    struct Cell {  // an interval, over all successive columns in which it stays the same
        double low;
        double high;
        int part;
    };
    std::size_t columnAt(double x) const;

    Rect bounds_;
    std::vector<double> edges_;
    std::vector<Cell> cells_;
    std::vector<int> cellOf_;          // the cells of all columns, one column after the other
    std::vector<std::size_t> starts_;  // where a column starts in cellOf_
    std::vector<Point> samples_;
};

}  // namespace muster
