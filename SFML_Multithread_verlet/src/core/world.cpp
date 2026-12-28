#include "verlet/world.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <stdexcept>

#include "cell_grid.hpp"
#include "verlet/random.hpp"

namespace verlet {
namespace {

using Id = World::Id;

// A constant, so that the division of work never depends on the number of threads.
constexpr std::size_t discs_per_task = 1024;

// Hits slower than this many steps of free fall do not bounce, or discs at rest would tremble.
constexpr double resting_steps = 8.0;

// A contact is solved well enough if at most this part of a diameter is still missing.
constexpr double tolerance = 0.02;

void require(bool condition, const char* message) {
    if (!condition) throw std::invalid_argument(message);
}

bool in_range(double value, double low, double high) { return value >= low && value <= high; }  // false for NaN

struct Decay {
    double remaining;  // e^-z
    double average;    // (1 - e^-z) / z
};

/// For z >= 0. Uses +, *, / only: std::exp may differ in the last bit between standard libraries, and this value
/// influences every disc.
Decay decay(double z) {
    // A small argument for the series first; then e^-2z = (e^-z)^2 and average(2z) = average(z) (1 + e^-z) / 2.
    int doublings = 0;
    for (; z > 0.25; z *= 0.5) ++doublings;
    double average = 1.0;
    double term = 1.0;
    for (int k = 1; k < 16; ++k) {
        term *= -z / (k + 1);
        average += term;
    }
    double remaining = 1.0 - z * average;
    for (; doublings > 0; --doublings) {
        average *= 0.5 * (1.0 + remaining);
        remaining *= remaining;
    }
    return {remaining, average};
}

/// Two discs in the same place have no direction between them. This one depends on their numbers alone, so it is the
/// same in every run, and swapping the numbers gives exactly the opposite.
Vec2 direction_from_numbers(Id a, Id b) {
    Random random(std::uint64_t{std::min(a, b)} << 32 | std::max(a, b));
    for (;;) {
        const Vec2 v{random.between(-1.0, 1.0), random.between(-1.0, 1.0)};
        const double square = dot(v, v);
        if (square > 0.01 && square <= 1.0) return v * ((a < b ? 1.0 : -1.0) / std::sqrt(square));
    }
}

}  // namespace

struct World::State {
    State(const Settings& s, TaskPool& p) : settings(s), pool(&p) {}

    Settings settings;
    TaskPool* pool;
    double step_seconds = 0.0;
    double half_step_decay = 1.0;  // what drag leaves of a velocity after half a step
    double half_step_gain = 0.0;   // half a step adds this times gravity to a velocity
    double slowest_bounce = 0.0;   // hits with less speed than this do not bounce
    std::uint64_t steps_done = 0;
    double fastest_ever = 0.0;  // in the middle of a step

    // One entry per disc. The order is that of the grid cells at the last step, so neighbours are close in memory.
    std::vector<Vec2> position;
    std::vector<Vec2> velocity;
    std::vector<Id> id;
    std::vector<std::uint32_t> slot_of;  // disc number -> index in the arrays above

    // Working space of one step, in the same order.
    CellGrid grid;
    std::vector<Vec2> guess;                 // where the disc will be after the step; every iteration improves it
    std::vector<std::uint8_t> pushed;        // combination of the bits below
    std::vector<double> fastest_of_range;
    double speed_limit = 0.0;                // for pushed discs
    std::vector<Vec2> spare;                 // target when the arrays are put into another order
    std::vector<Id> spare_id;

    static constexpr std::uint8_t overlapped = 1;  // an old overlap pushes the disc, directly or through others
    static constexpr std::uint8_t squeezed = 2;    // same for an old overlap of more than the tolerance

    double diameter() const { return 2 * settings.radius; }

    template <class Body>
    void for_discs(Body&& body) {
        pool->for_ranges(position.size(), discs_per_task, [&](std::size_t begin, std::size_t end) {
            for (std::size_t i = begin; i < end; ++i) body(i);
        });
    }

    Vec2 clamp_to_box(Vec2 p) const {
        const double r = settings.radius;
        return {std::min(std::max(p.x, r), settings.width - r), std::min(std::max(p.y, r), settings.height - r)};
    }

    /// Exact solution of dv/dt = gravity - drag v over half a step.
    Vec2 after_half_step(Vec2 v) const { return v * half_step_decay + settings.gravity * half_step_gain; }

    /// Where disc i arrives if nothing is in the way, not even a wall.
    Vec2 free_target(std::size_t i) const { return position[i] + velocity[i] * step_seconds; }

    /// Unit vector from disc j to disc i, given the vector between them and its length.
    Vec2 normal(Vec2 delta, double distance, std::size_t i, std::size_t j) const {
        return distance > 1e-12 * diameter() ? delta * (1.0 / distance) : direction_from_numbers(id[i], id[j]);
    }

    bool bouncy() const { return settings.restitution > 0; }

    void step();
    void predict();
    void bounce_off_walls(std::size_t i, Vec2 start_velocity);
    void bounce_off_touched_walls(std::size_t i);
    void sort_discs();
    template <bool bouncy>
    bool solve_contacts();
    void give_speed_back(std::uint32_t i, std::uint32_t j, Vec2 n, double restitution, double missing,
                         bool overlapped_before, Vec2 way_i, Vec2 way_j);
    void finish();
};

void World::State::step() {
    predict();
    sort_discs();
    pushed.assign(position.size(), 0);
    bool solved = false;
    for (int i = 0; i < settings.iterations || (!solved && i < settings.max_iterations); ++i) {
        solved = bouncy() ? solve_contacts<true>() : solve_contacts<false>();
    }
    finish();
    ++steps_done;
}

void World::State::predict() {
    guess.resize(position.size());
    fastest_of_range.assign(position.size() / discs_per_task + 1, 0.0);
    pool->for_ranges(position.size(), discs_per_task, [&](std::size_t begin, std::size_t end) {
        double fastest = 0.0;
        for (std::size_t i = begin; i < end; ++i) {
            const Vec2 start_velocity = velocity[i];
            velocity[i] = after_half_step(start_velocity);
            guess[i] = clamp_to_box(free_target(i));
            fastest = std::max(fastest, dot(velocity[i], velocity[i]));
            if (bouncy()) bounce_off_walls(i, start_velocity);
        }
        fastest_of_range[begin / discs_per_task] = fastest;
    });
    const double fastest = *std::max_element(fastest_of_range.begin(), fastest_of_range.end());
    speed_limit = std::max(settings.separation_speed, std::sqrt(fastest));
    fastest_ever = std::max(fastest_ever, std::sqrt(fastest));
}

/// Turns the velocity of a disc around that would fly through a wall in this step. Only used with restitution.
void World::State::bounce_off_walls(std::size_t i, Vec2 start_velocity) {
    const Vec2 target = free_target(i);
    const auto turn = [&](double& v, double start, double from, double to, double wall, double pull) {
        if (to == wall) return;
        if (std::abs(v) <= slowest_bounce) {
            v = (wall - from) / step_seconds;
            return;
        }
        // The speed at the wall itself: the prediction has gone further and gained or lost speed there. The second half
        // step will add gravity once more, which is taken off here, so that nothing is lost or won with restitution 1.
        const double arriving = std::sqrt(std::max(0.0, start * start + 2.0 * pull * (wall - from)));
        const double leaving = settings.restitution * arriving * half_step_decay;
        v = (to > wall ? -leaving : leaving) - pull * half_step_gain / half_step_decay;
    };
    turn(velocity[i].x, start_velocity.x, position[i].x, target.x, guess[i].x, settings.gravity.x);
    turn(velocity[i].y, start_velocity.y, position[i].y, target.y, guess[i].y, settings.gravity.y);
}

/// The same for a disc at a wall that another disc has just kicked towards it.
void World::State::bounce_off_touched_walls(std::size_t i) {
    const auto turn = [&](double& v, double place, double low, double high, double pull) {
        if (!((place <= low && v < 0.0) || (place >= high && v > 0.0))) return;
        const double gain = pull * half_step_gain;
        v = std::abs(v) <= slowest_bounce ? 0.0 : -settings.restitution * (v + gain) - gain;
    };
    const double r = settings.radius;
    turn(velocity[i].x, guess[i].x, r, settings.width - r, settings.gravity.x);
    turn(velocity[i].y, guess[i].y, r, settings.height - r, settings.gravity.y);
}

void World::State::sort_discs() {
    grid.sort(*pool, guess, id, settings.width, settings.height, diameter());
    const std::vector<std::uint32_t>& order = grid.order();
    const auto reorder = [&](auto& values, auto& target) {
        target.resize(values.size());
        for_discs([&](std::size_t k) { target[k] = values[order[k]]; });
        values.swap(target);
    };
    reorder(position, spare);
    reorder(velocity, spare);
    reorder(guess, spare);
    reorder(id, spare_id);
    for_discs([&](std::size_t k) { slot_of[id[k]] = static_cast<std::uint32_t>(k); });
}

/// Goes through all contacts once and corrects both discs of each by the same amount, so contacts keep the total
/// momentum. Later contacts already see the corrections of earlier ones (Gauss-Seidel), which carries the weight of a
/// pile through many layers at once. The order of the contacts is fixed, see CellGrid::for_each_pair().
///
/// Coming closer during this step is undone completely. An overlap that was there before the step shrinks at limited
/// speed only: otherwise a crowded start would explode.
///
/// Without restitution the velocity follows from the way that a disc has really gone, see finish(). With restitution
/// give_speed_back() keeps the velocities up to date.
///
/// Returns false if a contact was still far from solved when its turn came.
template <bool bouncy>
bool World::State::solve_contacts() {
    const double full = diameter();
    const double reach = full * full;
    const double tight = reach * (1.0 - tolerance) * (1.0 - tolerance);
    const double largest_push = settings.separation_speed * step_seconds;
    // Threads only ever clear this flag, so it does not matter which of them comes first. They look before they write,
    // because every write would take the memory around it away from the other processors.
    std::atomic<bool> solved{true};
    grid.for_each_pair(*pool, [&](std::uint32_t i, std::uint32_t j) {
        const Vec2 delta = guess[i] - guess[j];
        const double square = dot(delta, delta);
        if (square >= reach) return;

        double wanted = full;  // the distance to reach in this step
        const Vec2 delta_before = position[i] - position[j];
        const double square_before = dot(delta_before, delta_before);
        if (square_before < reach) {
            wanted = std::min(full, std::sqrt(square_before) + largest_push);
            pushed[i] |= square_before < tight ? overlapped | squeezed : overlapped;
        }
        if ((pushed[i] | pushed[j]) != 0) pushed[i] = pushed[j] = pushed[i] | pushed[j];
        if (square >= wanted * wanted) return;
        const double distance = std::sqrt(square);
        const double missing = wanted - distance;
        if (missing <= 0.0) return;  // the root has rounded the difference away
        if (missing > tolerance * full && solved.load(std::memory_order_relaxed)) {
            solved.store(false, std::memory_order_relaxed);
        }
        const Vec2 n = normal(delta, distance, i, j);
        const Vec2 half = n * (0.5 * missing);
        const Vec2 before_i = guess[i];
        const Vec2 before_j = guess[j];
        guess[i] = clamp_to_box(before_i + half);
        guess[j] = clamp_to_box(before_j - half);
        if constexpr (bouncy) {
            // A box with more discs than it can hold must not turn their overlaps into more and more speed.
            const double restitution = square_before < tight ? 0.0 : settings.restitution;
            give_speed_back(i, j, n, restitution, missing, square_before < reach, guess[i] - before_i,
                            guess[j] - before_j);
        }
    });
    return solved.load(std::memory_order_relaxed);
}

/// Changes the velocities of two discs that have just been moved apart by `missing`, disc i by `way_i` along n and disc
/// j by `way_j` against it.
///
/// Discs that fly into each other bounce like two balls that are alone in the world, one pair after the other. This
/// never adds energy, and with restitution 1 it takes none away, however many hits a disc has in one step.
///
/// Discs that hardly approach each other lose this approach. If they overlapped before, one carries the weight of the
/// other, and the whole push counts as motion, as it does without restitution.
///
/// What remains of the push comes from the hits of others. It counts in full for restitution 0, or a pile would give
/// way under a hard impact, and not at all for restitution 1, where it would be energy from nothing.
void World::State::give_speed_back(std::uint32_t i, std::uint32_t j, Vec2 n, double restitution, double missing,
                                   bool overlapped_before, Vec2 way_i, Vec2 way_j) {
    const double approach = -dot(velocity[i] - velocity[j], n);
    const double push = missing / step_seconds;
    double counting = push;  // the part of the push that becomes motion
    if (approach > slowest_bounce) {
        const double bounce = (1.0 + restitution) * approach;
        velocity[i] = velocity[i] + n * (0.5 * bounce);
        velocity[j] = velocity[j] - n * (0.5 * bounce);
        counting = (1.0 - restitution) * std::max(0.0, push - bounce);
    } else if (approach < 0.0 || !overlapped_before) {
        const double stop = std::min(push, std::max(approach, 0.0));
        counting = stop + (1.0 - restitution) * (push - stop);
    }
    const double speed_per_way = counting / missing;
    velocity[i] = velocity[i] + way_i * speed_per_way;
    velocity[j] = velocity[j] + way_j * speed_per_way;
    bounce_off_touched_walls(i);
    bounce_off_touched_walls(j);
}

void World::State::finish() {
    const double per_second = 1.0 / step_seconds;
    // Many neighbours that push together out of an overlap must not throw a disc away.
    const auto part_within_limit = [&](Vec2 v) {
        const double square = dot(v, v);
        return square > speed_limit * speed_limit ? speed_limit / std::sqrt(square) : 1.0;
    };
    for_discs([&](std::size_t i) {
        const Vec2 way = guess[i] - position[i];
        double part = 1.0;  // of the way
        if (bouncy()) {
            if (pushed[i] != 0) part = part_within_limit(way * per_second);
            if ((pushed[i] & squeezed) != 0) velocity[i] = velocity[i] * part_within_limit(velocity[i]);
        } else if (guess[i] != free_target(i)) {  // a disc that met nothing keeps its velocity to the last bit
            velocity[i] = way * per_second;
            if (pushed[i] != 0) part = part_within_limit(velocity[i]);
            velocity[i] = velocity[i] * part;
        }
        if (part < 1.0) guess[i] = clamp_to_box(position[i] + way * part);
        position[i] = guess[i];
        velocity[i] = after_half_step(velocity[i]);
    });
}

// ---------------------------------------------------------------------------------------------------------------------

World::World(const Settings& s, TaskPool& pool) {
    require(in_range(s.radius, 1e-6, 1e6), "the disc radius must be between 1e-6 and 1e6");
    require(in_range(s.width, 2 * s.radius, 1e9) && in_range(s.height, 2 * s.radius, 1e9),
            "the box must hold at least one disc and be at most 1e9 wide and high");
    require(in_range(s.gravity.x, -1e6, 1e6) && in_range(s.gravity.y, -1e6, 1e6),
            "each part of the gravity must be between -1e6 and 1e6");
    require(in_range(s.drag, 0, 1000), "the drag must be between 0 and 1000 per second");
    require(in_range(s.restitution, 0, 1), "the restitution must be between 0 and 1");
    require(in_range(s.separation_speed, 1e-6, 1e6), "the separation speed must be between 1e-6 and 1e6");
    require(in_range(s.frame_seconds, 1e-9, 1), "the frame time must be between 1e-9 and 1 second");
    require(s.steps_per_frame >= 1 && s.steps_per_frame <= 1000, "the steps per frame must be between 1 and 1000");
    require(s.iterations >= 1 && s.iterations <= 100, "the contact iterations must be between 1 and 100");
    require(s.max_iterations >= s.iterations && s.max_iterations <= 100,
            "the largest number of contact iterations must be between the smallest and 100");

    state_ = std::make_unique<State>(s, pool);
    state_->step_seconds = s.frame_seconds / s.steps_per_frame;
    const Decay half_step = decay(s.drag * (0.5 * state_->step_seconds));
    state_->half_step_decay = half_step.remaining;
    state_->half_step_gain = 0.5 * state_->step_seconds * half_step.average;
    state_->slowest_bounce = resting_steps * std::sqrt(dot(s.gravity, s.gravity)) * state_->step_seconds;
}

World::~World() = default;
World::World(World&&) noexcept = default;
World& World::operator=(World&&) noexcept = default;

World::Added World::add(Vec2 position, Vec2 velocity) { return add({{position, velocity}}); }

World::Added World::add(const std::vector<std::pair<Vec2, Vec2>>& discs) {
    State& s = *state_;
    const double r = s.settings.radius;
    require(discs.size() <= max_discs - size(), "a world holds at most 5000000 discs");
    for (const auto& [position, velocity] : discs) {
        require(in_range(position.x, r, s.settings.width - r) && in_range(position.y, r, s.settings.height - r),
                "a disc must lie completely inside the box");
        require(in_range(velocity.x, -max_speed, max_speed) && in_range(velocity.y, -max_speed, max_speed),
                "each part of a velocity must be between -1e6 and 1e6");
    }

    const Added added{static_cast<Id>(size()), covered_fraction(discs.size()) > crowded_fraction};
    // Get all memory first: if it runs out, it does so before anything has changed. Growing by half at least keeps
    // many calls with few discs fast.
    const std::size_t needed = size() + discs.size();
    const std::size_t room = needed + needed / 2;
    const auto make_room = [&](auto& values) {
        if (values.capacity() < needed) values.reserve(room);
    };
    make_room(s.position);
    make_room(s.velocity);
    make_room(s.id);
    make_room(s.slot_of);
    // New discs go to the end until the next step sorts them in, so the place of a new disc is also its number.
    for (const auto& [position, velocity] : discs) {
        const Id id = static_cast<Id>(size());
        s.position.push_back(position);
        s.velocity.push_back(velocity);
        s.id.push_back(id);
        s.slot_of.push_back(id);
    }
    return added;
}

void World::advance_step() { state_->step(); }

void World::advance_frame() {
    for (int i = 0; i < state_->settings.steps_per_frame; ++i) state_->step();
}

const Settings& World::settings() const { return state_->settings; }
std::size_t World::size() const { return state_->position.size(); }
std::uint64_t World::steps_done() const { return state_->steps_done; }

double World::seconds() const {
    return static_cast<double>(state_->steps_done) * state_->settings.frame_seconds / state_->settings.steps_per_frame;
}

Vec2 World::position(Id id) const { return state_->position[state_->slot_of.at(id)]; }
Vec2 World::velocity(Id id) const { return state_->velocity[state_->slot_of.at(id)]; }

double World::covered_fraction(std::size_t extra_discs) const {
    constexpr double pi = 3.14159265358979323846;
    const Settings& s = state_->settings;
    return static_cast<double>(size() + extra_discs) * pi * s.radius * s.radius / (s.width * s.height);
}

bool World::is_free(Vec2 p) const {
    if (state_->clamp_to_box(p) != p) return false;
    const double reach = state_->diameter() * state_->diameter();
    return std::none_of(state_->position.begin(), state_->position.end(), [&](Vec2 other) {
        const Vec2 delta = p - other;
        return dot(delta, delta) < reach;
    });
}

// The sums below run over the stored order in one thread. That order is unique, so the sums are, too.

Energy World::energy() const {
    const Settings& s = state_->settings;
    const Vec2 lowest{s.gravity.x > 0 ? s.width - s.radius : s.radius,
                      s.gravity.y > 0 ? s.height - s.radius : s.radius};
    Energy sum;
    for (std::size_t i = 0; i < size(); ++i) {
        sum.kinetic += 0.5 * dot(state_->velocity[i], state_->velocity[i]);
        sum.potential += dot(s.gravity, lowest - state_->position[i]);
    }
    return sum;
}

double World::max_disc_speed() const {
    double largest = 0.0;
    for (const Vec2 v : state_->velocity) largest = std::max(largest, dot(v, v));
    return std::sqrt(largest);
}

double World::longest_move() const { return state_->fastest_ever * state_->step_seconds / state_->diameter(); }

double World::rms_speed() const {
    return size() == 0 ? 0.0 : std::sqrt(2.0 * energy().kinetic / static_cast<double>(size()));
}

std::vector<std::pair<World::Id, World::Id>> World::overlapping_pairs() const {
    const State& s = *state_;
    const double reach = s.diameter() * s.diameter();
    std::vector<std::pair<Id, Id>> pairs;
    CellGrid grid;
    TaskPool alone(1);
    grid.sort(*s.pool, s.position, s.id, s.settings.width, s.settings.height, s.diameter());
    grid.for_each_pair(alone, [&](std::uint32_t i, std::uint32_t j) {
        const std::uint32_t a = grid.order()[i];
        const std::uint32_t b = grid.order()[j];
        const Vec2 delta = s.position[a] - s.position[b];
        if (dot(delta, delta) < reach) pairs.emplace_back(std::min(s.id[a], s.id[b]), std::max(s.id[a], s.id[b]));
    });
    std::sort(pairs.begin(), pairs.end());
    return pairs;
}

ContactSummary World::contacts() const {
    ContactSummary summary;
    double sum = 0.0;
    for (const auto& [a, b] : overlapping_pairs()) {
        const Vec2 delta = position(a) - position(b);
        const double overlap = 1.0 - std::sqrt(dot(delta, delta)) / state_->diameter();
        summary.max_overlap = std::max(summary.max_overlap, overlap);
        sum += overlap;
        ++summary.pairs;
    }
    if (summary.pairs != 0) summary.mean_overlap = sum / static_cast<double>(summary.pairs);
    return summary;
}

std::uint64_t World::checksum() const {
    std::uint64_t hash = 0xCBF29CE484222325u;
    const auto add_bytes = [&hash](std::uint64_t value) {
        for (int shift = 0; shift < 64; shift += 8) hash = (hash ^ ((value >> shift) & 0xFF)) * 0x100000001B3u;
    };
    const auto add_double = [&](double value) {
        static_assert(sizeof(double) == sizeof(std::uint64_t));
        std::uint64_t bits = 0;
        std::memcpy(&bits, &value, sizeof bits);
        add_bytes(bits);
    };
    for (Id id = 0; id < size(); ++id) {
        const Vec2 p = position(id);
        const Vec2 v = velocity(id);
        add_bytes(id);
        add_double(p.x);
        add_double(p.y);
        add_double(v.x);
        add_double(v.y);
    }
    return hash;
}

}  // namespace verlet
