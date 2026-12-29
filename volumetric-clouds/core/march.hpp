// Light on its way through a cloud. The density comes from a function, so that the same code serves for the clouds and for
// a box with a density that is known exactly.
#pragma once

#include <optional>

#include "vec.hpp"

namespace nimbus {

struct Box {
    Vec3 low;
    Vec3 high;
};
struct Span {
    double from;
    double to;
    double length() const { return to - from; }
};

// The part of the ray in front of its start that lies in the box.
inline std::optional<Span> cut(const Box& box, const Ray& ray) {
    Span span{0, 1e30};
    for (int axis = 0; axis < 3; ++axis) {
        const double start = ray.from[axis];
        const double step = ray.direction[axis];
        if (step == 0) {
            if (start <= box.low[axis] || start >= box.high[axis]) return std::nullopt;
            continue;
        }
        const double a = (box.low[axis] - start) / step;
        const double b = (box.high[axis] - start) / step;
        span.from = std::max(span.from, std::min(a, b));
        span.to = std::min(span.to, std::max(a, b));
    }
    if (span.from >= span.to) return std::nullopt;
    return span;
}

// How the cloud answers to light.
struct CloudLight {
    Vec3 toSun;
    Vec3 sun;             // strength of the sunlight
    double phase = 1;     // the share that goes to the eye
    Vec3 sky;             // light from all sides
    double albedo = 1;
    double absorption = 1;  // of the sunlight on its way to a place inside, against the way to the eye
    double minimum = 0;     // share of the sunlight that comes to every place
    double scattering = 0;  // share of the light that is weakened less
    int steps = 8;          // on the way to the sun
};

// The share of the sunlight behind this much cloud.
inline double sunShare(const CloudLight& light, double depth) {
    const double d = light.absorption * depth;
    return std::max(light.minimum, mix(std::exp(-d), std::exp(-0.25 * d), light.scattering));
}

// The sum of the density from the place to the border of the box. The steps become longer with the distance: what is near
// counts most.
template <class Extinction>
double depthTo(const Extinction& extinction, const Box& box, const Vec3& place, const Vec3& direction, int steps) {
    const std::optional<Span> span = cut(box, {place, direction});
    if (!span) return 0;
    double depth = 0;
    double from = 0;
    for (int i = 1; i <= steps; ++i) {
        const double part = static_cast<double>(i) / steps;
        const double to = span->to * part * part;
        depth += extinction(place + direction * (0.5 * (from + to))) * (to - from);
        from = to;
    }
    return depth;
}

struct Passage {
    Vec3 light;               // from the cloud to the eye
    double transmittance = 1;  // the share of the background that is still seen
};
inline constexpr double darkest = 0.002;  // less of the background than this counts as nothing

// So many times in each step the density is looked up, and once the light: the density of a thin border changes faster than
// its light, and looking it up costs much less.
inline constexpr int looksPerStep = 4;

// From one end of the span to the other. `shift` (0 to 1) moves the samples inside of their steps.
template <class Extinction>
Passage march(const Extinction& extinction, const Box& box, const Ray& ray, const Span& span, int steps, double shift, const CloudLight& light) {
    Passage passage;
    const double step = span.length() / steps;
    for (int i = 0; i < steps; ++i) {
        double density = 0;
        double middle = 0;  // of the cloud in this step
        for (int look = 0; look < looksPerStep; ++look) {
            const double way = i + (look + shift) / looksPerStep;
            const double here = extinction(ray.at(span.from + way * step));
            density += here;
            middle += here * way;
        }
        if (density <= 0) continue;
        const Vec3 place = ray.at(span.from + middle / density * step);
        density /= looksPerStep;
        const double sun = sunShare(light, depthTo(extinction, box, place, light.toSun, light.steps));
        const double through = std::exp(-density * step);
        const Vec3 sent = (light.sun * (light.phase * sun) + light.sky) * light.albedo;
        passage.light += sent * (passage.transmittance * (1 - through));
        passage.transmittance *= through;
        if (passage.transmittance < darkest) {
            passage.transmittance = 0;
            break;
        }
    }
    return passage;
}

// The part of the span in front of something solid.
inline std::optional<Span> before(const std::optional<Span>& span, double solid) {
    if (!span || solid <= span->from) return std::nullopt;
    return Span{span->from, std::min(span->to, solid)};
}

}  // namespace nimbus
