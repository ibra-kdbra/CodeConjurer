#include "tools/judge.hpp"

#include <cmath>
#include <cstdlib>
#include <random>
#include <vector>

#include "core/course.hpp"
#include "core/tracer.hpp"
#include "core/turns.hpp"

namespace marble {
namespace {

template <class Choice>
std::optional<std::int64_t> play(const Level& level, Choice&& choose) {
    Run run(level);
    vec3 before = level.start;
    std::int64_t since = 0;
    while (run.state() == Run::State::rolling && run.steps() < playerPatience) {
        run.step(choose(run));
        if (length(run.marble().at - before) > level.radius) {
            before = run.marble().at;
            since = run.steps();
        }
        // These players do the same all the time: if nothing moves, a marble that got nowhere for so long never will.
        if (!level.shape.moves() && run.steps() - since > 5 * stepsPerSecond) break;
    }
    if (run.state() != Run::State::goal) return std::nullopt;
    return run.steps();
}

}  // namespace

std::optional<std::int64_t> straightPlayer(const Level& level, std::uint8_t keys) {
    return play(level, [&](const Run&) { return Steering{keys, level.startHeading()}; });
}

std::optional<std::int64_t> anyStraightPlayer(const Level& level) {
    using K = Steering;
    std::optional<std::int64_t> best;
    for (const int keys : {K::ahead + 0, K::ahead | K::right, K::right + 0, K::back | K::right, K::back + 0,
                           K::back | K::left, K::left + 0, K::ahead | K::left}) {
        const auto time = straightPlayer(level, static_cast<std::uint8_t>(keys));
        if (time && (!best || *time < *best)) best = time;
    }
    return best;
}

std::optional<std::int64_t> greedyPlayer(const Level& level) {
    return play(level, [&](const Run& run) {
        const vec3 up = run.up();
        const vec3 north = levelled(run.marble().north, up);
        const vec3 way = level.flag - run.marble().at;
        const real turns = std::atan2(dot(way, cross(north, up)), dot(way, north)) / (2 * pi);
        return Steering{Steering::ahead,
                        static_cast<std::uint16_t>(static_cast<std::int64_t>(std::floor(turns * 65536 + 0.5)) & 0xffff)};
    });
}

namespace {

Scene sceneAtGo(const Level& level) {
    Course course(level, 1, {.flight = false, .replay = {}});
    Course::Looking looking;
    looking.headingTurns = level.startHeading() / 65536.0;
    return course.picture(0, looking, 320, 180);
}

}  // namespace

int flagPixels(const Level& level) {
    Scene scene = sceneAtGo(level);
    const Picture with = tracePicture(scene, 320, 180, 2);
    scene.flagShown = 0;
    const Picture without = tracePicture(scene, 320, 180, 2);
    int changed = 0;
    for (std::size_t i = 0; i < with.rgb.size(); i += 3) {
        for (std::size_t c = 0; c < 3; ++c) {
            if (std::abs(with.rgb[i + c] - without.rgb[i + c]) >= 24) {
                ++changed;
                break;
            }
        }
    }
    return changed;
}

namespace {

// Mean step in brightness between neighbouring pixels in the lower two thirds.
double roughness(const Picture& picture) {
    const auto light = [&](int x, int y) {
        const std::uint8_t* p = picture.at(x, y);
        return (299 * p[0] + 587 * p[1] + 114 * p[2]) / 1000;
    };
    long long sum = 0, count = 0;
    for (int y = picture.height / 3; y + 1 < picture.height; ++y) {
        for (int x = 0; x + 1 < picture.width; ++x) {
            sum += std::abs(light(x + 1, y) - light(x, y)) + std::abs(light(x, y + 1) - light(x, y));
            count += 2;
        }
    }
    return static_cast<double>(sum) / static_cast<double>(count);
}

}  // namespace

double speckle(const Level& level) { return roughness(tracePicture(sceneAtGo(level), 320, 180, 2)); }

double scenery(const Level& level, const Replay& run) {
    constexpr int pictures = 6;
    Course course(level, 1, {.flight = false, .replay = run});
    double sum = 0;
    const std::int64_t length = run.length();
    for (int i = 0; i < pictures; ++i) {
        const std::int64_t moment = length * i / pictures;
        while (course.clock() < moment && course.phase() != Course::Phase::won) course.step({});
        Course::Looking looking;
        looking.headingTurns = course.lastHeading() / 65536.0;
        Scene scene = course.picture(0, looking, 160, 90);
        scene.flagShown = 0;
        scene.patterns = 0;  // the shape has to be interesting, not only its colours
        sum += roughness(tracePicture(scene, 160, 90, 2));
    }
    return sum / pictures;
}

bool flagStands(const Level& level) {
    Level still = level;
    still.start = level.flag + level.goal().up * (1.02 * level.radius);
    const int moments = level.shape.moves() ? 8 : 1;
    for (int i = 0; i < moments; ++i) {
        Run run(still);
        run.change(still, Feel{}, false, true);
        const auto moment = static_cast<std::int64_t>(level.shape.swingPeriod * stepsPerSecond * i / moments);
        run.jumpTo(run.marble(), moment);
        // If the ground has moved, the marble starts from above it.
        Marble marble = run.marble();
        const real near = (i == 0 ? 1.5 : 4) * level.radius;
        while (i > 0 && run.solid().clearance(marble.at) < level.radius && length(marble.at - still.start) < near) {
            marble.at = marble.at + level.goal().up * (0.1 * level.radius);
        }
        run.jumpTo(marble, moment);
        StepReport report;
        for (int step = 0; step < 2 * stepsPerSecond && run.state() == Run::State::rolling; ++step) report = run.step({});
        if (run.state() != Run::State::rolling || !report.onGround || length(run.marble().at - still.start) > near) return false;
    }
    return true;
}

void TurnCounter::visit(const vec3& at, const vec3& up, real least) {
    if (!last_) last_ = at;
    vec3 moved = at - *last_;
    moved = moved - up * dot(moved, up);
    if (length(moved) <= least) return;
    last_ = at;
    const vec3 now = normalize(moved);
    heading_ = heading_ - up * dot(heading_, up);
    if (length(heading_) < 1e-6) {
        heading_ = now;
        return;
    }
    heading_ = normalize(heading_);
    if (dot(now, heading_) < 0.5) {
        ++turns_;
        heading_ = now;
    }
}

Difficulty difficultyOf(const Level& level, const Replay& replay) {
    std::vector<Steering> inputs;
    for (Replay::Reader reader(replay);;) {
        const auto next = reader.next();
        if (!next) break;
        inputs.push_back(*next);
    }
    Difficulty result;
    result.seconds = static_cast<double>(inputs.size()) / stepsPerSecond;

    // The way, the turns along it, and states from which to disturb.
    constexpr int trials = 80;
    Run run(level);
    double way = 0;
    TurnCounter counter;
    std::vector<Marble> states;
    for (std::size_t i = 0; i < inputs.size(); ++i) {
        states.push_back(run.marble());
        run.step(inputs[i]);
        way += length(run.marble().at - states.back().at);
        if (i % 20 == 0) counter.visit(run.marble().at, run.up(), 1.5 * level.radius);
    }
    result.turns = counter.turns();
    result.detour = way / length(level.flag - level.start);
    const Solid solid(level.shape.at(0));
    result.direct = true;
    for (int i = 1; i < 200; ++i) {
        if (solid.clearance(mix(level.start, level.flag + level.goal().up * level.radius, i / 200.0)) <
            0.9 * level.radius) {
            result.direct = false;
            break;
        }
    }

    // Half a second of random keys at a random moment, then the run goes on as stored.
    std::mt19937 dice(1);
    int lost = 0;
    for (int trial = 0; trial < trials && inputs.size() > 30; ++trial) {
        const std::size_t from = dice() % (inputs.size() - 30);
        Run again(level);
        again.jumpTo(states[from], static_cast<std::int64_t>(from));
        const std::uint8_t keys = static_cast<std::uint8_t>(1u << (dice() % 4));
        for (std::size_t i = from; i < inputs.size() + 120 && again.state() == Run::State::rolling; ++i) {
            Steering steering = i < inputs.size() ? inputs[i] : inputs.back();
            if (i < from + 30) steering.keys = keys;
            again.step(steering);
        }
        if (again.state() == Run::State::fallen || again.state() == Run::State::crushed) ++lost;
    }
    result.falls = static_cast<double>(lost) / trials;
    return result;
}

}  // namespace marble
