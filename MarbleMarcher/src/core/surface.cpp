#include "core/surface.hpp"

namespace marble {
namespace {

constexpr real cornerOfCube = 1.7320508075688773;

// Finds the surface point nearest to `from` by splitting cubes. A cube can be left out
// - if all of it is farther away than the best point found so far,
// - if the distance function says that its whole inside is free,
// - if the solid inside is known to lie behind a plane that is farther away than the best point.
class CubeSearch {
public:
    // The ball of radius `free` around `from` is known to be empty.
    // Cubes smaller than `grain` are not split any more.
    CubeSearch(const Surface& surface, const vec3& from, real free, real best, real tolerance, real grain, int budget)
        : surface_(surface), from_(from), free_(free), best_(best), tolerance_(tolerance), grain_(grain), budget_(budget) {}

    void offer(const vec3& point) {
        const real away = length(point - from_);
        if (away < best_) {
            best_ = away;
            point_ = point;
            found_ = true;
        }
    }

    // Follows the promises of the distance function from a point down to something solid.
    void descend(vec3 walker, int most) {
        for (int i = 0; i < most; ++i) {
            const Surface::Slope next = surface_.slope(walker);
            if (next.distance <= solid()) {
                offer(walker);
                return;
            }
            walker = walker - next.outward * next.distance;
            if (length(walker - from_) > best_ * 1.5) {
                return;
            }
        }
    }

    // Looks through the eight parts of a cube.
    void split(const vec3& centre, real half) {
        const real part = half * 0.5;
        const vec3 step(from_.x < centre.x ? -part : part, from_.y < centre.y ? -part : part,
                        from_.z < centre.z ? -part : part);
        vec3 centres[8];
        real distances[8];
        int count = 0;
        for (int flips = 0; flips < 8; ++flips) {  // the part next to `from` first
            const vec3 candidate = centre + vec3(flips & 1 ? -step.x : step.x, flips & 2 ? -step.y : step.y,
                                                 flips & 4 ? -step.z : step.z);
            if (worthwhile(candidate, part)) {
                centres[count++] = candidate;
            }
        }
        budget_ -= count;
        if (count == 0 || budget_ <= 0) {
            return;
        }
        surface_.clearances(centres, count, distances);
        const real corner = part * cornerOfCube;
        for (int i = 0; i < count; ++i) {
            if (distances[i] < corner && worthwhile(centres[i], part)) {
                enter(centres[i], part, corner);
            }
        }
    }

    bool found() const { return found_; }
    bool certain() const { return budget_ > 0; }
    real best() const { return best_; }
    const vec3& point() const { return point_; }

private:
    real solid() const { return tolerance_ * 0.05; }

    bool worthwhile(const vec3& centre, real half) const {
        const vec3 aside = abs(from_ - centre);
        const vec3 near = max(aside - vec3(half), 0.0);
        const vec3 far = aside + vec3(half);
        const real enough = best_ - tolerance_;
        return dot(near, near) < enough * enough && dot(far, far) > free_ * free_;
    }

    void enter(const vec3& centre, real half, real corner) {
        if (half > 2.0 * grain_) {
            split(centre, half);
            return;
        }
        const Surface::Slope here = surface_.slope(centre);
        const vec3 promised = centre - here.outward * here.distance;
        if (here.steady >= corner && dot(here.outward, from_ - promised) >= best_ - tolerance_) {
            return;
        }
        if (here.distance <= 0.0) {
            offer(centre);
        }
        if (half > grain_) {
            split(centre, half);
        } else if (length(promised - from_) < best_) {
            descend(promised, 3);
        }
    }

    const Surface& surface_;
    vec3 from_;
    real free_;
    real best_;
    real tolerance_;
    real grain_;
    vec3 point_;
    bool found_ = false;
    int budget_;
};

}  // namespace

Touch nearestTouch(const Surface& surface, const vec3& from, real reach, real tolerance, real grain,
                   int budget) {
    const Surface::Slope first = surface.slope(from);
    Touch touch;
    touch.distance = first.distance;
    if (first.distance >= reach) {
        return touch;
    }
    touch.outward = first.outward;
    touch.point = from - first.outward * first.distance;
    if (first.distance <= 0.0) {
        touch.found = true;
        return touch;
    }

    CubeSearch search(surface, from, first.distance, reach, tolerance, grain, budget);
    search.descend(touch.point, 16);
    if (grain < reach && (!search.found() || search.best() > first.distance + tolerance)) {
        search.split(from, reach);
    }
    touch.found = search.found();
    touch.certain = search.certain();
    if (!touch.found) {
        touch.distance = reach;
        return touch;
    }
    touch.point = search.point();
    touch.distance = search.best();
    if (touch.distance > tolerance * 1e-3) {
        touch.outward = (from - touch.point) / touch.distance;
    }
    return touch;
}

}  // namespace marble
