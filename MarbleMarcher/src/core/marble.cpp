#include "core/marble.hpp"

#include "core/shape.hpp"
#include "core/turns.hpp"

namespace marble {
namespace {

constexpr real stepTime = 1.0 / stepsPerSecond;
constexpr real longestHop = 0.04;      // how deep a marble may get before it is pushed out, in radii
constexpr real touchTolerance = 0.02;  // of a contact, in radii
constexpr real lookAhead = 1.16;       // free space is looked for up to this distance, in radii
constexpr real roomNeeded = 0.96;      // free space around a place where a squeezed marble fits, in radii
constexpr int mostHops = 1024;

// Motion with a constant push and a loss proportional to the speed, solved exactly:
//   v' = push - loss * v
// The exponential is a series because its argument is at most 0.01.
struct Glide {
    vec3 way;
    vec3 speed;
};

Glide glide(const vec3& speed, const vec3& push, real loss, real time) {
    const real x = loss * time;
    const real first = time * (1.0 - x / 2 * (1.0 - x / 3 * (1.0 - x / 4 * (1.0 - x / 5))));
    const real second = time * time / 2 * (1.0 - x / 3 * (1.0 - x / 4 * (1.0 - x / 5 * (1.0 - x / 6))));
    return {speed * first + push * second, speed * (1.0 - loss * first) + push * first};
}

class Mover {
public:
    Mover(Marble& marble, const World& world) : marble_(marble), world_(world), surface_(*world.surface) {}

    StepReport run(const Steering& steering) {
        const real r = world_.radius;
        const vec3 up = upAt(world_, marble_.at);
        marble_.north = levelled(marble_.north, up);

        if (surface_.moves()) {
            marble_.freeRadius = 0;
            pushOut();
            if (!fits(marble_.at) && !squeezeOut()) {
                report_.crushed = true;
                return report_;
            }
        }

        if (marble_.still && steering.keys == 0 && !surface_.moves()) {
            report_.onGround = true;
            return report_;
        }

        Touch below;
        below.found = marble_.touching;
        const real near = r * (1.0 + world_.feel.groundGap);
        if (surface_.moves() || (!below.found && clearance(marble_.at) < near)) {
            below = look(marble_.at);
            below.found = below.found && below.distance < near;
        }
        report_.onGround = below.found;

        const Feel& feel = world_.feel;
        const real loss = below.found ? feel.lossOnGround : feel.lossInAir;
        vec3 push = up * (-feel.gravity * r) +
                    steered(steering, up) * ((below.found ? feel.pushOnGround : feel.pushInAir) * r);
        if (below.found && surface_.moves()) {
            push += surface_.drift(below.point) * loss;  // what carries the marble also carries its friction
        }
        const vec3 before = marble_.at;
        marble_.touching = false;
        travel(push, loss);
        marble_.still = steering.keys == 0 && marble_.touching && length(marble_.at - before) < 1e-5 * r &&
                        length(marble_.speed) < 0.1 * r;
        return report_;
    }

private:
    // Like the clearance of the surface, but better where an earlier search has found free space.
    real clearance(const vec3& p) const {
        const real d = surface_.clearance(p);
        return surface_.moves() ? d : max(d, marble_.freeRadius - length(p - marble_.freeAt));
    }

    // The nearest surface up to `lookAhead`; remembers the free space around it.
    Touch look(const vec3& from) {
        const real r = world_.radius;
        const Touch touch = nearestTouch(surface_, from, r * lookAhead, r * touchTolerance, r * world_.touchGrain);
        const real free = (touch.found ? touch.distance : r * lookAhead) - 1.5 * r * touchTolerance;
        if (free > marble_.freeRadius - length(from - marble_.freeAt)) {
            marble_.freeAt = from;
            marble_.freeRadius = free;
        }
        return touch;
    }

    vec3 steered(const Steering& steering, const vec3& up) const {
        const auto pressed = [&](int key) { return steering.keys & key ? 1.0 : 0.0; };
        const real along = pressed(Steering::ahead) - pressed(Steering::back);
        const real aside = pressed(Steering::right) - pressed(Steering::left);
        if (along == 0.0 && aside == 0.0) {
            return {};
        }
        const vec3 ahead = aheadOf(marble_.north, up, steering.heading);
        return normalize(ahead * along + cross(ahead, up) * aside);
    }

    // Covers one step in hops that are short enough not to miss anything.
    void travel(const vec3& push, real loss) {
        const real r = world_.radius;
        real rest = stepTime;
        for (int hop = 0; hop < mostHops && rest > 0.0; ++hop) {
            Glide move = glide(marble_.speed, push, loss, rest);
            const real wanted = length(move.way);
            const real free = max(clearance(marble_.at) - r, longestHop * r);
            real time = rest;
            if (wanted > free) {
                time = rest * (free / wanted);
                move = glide(marble_.speed, push, loss, time);
            }
            rest = time < rest ? rest - time : 0.0;

            const vec3 from = marble_.at;
            marble_.touching = false;
            marble_.at += move.way;
            marble_.speed = move.speed;
            if (clearance(marble_.at) < r) {
                pushOut();
                stayFree(from);
            }
            if (world_.goal != nullptr && world_.goal->touchedBetween(from, marble_.at, r)) {
                report_.goal = true;
                return;
            }
        }
    }

    // Moves the marble out of everything it touches and turns its speed round.
    void pushOut() {
        const real r = world_.radius;
        for (int i = 0; i < 10; ++i) {
            const Touch touch = look(marble_.at);
            if (!touch.found || touch.distance >= r) {
                return;
            }
            marble_.touching = true;
            marble_.at += touch.outward * (r - touch.distance + 1e-7 * r);
            const real against = dot(marble_.speed - surface_.drift(touch.point), touch.outward);
            if (against < 0.0) {
                marble_.speed -= touch.outward * ((1.0 + world_.feel.bounce) * against);
                report_.hit = max(report_.hit, -against / r);
            }
        }
    }

    // In a narrow wedge pushing out of one wall pushes into the other. If that does not settle, the marble stays where
    // it was before the hop.
    void stayFree(const vec3& from) {
        const real r = world_.radius;
        if (clearance(marble_.at) >= r * (1.0 - longestHop)) {
            return;
        }
        const Touch now = look(marble_.at);
        if (!now.found || now.distance >= r * (1.0 - longestHop)) {
            return;
        }
        const Touch then = look(from);
        if (!then.found || then.distance > now.distance) {
            marble_.at = from;
            marble_.speed = {};
        }
    }

    // Is there room for the marble? A little less than a radius is enough: pushing out does the rest.
    bool fits(const vec3& place) const {
        const real enough = world_.radius * roomNeeded;
        return clearance(place) >= enough ||
               !nearestTouch(surface_, place, enough, world_.radius * touchTolerance, world_.radius * world_.touchGrain).found;
    }

    bool freeWay(const vec3& from, const vec3& to) const {
        constexpr int parts = 20;
        for (int i = 1; i < parts; ++i) {
            if (surface_.clearance(mix(from, to, i / real(parts))) < 0.0) return false;
        }
        return true;
    }

    // The landscape has moved over the marble, and pushing it out of one wall after the other has not helped. Looks
    // for a place within one radius where it fits. If there is none, the marble is crushed.
    bool squeezeOut() {
        const real r = world_.radius;
        const vec3 start = marble_.at;
        const bool inside = surface_.clearance(start) < 0.0;
        for (const real way : {0.15, 0.35, 0.65, 1.0}) {
            for (int x = -1; x <= 1; ++x) {
                for (int y = 1; y >= -1; --y) {
                    for (int z = -1; z <= 1; ++z) {
                        if (x == 0 && y == 0 && z == 0) {
                            continue;
                        }
                        const vec3 place = start + normalize({real(x), real(y), real(z)}) * (way * r);
                        if (fits(place) && (inside || freeWay(start, place))) {
                            marble_.at = place;
                            return true;
                        }
                    }
                }
            }
        }
        return false;
    }

    Marble& marble_;
    const World& world_;
    const Surface& surface_;
    StepReport report_;
};

}  // namespace

vec3 upAt(const World& world, const vec3& at) {
    if (!world.planet || !(length(at) > 0.0)) {
        return {0, 1, 0};
    }
    return normalize(at);
}

vec3 levelled(const vec3& north, const vec3& up) {
    vec3 flat = north - up * dot(north, up);
    if (dot(flat, flat) < 1e-12) {  // looks straight up: any other direction will do
        const vec3 other = abs(up.y) < 0.9 ? vec3(0, 1, 0) : vec3(0, 0, -1);
        flat = other - up * dot(other, up);
    }
    return normalize(flat);
}

vec3 aheadOf(const vec3& north, const vec3& up, std::uint16_t heading) {
    const SineCosine angle = onCircle(heading / 65536.0);
    return north * angle.cosine + cross(north, up) * angle.sine;
}

bool Goal::touchedBetween(const vec3& a, const vec3& b, real radius) const {
    // Clip the way against the two end planes, then against the cylinder.
    const vec3 start = a - foot;
    const vec3 way = b - a;
    real from = 0.0;
    real to = 1.0;
    const real h = dot(start, up);
    const real climb = dot(way, up);
    const real top = height * radius;
    if (climb == 0.0) {
        if (h < 0.0 || h > top) return false;
    } else {
        const real t0 = (0.0 - h) / climb;
        const real t1 = (top - h) / climb;
        from = max(from, min(t0, t1));
        to = min(to, max(t0, t1));
        if (from > to) return false;
    }
    const vec3 flatStart = start - up * h;
    const vec3 flatWay = way - up * climb;
    const real square = dot(flatWay, flatWay);
    const real nearest = square > 0.0 ? clamp(-dot(flatStart, flatWay) / square, from, to) : from;
    const vec3 closest = flatStart + flatWay * nearest;
    return dot(closest, closest) <= (reach * radius) * (reach * radius);
}

StepReport moveMarble(Marble& marble, const World& world, const Steering& steering) {
    return Mover(marble, world).run(steering);
}

}  // namespace marble
