#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

#include "verlet/task_pool.hpp"
#include "verlet/vec2.hpp"

namespace verlet {

/// Everything that defines a simulation apart from the discs. World checks the ranges given here.
struct Settings {
    double width = 100.0;             ///< size of the box, at least one disc diameter, at most 1e9
    double height = 100.0;            ///< same
    double radius = 0.5;              ///< radius of every disc, 1e-6 to 1e6
    Vec2 gravity{0.0, 10.0};          ///< acceleration; positive y pulls down; each part at most 1e6
    double drag = 0.0;                ///< air drag as a rate per second, 0 to 1000; 0 means none at all
    double restitution = 0.0;         ///< part of the approach speed that comes back after a hit, 0 to 1, see below
    double separation_speed = 20.0;   ///< speed at which overlapping discs part, above 0, at most 1e6, see below
    double frame_seconds = 1.0 / 60;  ///< simulated time of one frame, above 0, at most 1
    int steps_per_frame = 8;          ///< 1 to 1000
    int iterations = 3;               ///< contact iterations per step, 1 to 100
    int max_iterations = 16;          ///< more follow, up to this number, while discs are still much too close

    // Restitution 1 conserves the energy, up to rounding if there is no gravity. Two kinds of hits never bounce: those
    // slower than eight steps of free fall, or discs at rest would tremble, and those of discs that already overlap by
    // more than 2 % of a diameter, or a box with too many discs would boil.

    // Discs that are pushed out of an overlap become no faster than separation_speed, or than the fastest disc of the
    // world if that is more. Hits between discs that have come free can pass on a little more, as in reality; without
    // restitution, a heap that starts at rest without gravity stays below pushed_speed_factor * separation_speed.
    static constexpr double pushed_speed_factor = 1.25;
};

struct Energy {
    double kinetic = 0.0;    ///< sum of v^2 / 2, every disc has mass 1
    double potential = 0.0;  ///< 0 for a disc that gravity cannot pull any further, never negative
    double total() const { return kinetic + potential; }
};

/// Overlaps are given in disc diameters: 0 is a mere touch, 1 means the same place.
struct ContactSummary {
    std::size_t pairs = 0;  ///< pairs closer than one diameter
    double max_overlap = 0.0;
    double mean_overlap = 0.0;  ///< average over these pairs, 0 if there are none
};

/// Equal discs in a closed box, moved with Verlet integration.
///
/// All results are the same bits for any number of threads in the pool: contacts are always solved in the same order,
/// and only contacts that have no disc in common are solved at the same time.
///
/// Invalid arguments are reported with std::invalid_argument, always before anything has been changed.
class World {
public:
    using Id = std::uint32_t;  ///< number of a disc in the order of creation, starting at 0

    static constexpr std::size_t max_discs = 5'000'000;
    static constexpr double max_speed = 1e6;  ///< largest speed that a disc may be created with
    /// Part of the box covered by discs above which it counts as crowded. The densest packing covers 0.907.
    static constexpr double crowded_fraction = 0.85;

    /// `pool` has to live longer than the world. Worlds that are used at the same time need separate pools
    /// to run side by side; sharing one is safe, but then they take turns.
    World(const Settings& settings, TaskPool& pool);
    ~World();
    World(World&&) noexcept;
    World& operator=(World&&) noexcept;

    struct Added {
        Id id = 0;             ///< number of the (first) new disc
        bool crowded = false;  ///< true if the box is now fuller than crowded_fraction
    };

    /// The centre must be inside the box, at least one radius from every wall. Overlap with other discs is allowed.
    Added add(Vec2 position, Vec2 velocity = {});

    /// Adds all of them or, if one is not valid, none.
    Added add(const std::vector<std::pair<Vec2, Vec2>>& positions_and_velocities);

    void advance_frame();  ///< Settings::steps_per_frame steps
    void advance_step();   ///< one step of frame_seconds / steps_per_frame

    const Settings& settings() const;
    std::size_t size() const;
    std::uint64_t steps_done() const;
    double seconds() const;  ///< simulated time, computed from the number of steps

    Vec2 position(Id id) const;  ///< throws std::out_of_range if there is no such disc
    Vec2 velocity(Id id) const;  ///< same

    double covered_fraction(std::size_t extra_discs = 0) const;  ///< area of all discs / area of the box
    bool is_free(Vec2 position) const;  ///< true if a disc fits here, inside the box and without touching another

    Energy energy() const;
    double max_disc_speed() const;
    double rms_speed() const;

    /// The longest way that a disc has gone in one step so far, in diameters. Contacts are looked for once per step, so
    /// above safe_move two discs can fly through each other without a contact. More steps per frame help.
    double longest_move() const;
    static constexpr double safe_move = 0.5;

    ContactSummary contacts() const;
    std::vector<std::pair<Id, Id>> overlapping_pairs() const;  ///< smaller number first, sorted

    /// 64-bit FNV-1a over all discs in the order of creation. Each disc contributes 40 bytes, little-endian:
    /// its number as a 64-bit integer, then x, y, vx, vy as IEEE 754 doubles.
    std::uint64_t checksum() const;

private:
    struct State;
    std::unique_ptr<State> state_;
};

}  // namespace verlet
