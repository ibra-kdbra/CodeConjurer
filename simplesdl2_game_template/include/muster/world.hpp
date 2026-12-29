// The simulation: square units that find their way around each other.
//
// A World knows nothing about windows, mouse or drawing, uses no global state and starts no threads. Different worlds can
// be used in different threads; one world belongs to one thread at a time. The same calls in the same steps give the same
// result everywhere.
//
//     muster::World world(1000, 1000);
//     const auto unit = world.addUnit({100, 500});
//     world.addWall({480, 0, 520, 600});
//     world.go({*unit}, {900, 500});
//     while (!world.atRest()) world.step();
#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "muster/geometry.hpp"

namespace muster {

using UnitId = int;  // 1, 2, 3, ... in the order of creation, never used twice
using WallId = int;

enum class State {
    Resting,  // stands still and is an obstacle for the others
    Moving,   // on its way
    Waiting,  // has a target but no way at the moment, looks again
    Held      // hangs at the mouse
};
const char* nameOf(State state);

// What makes one unit different from another. `kind` has no meaning for the simulation; a program can use it to give units
// different looks or abilities.
struct UnitSpec {
    double size = 50;                 // edge of the square, 8 to 200
    double speed = 200;               // pixels per second, 1 to 5000
    std::uint32_t colour = 0xFF0000;  // 0xRRGGBB
    int kind = 0;
    friend bool operator==(const UnitSpec&, const UnitSpec&) = default;
};

struct Unit {
    UnitId id = 0;
    UnitSpec spec;
    Point position;  // the centre
    Point previous;  // the centre one step earlier, for drawing between two steps
    State state = State::Resting;
    std::optional<Point> target;  // only for Moving and Waiting
    std::vector<Point> further;   // targets after this one
};

struct Wall {
    WallId id = 0;
    Rect area;
};

// Why something was not added.
enum class Refusal {
    None,
    BadNumber,     // not finite, or out of the range named above
    OutsideWorld,  // does not lie completely inside the world
    OnUnit,        // overlaps a unit
    OnWall,        // overlaps a wall
    NoRoom,        // a unit on its way would have no place left
    TooMany        // the world is at its limit
};
const char* explain(Refusal refusal);

class World {
public:
    static constexpr int stepsPerSecond = 60;
    static constexpr double smallestSide = 100;
    static constexpr double largestSide = 20000;
    static constexpr double smallestUnit = 8;
    static constexpr double largestUnit = 200;
    static constexpr double slowest = 1;
    static constexpr double fastest = 5000;
    static constexpr std::size_t mostUnits = 2000;
    static constexpr std::size_t mostWalls = 2000;

    // Throws std::invalid_argument if a side is not between smallestSide and largestSide.
    World(double width, double height);
    ~World();
    World(World&&) noexcept;
    World& operator=(World&&) noexcept;

    double width() const;
    double height() const;

    // Coordinates are rounded to 1/1024 pixel. A new unit rests.
    std::optional<UnitId> addUnit(Point centre, const UnitSpec& spec = {}, Refusal* why = nullptr);
    // The same at the nearest free place, wherever it is.
    std::optional<UnitId> addUnitNear(Point centre, const UnitSpec& spec = {}, Refusal* why = nullptr);
    bool removeUnit(UnitId id);

    std::optional<WallId> addWall(Rect area, Refusal* why = nullptr);
    Refusal checkWall(Rect area) const;
    bool removeWall(WallId id);

    // Orders. Unknown numbers and units in the hand are ignored.
    void go(const std::vector<UnitId>& units, Point target);         // replaces what they are doing
    void goAfterwards(const std::vector<UnitId>& units, Point target);  // when the present way is finished
    void stop(const std::vector<UnitId>& units);

    // Moving by hand: the unit stops at walls, resting units and the edge of the world, and slides along them.
    bool grab(UnitId id);
    void drag(UnitId id, Point centre);
    void release(UnitId id);

    // Advances by 1/60 second.
    void step();
    long steps() const;
    bool atRest() const;  // every unit rests

    const std::vector<Wall>& walls() const;
    std::size_t unitCount() const;
    std::vector<UnitId> unitIds() const;
    std::optional<Unit> unit(UnitId id) const;
    // All units, in the order of their numbers.
    std::vector<Unit> units() const;
    // The corners that are still to come; the last one is the target. Empty if the unit has no way.
    std::vector<Point> way(UnitId id) const;
    // The place where the unit rests or is going to rest. No two of these places overlap.
    Point finalPlace(UnitId id) const;
    // Two units that rest and overlap: there are none, this is for tests.
    std::optional<std::pair<UnitId, UnitId>> findOverlap() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace muster
