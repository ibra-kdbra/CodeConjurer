// Everything that stands still: walls and resting units.
#pragma once

#include <memory>
#include <optional>
#include <unordered_map>
#include <vector>

#include "grid.hpp"
#include "layer.hpp"

namespace muster {

class Ground {
public:
    Ground(double width, double height);

    static int keyOfUnit(int id) { return 2 * id; }
    static int keyOfWall(int id) { return 2 * id + 1; }

    void add(int key, const Rect& area);
    void remove(int key);
    // Changes with every add() and remove().
    long version() const { return version_; }

    Rect boundsFor(double half) const { return grown(world_, -half); }
    // Inside the world, and no obstacle overlaps a square with this centre.
    bool isFree(Point centre, double half) const;
    // The same for walls only.
    bool isFreeOfWalls(Point centre, double half) const;
    // The way of a square that is pushed from one place to another by hand. It slides along what it meets.
    Point slide(Point from, Point to, double half) const;
    // Repairs a place that rounding has put less than three ticks into an obstacle.
    Point nudge(Point centre, double half, bool wallsOnly = false) const;

    // The view for units of this size, up to date. `wallsOnly`: as if there were no resting units.
    std::shared_ptr<Layer> layer(double half, bool wallsOnly);

private:
    struct Change {
        int key;
        Rect area;
        bool came;
    };
    struct Kept {
        double half;
        bool wallsOnly;
        long version;
        long used;
        std::shared_ptr<Layer> layer;
    };
    static bool isWall(int key) { return key & 1; }
    template <class Visitor>
    void visitNear(const Rect& area, Visitor&& visit) const;
    std::size_t cellAt(double x, double y) const;
    std::shared_ptr<Layer> build(double half, bool wallsOnly) const;

    static constexpr double cell_ = 100;
    Rect world_;
    int columns_;
    int rows_;
    std::vector<std::vector<int>> cells_;  // keys
    std::unordered_map<int, Rect> areas_;
    std::vector<int> order_;  // the keys of areas_, in the order in which they came
    std::vector<Change> changes_;
    long firstChange_ = 0;  // version before changes_[0]
    long version_ = 0;
    long useCounter_ = 0;
    std::vector<Kept> kept_;
};

}  // namespace muster
