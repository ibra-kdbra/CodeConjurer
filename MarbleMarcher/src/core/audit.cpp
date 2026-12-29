#include "core/audit.hpp"

#include <algorithm>
#include <array>
#include <random>

#include "core/camera.hpp"
#include "core/turns.hpp"

namespace marble {
namespace {

class Points {
public:
    explicit Points(std::uint32_t seed) : engine_(seed) {}
    real between(real low, real high) { return low + (high - low) * (engine_() / 4294967296.0); }
    vec3 inCube(const vec3& centre, real half) {
        return centre + vec3(between(-half, half), between(-half, half), between(-half, half));
    }

private:
    std::mt19937 engine_;
};

bool fitsAtFlag(const Level& level, const Surface& surface) {
    const Goal goal = level.goal();
    const real r = level.radius;
    const vec3 side = levelled({1, 0, 0}, goal.up);
    const vec3 other = cross(goal.up, side);
    for (int up = 2; up < 28; ++up) {
        for (int ring = 0; ring <= 2; ++ring) {
            for (int i = 0; i < (ring == 0 ? 1 : 12); ++i) {
                const SineCosine angle = onCircle(i / 12.0);
                const vec3 at = goal.foot + goal.up * (up * 0.25 * r) + (side * angle.cosine + other * angle.sine) * (ring * r);
                if (!nearestTouch(surface, at, r * 0.98, r * 0.02, r * 0.08).found) return true;
            }
        }
    }
    return false;
}

}  // namespace

real distanceExcess(const Surface& surface, const vec3& centre, real reach, int points, std::uint32_t seed) {
    Points dice(seed);
    std::array<vec3, 16> known{};
    std::size_t count = 0;
    real worst = 0;
    for (int i = 0; i < points; ++i) {
        const vec3 p = dice.inCube(centre, reach);
        const real promised = surface.clearance(p);
        // Follow the promises down to a point that is on the surface without doubt.
        vec3 walker = p;
        for (int k = 0; k < 200; ++k) {
            const Surface::Slope here = surface.slope(walker);
            if (here.distance <= 1e-9 * reach) {
                known[count++ % known.size()] = walker;
                break;
            }
            walker = walker - here.outward * here.distance;
        }
        for (std::size_t k = 0; k < std::min(count, known.size()); ++k) {
            worst = max(worst, promised - length(p - known[k]));
        }
    }
    return worst;
}

std::vector<std::string> auditLevel(const Level& level, const Replay* run, const AuditSize& size,
                                    const std::atomic<bool>* stop) {
    std::vector<std::string> problems;
    const auto stopped = [&] { return stop != nullptr && *stop; };
    const real r = level.radius;
    const Solid still(level.shape.at(0));

    if (nearestTouch(still, level.start, r * 0.98, r * 0.02, r * 0.08).found) {
        problems.push_back("the start is not free");
    }
    Run rest(level);
    rest.change(level, Feel{}, true, true);
    for (int i = 0; i < 3 * stepsPerSecond; ++i) {
        rest.step({0, level.startHeading()});
    }
    if (rest.state() == Run::State::goal) {
        problems.push_back("the marble reaches the flag without the player");
    } else if (rest.state() != Run::State::rolling) {
        problems.push_back("the marble does not stay at the start");
    } else if (length(rest.marble().speed) > 0.5 * r || length(rest.marble().at - level.start) > 4 * r) {
        problems.push_back("the marble does not come to rest near the start");
    }
    if (!fitsAtFlag(level, still)) {
        problems.push_back("there is no room for the marble at the flag");
    }

    const int moments = level.shape.moves() ? size.moments : 1;
    const real reach = landscapeReach(level) * 1.2;
    for (int i = 0; i < moments && !stopped(); ++i) {
        const real step = level.shape.swingPeriod * stepsPerSecond * i / moments;
        const Solid solid(level.shape.at(step));
        const real excess = distanceExcess(solid, {0, 0, 0}, reach, std::max(size.points / moments, 1),
                                           1000u + static_cast<std::uint32_t>(i));
        if (excess > 1e-7) {
            problems.push_back("the distance function promises " + std::to_string(excess) + " too much");
            break;
        }
    }

    if (run != nullptr && !stopped()) {
        if (run->levelSum != level.sum) {
            problems.push_back("the run belongs to another version of the level");
        } else {
            const Run end = playReplay(*run, level);
            if (end.state() != Run::State::goal) {
                problems.push_back("the run does not reach the flag");
            } else if (run->result != end.steps()) {
                problems.push_back("the run needs " + std::to_string(end.steps()) + " steps, but its file says " +
                                   (run->result ? std::to_string(*run->result) : std::string("not finished")));
            }
        }
    }
    return problems;
}

}  // namespace marble
