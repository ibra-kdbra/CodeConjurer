#include "verlet/scene.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace verlet {
namespace {

// The jet enters as one column of discs per frame. In one frame a column moves on by this many diameters, so the next
// one finds its place free again.
constexpr double jet_spacing = 1.08;
constexpr double jet_rise = 0.15;  // upward part of the speed, so that the jet draws an arc

constexpr double block_gap = 1.05;   // distance of neighbours in the block, in diameters
constexpr double gas_speed = 12.0;   // largest speed along each axis
constexpr double rain_speed = 4.0;

using Discs = std::vector<std::pair<Vec2, Vec2>>;

[[noreturn]] void too_many(const char* reason, std::size_t most) {
    throw std::invalid_argument(std::string("too many discs: ") + reason + ", at most " + std::to_string(most) +
                                " in a box of this size");
}

/// How many discs of the given spacing fit side by side into `length`. Never more than anybody could need, so that
/// places can be multiplied without an overflow.
std::size_t places(double length, double diameter, double spacing) {
    if (length < diameter) return 0;
    return 1 + static_cast<std::size_t>(std::min((length - diameter) / spacing, double{World::max_discs}));
}

const SceneOptions& checked(const SceneOptions& options) {
    if (options.discs < 1 || options.discs > World::max_discs) {
        throw std::invalid_argument("the number of discs must be between 1 and " + std::to_string(World::max_discs));
    }
    return options;
}

}  // namespace

const char* name_of(SceneKind kind) {
    switch (kind) {
        case SceneKind::jet: return "jet";
        case SceneKind::block: return "block";
        case SceneKind::rain: return "rain";
        case SceneKind::gas: return "gas";
    }
    return "unknown";
}

std::optional<SceneKind> scene_from_name(std::string_view name) {
    for (const SceneKind kind : all_scenes) {
        if (name == name_of(kind)) return kind;
    }
    return std::nullopt;
}

SceneOptions scene_defaults(SceneKind kind) {
    SceneOptions options;
    options.kind = kind;
    options.settings.width = 120.0;
    options.settings.height = 80.0;
    if (kind == SceneKind::gas) options.settings.gravity = {0.0, 0.0};
    return options;
}

Scene::Scene(const SceneOptions& options, TaskPool& pool)
    : options_(checked(options)), world_(options.settings, pool), random_(options.seed) {
    if (world_.covered_fraction(options.discs) > World::crowded_fraction) {
        const double per_disc = world_.covered_fraction(1);
        too_many("a scene covers 85 % of the box or less",
                 static_cast<std::size_t>(World::crowded_fraction / per_disc));
    }
    if (options.kind == SceneKind::block) fill_block();
    if (options.kind == SceneKind::gas) fill_gas();
}

void Scene::advance_frame() {
    if (!paused_adding && room_left()) {
        if (options_.kind == SceneKind::jet) add_jet();
        if (options_.kind == SceneKind::rain) add_rain();
    }
    world_.advance_frame();
    ++frames_done_;
}

void Scene::fill_block() {
    // Rows shifted by half a disc, the densest pattern. As narrow as possible, but at least two fifths of the box.
    const Settings& s = world_.settings();
    const double diameter = 2 * s.radius;
    const double pitch = diameter * block_gap;
    double shift = 0.5;
    double row_height = pitch * std::sqrt(0.75);
    const std::size_t most_rows = places(s.height, diameter, row_height);
    const std::size_t most_columns = places(s.width - shift * pitch, diameter, pitch);
    const std::size_t needed = (options_.discs + most_rows - 1) / most_rows;
    std::size_t columns = std::min(most_columns, std::max(needed, places(0.4 * s.width, diameter, pitch)));
    if (needed > most_columns) {
        // In a very flat or very narrow box, a single row or column without a shift may still have room.
        const std::size_t one_row = places(s.width, diameter, pitch);
        const std::size_t one_column = places(s.height, diameter, pitch);
        if (options_.discs > std::max(one_row, one_column)) {
            too_many("the block is a regular pattern", std::max({one_row, one_column, most_rows * most_columns}));
        }
        columns = options_.discs <= one_row ? one_row : 1;
        shift = 0.0;
        row_height = pitch;
    }
    const std::size_t rows = (options_.discs + columns - 1) / columns;

    const double block_width = diameter + (static_cast<double>(columns) - 1.0 + shift) * pitch;
    const double block_height = diameter + static_cast<double>(rows - 1) * row_height;
    const Vec2 corner{0.5 * (s.width - block_width) + s.radius, 0.3 * (s.height - block_height) + s.radius};
    // A tiny random sideways offset per disc. Without it the block would come down as one perfect crystal.
    const double shake = 0.5 * (block_gap - 1.0) * diameter;

    Discs discs;
    discs.reserve(options_.discs);
    for (std::size_t i = 0; i < options_.discs; ++i) {
        const std::size_t row = rows - 1 - i / columns;  // from the bottom row upwards
        const double shifted = static_cast<double>(i % columns) + (row % 2 == 0 ? 0.0 : shift);
        const Vec2 offset{random_.between(-shake, shake), 0.0};
        Vec2 place = corner + Vec2{shifted * pitch, static_cast<double>(row) * row_height} + offset;
        place.x = std::min(std::max(place.x, s.radius), s.width - s.radius);
        place.y = std::min(std::max(place.y, s.radius), s.height - s.radius);
        discs.emplace_back(place, Vec2{});
    }
    world_.add(discs);
}

void Scene::fill_gas() {
    // One disc somewhere inside each field of a board that covers the whole box.
    const Settings& s = world_.settings();
    const double diameter = 2 * s.radius;
    const std::size_t most_columns = places(s.width, diameter, diameter);
    const std::size_t most_rows = places(s.height, diameter, diameter);
    if (options_.discs > most_columns * most_rows) {
        too_many("the gas starts in a regular pattern", most_columns * most_rows);
    }
    const double wanted = std::sqrt(static_cast<double>(options_.discs) * s.width / s.height);
    std::size_t columns = std::min(most_columns, std::max<std::size_t>(1, static_cast<std::size_t>(wanted)));
    while ((options_.discs + columns - 1) / columns > most_rows) ++columns;
    const std::size_t rows = (options_.discs + columns - 1) / columns;
    const Vec2 field{s.width / static_cast<double>(columns), s.height / static_cast<double>(rows)};

    Discs discs;
    discs.reserve(options_.discs);
    const auto inside = [&](std::size_t index, double size, double limit) {
        const double low = static_cast<double>(index) * size + s.radius;
        const double place = low + std::max(0.0, size - diameter) * random_.unit();
        return std::min(std::max(place, s.radius), limit - s.radius);
    };
    for (std::size_t i = 0; i < options_.discs; ++i) {
        // One draw per statement: the order in which a compiler evaluates the parts of an expression is its own choice.
        Vec2 place;
        Vec2 speed;
        place.x = inside(i % columns, field.x, s.width);
        place.y = inside(i / columns, field.y, s.height);
        speed.x = random_.between(-gas_speed, gas_speed);
        speed.y = random_.between(-gas_speed, gas_speed);
        discs.emplace_back(place, speed);
    }
    world_.add(discs);
}

void Scene::add_jet() {
    const Settings& s = world_.settings();
    const double diameter = 2 * s.radius;
    const std::size_t column = std::clamp<std::size_t>(places(s.height, diameter, diameter) / 8, 1, 12);
    const double pitch = diameter * 1.02;
    const double speed = std::min(jet_spacing * diameter / s.frame_seconds, World::max_speed);
    for (std::size_t i = 0; i < column && room_left(); ++i) {
        const Vec2 place{s.width - s.radius, s.radius + static_cast<double>(i) * pitch};
        // The random part keeps the columns from being exact copies of each other.
        const double rise = -jet_rise * speed * random_.unit();
        if (place.y <= s.height - s.radius && world_.is_free(place)) world_.add(place, {-speed, rise});
    }
}

void Scene::add_rain() {
    const Settings& s = world_.settings();
    const double diameter = 2 * s.radius;
    const std::size_t drops = std::min<std::size_t>(places(s.width, diameter, diameter) / 12 + 1, 1000);
    const double lowest = std::min(s.radius + 4 * diameter, s.height - s.radius);
    for (std::size_t i = 0; i < drops && room_left(); ++i) {
        Vec2 place;
        place.x = random_.between(s.radius, s.width - s.radius);
        place.y = random_.between(s.radius, lowest);
        if (world_.is_free(place)) world_.add(place, {0.0, rain_speed});
    }
}

}  // namespace verlet
