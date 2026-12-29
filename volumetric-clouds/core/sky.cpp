#include "sky.hpp"

#include "phase.hpp"
#include "random.hpp"

namespace nimbus {
namespace {

constexpr double planet = 6360;  // radius
constexpr double top = 100;      // height of the atmosphere
constexpr double airScale = 8;
constexpr double hazeScale = 1.2;
const Vec3 airScattering{5.8e-3, 13.6e-3, 33.1e-3};  // per kilometre at the ground
constexpr double hazeScattering = 4e-3;
constexpr double hazeExtinction = 4.4e-3;
const Vec3 ozoneAbsorption{0.65e-3, 1.88e-3, 0.085e-3};
constexpr double hazeForward = 0.76;

// The distance from a height, in a direction with this sine of the elevation, to the sphere at the other height.
double wayTo(double height, double up, double other) {
    const double r = planet + height;
    const double inside = r * r * (up * up - 1) + (planet + other) * (planet + other);
    return inside < 0 ? -1 : -r * up + std::sqrt(inside);
}
double heightAfter(double height, double up, double way) {
    const double r = planet + height;
    return std::max(0.0, std::sqrt(r * r + way * way + 2 * r * way * up) - planet);
}
// The sine of the elevation of the horizon; it is negative above the ground.
double horizonAt(double height) {
    const double q = planet / (planet + height);
    return -std::sqrt(std::max(0.0, 1 - q * q));
}

}  // namespace

Vec3 directionOf(double elevation, double azimuth) {
    const double e = radians(elevation);
    const double a = radians(azimuth);
    return {std::cos(e) * std::sin(a), std::sin(e), std::cos(e) * std::cos(a)};
}

Atmosphere::Density Atmosphere::densityAt(double height) {
    return {std::exp(-height / airScale), std::exp(-height / hazeScale), std::max(0.0, 1 - std::abs(height - 25) / 15)};
}
Vec3 Atmosphere::extinction(const Density& d) { return airScattering * d.air + all(hazeExtinction * d.haze) + ozoneAbsorption * d.ozone; }

// The table is finer near the ground and near the horizon, where the values change most.
Atmosphere::Atmosphere() {
    constexpr int steps = 64;
    for (int h = 0; h < heights; ++h) {
        const double height = top * std::pow(static_cast<double>(h) / (heights - 1), 2);
        const double horizon = horizonAt(height);
        for (int d = 0; d < directions; ++d) {
            const double up = horizon + (1 - horizon) * std::pow(static_cast<double>(d) / (directions - 1), 2);
            const double way = std::max(0.0, wayTo(height, up, top));
            Vec3 depth;
            for (int s = 0; s < steps; ++s) {
                // Longer and longer steps: most of the air is near the ground.
                const double from = way * std::pow(static_cast<double>(s) / steps, 2);
                const double to = way * std::pow(static_cast<double>(s + 1) / steps, 2);
                depth += extinction(densityAt(heightAfter(height, up, 0.5 * (from + to)))) * (to - from);
            }
            table_.push_back(exp(depth * -1));
        }
    }
}

Vec3 Atmosphere::transmittance(double height, double up) const {
    height = std::clamp(height, 0.0, top);
    const double horizon = horizonAt(height);
    const double visible = ramp(-0.012, 0.012, up - horizon);
    if (visible == 0) return {};
    const double h = std::sqrt(height / top) * (heights - 1);
    const double d = std::sqrt(unit((up - horizon) / (1 - horizon))) * (directions - 1);
    const int row = std::min(static_cast<int>(h), heights - 2);
    const int column = std::min(static_cast<int>(d), directions - 2);
    const Vec3* at = &table_[static_cast<std::size_t>(row * directions + column)];
    return mix(mix(at[0], at[1], d - column), mix(at[directions], at[directions + 1], d - column), h - row) * visible;
}

Vec3 Atmosphere::radiance(double height, const Vec3& direction, const Vec3& toSun) const {
    constexpr int steps = 32;
    height = std::clamp(height, lowest, highest);
    double way = wayTo(height, direction.y, top);
    if (direction.y < horizonAt(height)) {  // the ray ends at the ground
        const double r = planet + height;
        way = -r * direction.y - std::sqrt(std::max(0.0, r * r * (direction.y * direction.y - 1) + planet * planet));
    }
    way = std::max(0.0, way);
    const double angle = dot(direction, toSun);
    const double airPhase = 3 / (16 * pi) * (1 + angle * angle);
    const double hazePhase = henyeyGreenstein(hazeForward, angle);
    Vec3 light;
    Vec3 through = all(1);
    for (int s = 0; s < steps; ++s) {
        const double from = way * std::pow(static_cast<double>(s) / steps, 2);
        const double to = way * std::pow(static_cast<double>(s + 1) / steps, 2);
        const double middle = 0.5 * (from + to);
        // Seen from this place the vertical is another one.
        const Vec3 place = Vec3{0, planet + height, 0} + direction * middle;
        const double radius = length(place);
        const Density density = densityAt(std::max(0.0, radius - planet));
        const Vec3 weak = exp(extinction(density) * (from - to));
        const Vec3 sent = airScattering * (density.air * airPhase) + all(hazeScattering * density.haze * hazePhase);
        const Vec3 sun = transmittance(radius - planet, dot(place, toSun) / radius);
        // Exact for constant density in the step.
        light += through * sun * sent * ((all(1) - weak) / extinction(density));
        through *= weak;
    }
    return light;
}

const Atmosphere& atmosphere() {
    static const Atmosphere only;
    return only;
}

double sunDisc(const Vec3& direction, const Vec3& toSun, double radius, double pixel) {
    const double angle = length(direction - toSun);  // near enough for small angles, and exact near 0
    const double edge = std::max(0.1 * radius, 0.5 * pixel);
    return 1 - ramp(radius - edge, radius + edge, angle);
}

StarCell starCellOf(const Vec3& d) {
    const Vec3 size{std::abs(d.x), std::abs(d.y), std::abs(d.z)};
    const int axis = size.x >= size.y && size.x >= size.z ? 0 : size.y >= size.z ? 1 : 2;
    const double u = d[(axis + 1) % 3] / size[axis];
    const double v = d[(axis + 2) % 3] / size[axis];
    const auto cell = [](double w) { return std::clamp(static_cast<int>((w * 0.5 + 0.5) * starCells), 0, starCells - 1); };
    return {axis * 2 + (d[axis] < 0 ? 1 : 0), cell(u), cell(v)};
}

Star starIn(const StarCell& cell, std::uint32_t seed) {
    const std::uint32_t base = scramble(scramble(seed, 0x57A5U), static_cast<std::uint32_t>(cell.face), static_cast<std::uint32_t>(cell.column), static_cast<std::uint32_t>(cell.row));
    Star star;
    star.exists = fractionOf(scramble(base, 1)) < starShare;
    // Not near the edge of the cell, so that its light stays inside.
    const auto place = [&](int index, std::uint32_t number) { return (index + 0.25 + 0.5 * fractionOf(scramble(base, number))) / starCells * 2 - 1; };
    const int axis = cell.face / 2;
    star.direction[axis] = cell.face % 2 ? -1 : 1;
    star.direction[(axis + 1) % 3] = place(cell.column, 2);
    star.direction[(axis + 2) % 3] = place(cell.row, 3);
    star.direction = normalize(star.direction);
    // A few bright ones among many weak ones.
    star.brightness = 0.04 + std::pow(fractionOf(scramble(base, 4)), 8);
    star.warmth = fractionOf(scramble(base, 5));
    return star;
}

Vec3 starLight(const Vec3& direction, std::uint32_t seed, double pixel) {
    constexpr double smallest = 0.0008;
    const Star star = starIn(starCellOf(direction), seed);
    if (!star.exists) return {};
    const double radius = std::clamp(pixel, smallest, 0.004);
    const double here = 1 - ramp(0, radius, length(direction - star.direction));
    const double weaker = smallest * smallest / (radius * radius);
    return mix(Vec3{0.75, 0.85, 1.1}, Vec3{1.2, 0.95, 0.7}, star.warmth) * (star.brightness * here * mix(1, weaker, 0.6));
}

double nightAt(double sunElevation) { return ramp(4, 12, -sunElevation); }

}  // namespace nimbus
