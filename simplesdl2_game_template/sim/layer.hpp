// The world as the centre of a unit of one size sees it.
//
// Every obstacle is grown by half the size of the unit; then the unit is a point. A shortest way around rectangles bends
// only at their corners, so the corners are the nodes of a visibility graph. Which corners see each other is found out only
// when a search asks for it, and remembered until an obstacle comes or goes that matters for the answer.
#pragma once

#include <array>
#include <optional>
#include <unordered_map>
#include <vector>

#include "grid.hpp"
#include "regions.hpp"

namespace muster {

class Layer {
public:
    Layer(const Rect& world, double half);

    void add(int key, const Rect& obstacle);
    void remove(int key);

    // Can the centre go straight from a to b? Both must lie inside the bounds.
    bool sees(Point a, Point b) const;

    // The parts of the free space, calculated when they are needed.
    const Regions& regions() const;

    const Rect& bounds() const { return bounds_; }
    double half() const { return half_; }
    std::size_t deadObstacles() const { return obstacles_.size() - alive_; }
    std::size_t liveObstacles() const { return alive_; }

    // --- The graph. A node is a corner: 4 * obstacle + number of the corner. ---
    std::size_t nodeCount() const { return places_.size(); }
    // False for corners that lie inside another obstacle or outside the world.
    bool usable(int node) const { return covered_[static_cast<std::size_t>(node)] == 0; }
    Point placeOf(int node) const { return places_[static_cast<std::size_t>(node)]; }
    // +1: the obstacle lies to the lower right or upper left of the corner, -1: to the upper right or lower left.
    static int leaningOf(int node) { return (node & 3) == 0 || (node & 3) == 3 ? 1 : -1; }
    // The direction from the corner into the obstacle, both numbers are +1 or -1.
    static Point inwardOf(int node) { return {(node & 1) ? -1.0 : 1.0, (node & 2) ? -1.0 : 1.0}; }
    // Can a shortest way touch the corner in this direction, coming or going? It cannot if the direction leads into the
    // obstacle, or away from it across the open quadrant.
    static bool touches(int node, double dx, double dy) {
        const int slope = ((dx > 0) - (dx < 0)) * ((dy > 0) - (dy < 0));
        return slope != leaningOf(node);
    }

    // The corners that a shortest way can go to next, straight on. `work` grows by the number of tested lines.
    const std::vector<int>& linksOf(int node, double& work);
    std::vector<int> linksOf(Point place, double& work) const;

private:
    struct Obstacle {
        Rect area;
        bool alive;
    };
    struct Memory {
        long version = -1;
        double reach = 0;  // obstacles farther away cannot be seen
        std::vector<int> links;
    };
    // For each of many small sectors around a point the distance behind which nothing can be seen.
    static constexpr int sectors = 256;
    using Horizon = std::array<double, sectors>;

    int column(double x) const { return std::clamp(static_cast<int>((x - bounds_.left) / cell_), 0, columns_ - 1); }
    int row(double y) const { return std::clamp(static_cast<int>((y - bounds_.top) / cell_), 0, rows_ - 1); }
    const std::vector<int>& cellAt(int r, int c) const {
        return cells_[static_cast<std::size_t>(r) * static_cast<std::size_t>(columns_) + static_cast<std::size_t>(c)];
    }
    template <class Visitor>
    void visitCells(const Rect& area, Visitor&& visit);
    template <class Visitor>
    void forCornersInside(const Rect& area, Visitor&& visit);
    bool alive(int node) const { return obstacles_[static_cast<std::size_t>(node / 4)].alive; }
    bool isCandidate(int from, Point here, int to) const;
    static void shade(Horizon& horizon, Point here, const Rect& area);
    double lookAround(int node, Point here, std::vector<int>& links, double& work) const;

    Rect bounds_;
    double half_;
    double cell_;
    int columns_;
    int rows_;
    std::vector<std::vector<int>> cells_;
    std::vector<Obstacle> obstacles_;  // only grows; dead ones keep their number
    std::size_t alive_ = 0;
    std::unordered_map<int, int> numberOf_;
    std::vector<Point> places_;
    std::vector<int> covered_;  // number of obstacles that contain the corner
    std::vector<int> changes_;  // number of an obstacle that came, or ~number of one that went
    std::vector<Memory> memory_;
    mutable std::vector<unsigned> visited_;  // per obstacle, for lookAround()
    mutable unsigned visit_ = 0;
    mutable std::optional<Regions> regions_;
};

}  // namespace muster
