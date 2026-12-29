#include "core/shape.hpp"

#include <algorithm>

#include "core/turns.hpp"

namespace marble {
namespace {

vec3 normalOf(const vec4& mirror) { return {mirror.x, mirror.y, mirror.z}; }

// The folding of one point, with a note of which mirrors were used, so that it can be undone.
struct Folding {
    vec3 end;
    real size = 1;
    real steady = 1e300;  // distance to the nearest mirror: so far around the point the same mirrors are used
    std::array<std::uint8_t, mostRounds> used{};
};

Folding fold(const Landscape& land, vec3 q) {
    Folding folding;
    for (int round = 0; round < land.foldRounds; ++round) {
        std::uint8_t used = 0;
        for (int m = 0; m < land.mirrorCount; ++m) {
            const vec3 normal = normalOf(land.mirror[m]);
            const real behind = dot(normal, q) - land.mirror[m].w;
            folding.steady = min(folding.steady, abs(behind) * folding.size);
            if (behind < 0.0) {
                q -= normal * (2.0 * behind);
                used = static_cast<std::uint8_t>(used | (1u << m));
            }
        }
        folding.used[static_cast<std::size_t>(round)] = used;
        q = vec3(dot(land.turnX, q), dot(land.turnY, q), dot(land.turnZ, q)) + land.shift;
        folding.size *= land.shrink;
    }
    folding.end = q;
    return folding;
}

vec3 turnedBack(const Landscape& land, const vec3& q) {
    return (land.turnX * q.x + land.turnY * q.y + land.turnZ * q.z) * (land.shrink * land.shrink);
}

vec3 unfoldPoint(const Landscape& land, const Folding& folding, vec3 q) {
    for (int round = land.foldRounds - 1; round >= 0; --round) {
        q = turnedBack(land, q - land.shift);
        for (int m = land.mirrorCount - 1; m >= 0; --m) {
            if (folding.used[static_cast<std::size_t>(round)] >> m & 1) {
                const vec3 normal = normalOf(land.mirror[m]);
                q -= normal * (2.0 * (dot(normal, q) - land.mirror[m].w));
            }
        }
    }
    return q;
}

vec3 unfoldWay(const Landscape& land, const Folding& folding, vec3 way) {
    for (int round = land.foldRounds - 1; round >= 0; --round) {
        way = turnedBack(land, way);
        for (int m = land.mirrorCount - 1; m >= 0; --m) {
            if (folding.used[static_cast<std::size_t>(round)] >> m & 1) {
                way = reflect(way, normalOf(land.mirror[m]));
            }
        }
    }
    return normalize(way);
}

struct Leaf {
    real distance;
    vec3 outward;
};

Leaf leafAt(const Landscape& land, const vec3& q) {
    const vec3 beyond = abs(q) - land.leafHalf;
    vec3 way = max(beyond, 0.0);
    real d = length(way);
    if (d > 0.0) {
        way = way / d;
    } else if (beyond.x >= beyond.y && beyond.x >= beyond.z) {
        way = {1, 0, 0};
        d = beyond.x;
    } else if (beyond.y >= beyond.z) {
        way = {0, 1, 0};
        d = beyond.y;
    } else {
        way = {0, 0, 1};
        d = beyond.z;
    }
    const vec3 side(q.x < 0 ? -1.0 : 1.0, q.y < 0 ? -1.0 : 1.0, q.z < 0 ? -1.0 : 1.0);
    return {d - land.leafRound, way * side};
}

enum class Part { folded, plane, rim, ball };

// Which part of the solid decides the distance at p; the same choice as `trimmed` in landscape.glsl.
// `other` is the distance to the part that was added and is farther away.
Part deciding(const Landscape& land, const vec3& p, real& d, real& other) {
    Part part = Part::folded;
    other = 1e300;
    const auto take = [&](real distance, Part which) {
        d = distance;
        part = which;
    };
    const auto add = [&](real distance, Part which) {
        other = max(d, distance);
        if (distance < d) take(distance, which);
    };
    if (land.cutKind == 1 && p.y - land.cutSize > d) take(p.y - land.cutSize, Part::plane);
    if (land.cutKind == 2 && length(p) - land.cutSize > d) take(length(p) - land.cutSize, Part::ball);
    if (land.coreKind == 1) {
        const real above = p.y - land.coreSize;
        const real beside = length({p.x, 0, p.z}) - land.coreWide;
        add(max(above, beside), above >= beside ? Part::plane : Part::rim);
    }
    if (land.coreKind == 2) add(length(p) - land.coreSize, Part::ball);
    return part;
}

}  // namespace

Landscape Shape::at(real step) const {
    vec3 angles = turn;
    vec3 moved = shift;
    if (moves()) {
        const real swing = onCircle(step / (swingPeriod * stepsPerSecond)).sine;
        angles += swingTurn * swing;
        moved += swingShift * swing;
    }

    Landscape land;
    land.foldRounds = rounds;
    land.mirrorCount = mirrorCount;
    for (int m = 0; m < mirrorCount; ++m) {
        const Mirror& from = mirrors[static_cast<std::size_t>(m)];
        land.mirror[m] = {from.normal.x, from.normal.y, from.normal.z, from.distance};
    }
    const SineCosine a = onCircle(angles.x / 360.0);
    const SineCosine b = onCircle(angles.y / 360.0);
    const SineCosine c = onCircle(angles.z / 360.0);
    // Columns: where the axes go when turned about x, then y, then z.
    const auto turned = [&](vec3 v) {
        v = {v.x, v.y * a.cosine - v.z * a.sine, v.y * a.sine + v.z * a.cosine};
        v = {v.x * b.cosine + v.z * b.sine, v.y, v.z * b.cosine - v.x * b.sine};
        return vec3(v.x * c.cosine - v.y * c.sine, v.x * c.sine + v.y * c.cosine, v.z);
    };
    const vec3 x = turned({1, 0, 0}) * scale;
    const vec3 y = turned({0, 1, 0}) * scale;
    const vec3 z = turned({0, 0, 1}) * scale;
    land.turnX = {x.x, y.x, z.x};
    land.turnY = {x.y, y.y, z.y};
    land.turnZ = {x.z, y.z, z.z};
    land.shift = moved;
    land.shrink = 1.0 / scale;
    land.leafHalf = leafHalf;
    land.leafRound = leafRound;
    land.cutKind = static_cast<int>(cut);
    land.cutSize = cutSize;
    land.coreKind = static_cast<int>(core);
    land.coreSize = coreSize;
    land.coreWide = coreWide;
    return land;
}

void Solid::clearances(const vec3* points, int count, real* results) const {
    using Pair = lanes::real::Pair;
    for (int first = 0; first < count; first += lanes::laneCount) {
        const auto at = [&](int lane) -> const vec3& { return points[std::min(first + lane, count - 1)]; };
        const vec3 &p = at(0), &q = at(1), &r = at(2), &s = at(3);
        const lanes::real d = lanes_.landscapeDistance({lanes::real(Pair{p.x, q.x}, Pair{r.x, s.x}),
                                                        lanes::real(Pair{p.y, q.y}, Pair{r.y, s.y}),
                                                        lanes::real(Pair{p.z, q.z}, Pair{r.z, s.z})});
        const real lane[lanes::laneCount] = {d.a[0], d.a[1], d.b[0], d.b[1]};
        for (int i = first; i < std::min(first + lanes::laneCount, count); ++i) {
            results[i] = lane[i - first];
        }
    }
}

Surface::Slope Solid::slope(const vec3& p) const {
    const Folding folding = fold(now_, p);
    const Leaf leaf = leafAt(now_, folding.end);
    real d = leaf.distance * folding.size;
    real other = 0;
    // The leaf is convex, and so are the half space, the ball and the table: each lies behind the plane through its
    // nearest point.
    switch (deciding(now_, p, d, other)) {
        case Part::plane: return {d, {0, 1, 0}, other};
        case Part::rim: return {d, normalize({p.x, 0, p.z}), other};
        case Part::ball: return {d, length(p) > 0 ? normalize(p) : vec3(0, 1, 0), other};
        case Part::folded: break;
    }
    return {d, unfoldWay(now_, folding, leaf.outward), min(folding.steady, other)};
}

vec3 Solid::drift(const vec3& p) const {
    if (!moves_) {
        return {};
    }
    const Folding folding = fold(now_, p);
    real d = leafAt(now_, folding.end).distance * folding.size;
    real other = 0;
    if (deciding(now_, p, d, other) != Part::folded) {
        return {};
    }
    return (p - unfoldPoint(before_, folding, folding.end)) * static_cast<real>(stepsPerSecond);
}

}  // namespace marble
