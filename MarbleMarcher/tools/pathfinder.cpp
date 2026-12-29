#include "tools/pathfinder.hpp"

#include <algorithm>
#include <cmath>
#include <queue>
#include <unordered_set>

#include "core/version.hpp"

namespace marble {
namespace {

std::uint64_t cellOf(const Marble& marble, real radius, const Pathfinder::Limits& limits) {
    const auto part = [](real v) { return static_cast<std::uint64_t>(static_cast<std::int64_t>(std::floor(v))); };
    std::uint64_t key = 0;
    for (const real v : {marble.at.x, marble.at.y, marble.at.z}) {
        key = key * 0x9e3779b97f4a7c15u + part(v / (radius * limits.cell));
    }
    if (limits.speedCell <= 0) {
        return key * 0x9e3779b97f4a7c15u + part(min(length(marble.speed) / (radius * 8.0), 2.5));
    }
    for (const real v : {marble.speed.x, marble.speed.y, marble.speed.z}) {
        key = key * 0x9e3779b97f4a7c15u + part(v / (radius * limits.speedCell) + 0.5);
    }
    return key;
}

struct Waiting {
    real cost;
    int node;
    bool operator<(const Waiting& other) const {
        return cost != other.cost ? cost > other.cost : node > other.node;
    }
};

}  // namespace

Pathfinder::Pathfinder(const Level& level, const Limits& limits, bool towardsFlag) {
    using K = Steering;
    constexpr std::uint8_t choices[] = {K::ahead, K::ahead | K::right, K::right, K::back | K::right, K::back,
                                        K::back | K::left, K::left, K::ahead | K::left, 0};
    Run run(level);
    if (!towardsFlag) {
        run.change(level, Feel{}, false, false);
    }
    if (limits.rough) {
        run.setTouchGrain(1);
    }
    nodes_.push_back({run.marble(), 0, -1, 0, true});
    std::unordered_set<std::uint64_t> seen{cellOf(run.marble(), level.radius, limits)};
    std::priority_queue<Waiting> open;
    open.push({0, 0});
    const real pace = 26.0 * level.radius / stepsPerSecond;  // a usual speed, for the estimate of the rest

    while (!open.empty() && static_cast<int>(nodes_.size()) < limits.nodes) {
        const int from = open.top().node;
        open.pop();
        const Node here = nodes_[static_cast<std::size_t>(from)];
        if (here.steps >= limits.steps) {
            continue;
        }
        for (const std::uint8_t keys : choices) {
            run.jumpTo(here.marble, here.steps);
            const Steering steering{keys, level.startHeading()};
            StepReport report;
            for (int i = 0; i < limits.hold && run.state() == Run::State::rolling; ++i) {
                report = run.step(steering);
            }
            if (run.state() == Run::State::goal) {
                Replay replay;
                replay.levelName = level.name;
                replay.levelSum = level.sum;
                replay.program = programVersion;
                replay.result = run.steps();
                std::vector<int> way{from};
                while (nodes_[static_cast<std::size_t>(way.back())].parent >= 0) {
                    way.push_back(nodes_[static_cast<std::size_t>(way.back())].parent);
                }
                for (std::size_t i = way.size() - 1; i-- > 0;) {
                    replay.add({nodes_[static_cast<std::size_t>(way[i])].keys, level.startHeading()}, limits.hold);
                }
                replay.add(steering, run.steps() - here.steps);
                solution_ = replay;
                return;
            }
            if (run.state() != Run::State::rolling) {
                ++fallen_;
                continue;
            }
            if (!seen.insert(cellOf(run.marble(), level.radius, limits)).second) {
                continue;
            }
            nodes_.push_back({run.marble(), run.steps(), from, keys, report.onGround});
            real cost = static_cast<real>(run.steps());
            if (towardsFlag) {
                cost += 1.3 * length(run.marble().at - level.flag) / pace;
            }
            open.push({cost, static_cast<int>(nodes_.size()) - 1});
        }
    }
}

std::optional<Replay> Pathfinder::solution() const { return solution_; }

}  // namespace marble
