// The nearest free place to a wanted one, then the next nearest, and so on.
//
// The nearest point of an area with vertical and horizontal borders lies on a vertical line through the wanted place or
// through a vertical border. So it is enough to look at these lines, from the nearest one outwards, and to find the
// nearest free y on each.
#pragma once

#include <map>
#include <optional>
#include <vector>

#include "grid.hpp"
#include "regions.hpp"

namespace muster {

class PlaceFinder {
public:
    // Only parts with allowed[part] count. Of several places with the same distance the one nearest to `from` is taken,
    // then the smaller y, then the smaller x. The regions must outlive the finder.
    PlaceFinder(const Regions& regions, std::vector<char> allowed, Point wanted, Point from);

    // This place comes first among places with the same distance; a smaller rank comes before a larger one.
    void prefer(Point place, int rank) { preferred_.push_back({place, rank}); }
    // The inside of the rectangle is not available any more.
    void block(const Rect& area);
    std::optional<Point> nearest();
    // The number of lines that were looked at, a measure for the work.
    long looks() const { return looks_; }

private:
    struct Span {
        double low;
        double high;
    };
    struct Line {
        std::vector<Span> blocked;  // sorted by `low`
        bool listed = false;  // is `blocked` complete?
        bool known = false;  // are the two numbers below up to date?
        std::optional<double> above;
        std::optional<double> below;
    };
    struct Turn {
        double key;  // not more than the square of the distance to the best place on the line
        double x;
    };
    static bool later(const Turn& a, const Turn& b) { return a.key != b.key ? a.key > b.key : a.x > b.x; }

    void start();
    void addLine(double x);
    void addBorders();
    double look(double x, Line& line);
    void push(Turn turn);

    const Regions& regions_;
    std::vector<char> allowed_;
    Point wanted_;
    Point from_;
    std::vector<Rect> blocks_;
    std::map<double, Line> lines_;
    std::vector<Turn> turns_;  // a heap with one entry for each line that can still have a place
    // The vertical borders of the regions and of the blocks before the first call of nearest(), sorted. Those from left_
    // up to right_ - 1 have become lines.
    std::vector<double> borders_;
    std::size_t left_ = 0;
    std::size_t right_ = 0;
    bool started_ = false;
    long looks_ = 0;
    struct Preferred {
        Point place;
        int rank;
    };
    std::vector<Preferred> preferred_;
};

}  // namespace muster
