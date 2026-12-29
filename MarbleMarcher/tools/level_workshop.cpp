// Makes new levels: varies the numbers of a landscape at random, looks for places where a marble comes to rest, grows
// a tree of movements from there and puts the flag where the way is long. What it prints is a finished level together
// with a run that reaches the flag.
//
//   level_workshop search RECIPE SEED COUNT FOLDER   try COUNT random landscapes, write the usable ones
//   level_workshop solve LEVEL REPLAY [NODES]        find a run for a level file
//   level_workshop course LEVEL MIN MAX SEED OUTNAME [easy|hard] [STARTS] [NODES]
//                                                    another start and flag for a landscape, run of MIN to MAX s
//   level_workshop recipes                           names of the recipes
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <random>
#include <string>

#include "core/audit.hpp"
#include "core/lines.hpp"
#include "core/version.hpp"
#include "tools/judge.hpp"
#include "tools/pathfinder.hpp"

namespace marble {
namespace {

struct Range {
    real low, high;
};

struct Recipe {
    const char* name;
    const char* symmetry;   // "" for random mirrors
    Range scale;
    real twist;             // largest angle of the turn, degrees
    vec3 corner;            // direction of the shift, in units of (scale - 1)
    real loose;             // random part of the shift
    Range leaf;
    Range rounding;
    Range cut;              // equal values: nothing is cut
    Range table;            // equal values: no table
    Range planet;           // radius of the core ball
    Range radius;
    vec3 swingTurn;
    vec3 swingShift;
};

constexpr Range none{0, 0};

const Recipe recipes[] = {
    {"plateau", "sponge", {2.5, 3.1}, 12, {1, 1, 1}, 0.04, {0.8, 1.05}, {0.01, 0.1}, {-0.2, 0.9}, none, none, {0.014, 0.03}, {}, {}},
    {"castle", "cube", {1.7, 2.6}, 14, {1, 1, 0.9}, 0.12, {0.5, 1.1}, {0.01, 0.1}, {-0.1, 0.7}, none, none, {0.012, 0.03}, {}, {}},
    {"garden", "cube", {1.7, 2.5}, 25, {1, 0.4, 0.8}, 0.2, {0.2, 0.9}, {0.02, 0.4}, {0.2, 0.8}, {-0.7, 0.0}, none, {0.012, 0.03}, {}, {}},
    {"forest", "pyramid", {1.7, 2.1}, 30, {0, 1, 0}, 0.15, {0.1, 0.9}, {0.02, 0.4}, {0.1, 0.6}, {-0.4, -0.2}, none, {0.005, 0.02}, {}, {}},
    {"star", "wheel5", {1.6, 2.5}, 15, {1, 0.4, 0.1}, 0.15, {0.3, 1.0}, {0.02, 0.3}, {0.0, 0.6}, none, none, {0.006, 0.02}, {}, {}},
    {"gear", "wheel7", {1.6, 2.6}, 15, {1, 0.5, 0.1}, 0.15, {0.3, 1.0}, {0.02, 0.2}, {0.0, 0.6}, {-0.5, -0.2}, none, {0.01, 0.025}, {}, {}},
    {"rocks", "", {1.5, 2.1}, 20, {0.6, 0.4, 0.6}, 0.35, {0.4, 1.1}, {0.02, 0.4}, {0.1, 0.8}, {-1.0, -0.4}, none, {0.015, 0.04}, {}, {}},
    {"reef", "crystal", {1.6, 2.2}, 25, {0.7, 0.5, 0.4}, 0.35, {0.3, 1.1}, {0.02, 0.4}, {0.3, 0.9}, none, none, {0.008, 0.03}, {}, {}},
    {"moon", "crystal", {1.7, 2.3}, 25, {0.7, 0.5, 0.4}, 0.35, {0.3, 0.9}, {0.02, 0.4}, {1.05, 1.4}, none, {0.6, 0.95}, {0.02, 0.05}, {}, {}},
    {"holed", "sponge", {2.5, 3.1}, 10, {1, 1, 1}, 0.05, {0.8, 1.05}, {0.01, 0.1}, {1.0, 1.35}, none, {0.55, 0.8}, {0.02, 0.05}, {}, {}},
    {"tide", "cube", {1.7, 2.4}, 18, {1, 0.4, 0.8}, 0.2, {0.3, 1.0}, {0.02, 0.4}, {0.2, 0.8}, {-0.5, 0.0}, none, {0.035, 0.07}, {6, 6, 6}, {0.05, 0.05, 0.05}},
    {"breath", "wheel6", {1.6, 2.4}, 12, {1, 0.45, 0.1}, 0.12, {0.4, 1.0}, {0.02, 0.3}, {0.0, 0.6}, {-0.5, -0.2}, none, {0.02, 0.05}, {5, 8, 5}, {0.06, 0.06, 0.03}},
    {"quake", "sponge", {2.4, 3.0}, 8, {1, 1, 1}, 0.04, {0.8, 1.05}, {0.01, 0.1}, none, none, none, {0.025, 0.05}, {2, 5, 2}, {0.04, 0.05, 0.04}},
    {"dust", "cube", {1.8, 2.4}, 14, {1, 0.7, 0.85}, 0.15, {0.4, 1.0}, {0.02, 0.2}, {0.1, 0.6}, none, none, {0.0052, 0.0064}, {}, {}},
};

class Dice {
public:
    explicit Dice(std::uint32_t seed) : engine_(seed) {}
    real between(real low, real high) { return low + (high - low) * (engine_() / 4294967296.0); }
    real in(const Range& range) { return between(range.low, range.high); }
    vec3 around(real size) { return {between(-size, size), between(-size, size), between(-size, size)}; }

private:
    std::mt19937 engine_;
};

// Division gives the number next to the short decimal one, so the level texts stay short.
real rounded(real v, real parts = 10000) { return std::round(v * parts) / parts; }
vec3 rounded(const vec3& v, real parts = 10000) { return {rounded(v.x, parts), rounded(v.y, parts), rounded(v.z, parts)}; }

Level randomLevel(const Recipe& recipe, Dice& dice) {
    Level level;
    level.kind = recipe.name;
    level.name = recipe.name;
    Shape& shape = level.shape;
    if (*recipe.symmetry != '\0') {
        setSymmetry(shape, recipe.symmetry);
    } else {
        shape.mirrorCount = 4 + static_cast<int>(dice.between(0, 2.99));
        for (int m = 0; m < shape.mirrorCount; ++m) {
            vec3 way = dice.around(1);
            way.y = way.y * 0.5 + 0.3;
            shape.mirrors[static_cast<std::size_t>(m)] = {normalize(way), rounded(dice.between(-0.3, 0.1))};
        }
    }
    level.radius = rounded(dice.in(recipe.radius));
    shape.scale = rounded(dice.in(recipe.scale));
    const real twist = dice.between(0, recipe.twist);
    shape.turn = rounded(dice.around(twist));
    shape.shift = rounded((recipe.corner + dice.around(recipe.loose)) * (1.0 - shape.scale));
    shape.leafHalf = rounded(vec3(dice.in(recipe.leaf), dice.in(recipe.leaf), dice.in(recipe.leaf)));
    shape.leafRound = rounded(dice.in(recipe.rounding));
    if (recipe.cut.low < recipe.cut.high) {
        shape.cut = recipe.planet.high > 0 ? Trim::ball : Trim::plane;
        shape.cutSize = rounded(dice.in(recipe.cut));
    }
    if (recipe.table.low < recipe.table.high) {
        shape.core = Trim::plane;
        shape.coreSize = rounded(dice.in(recipe.table));
        shape.coreWide = rounded(dice.between(1.6, 2.4));
    }
    if (recipe.planet.high > 0) {
        level.planet = true;
        shape.core = Trim::ball;
        shape.coreSize = rounded(dice.in(recipe.planet));
    }
    // So many rounds that the last solids are a little smaller than what a marble can feel.
    const real solid = length(shape.leafHalf) + shape.leafRound;
    shape.rounds = std::clamp(
        static_cast<int>(std::ceil(std::log(solid / (0.12 * level.radius)) / std::log(shape.scale))), 1, mostRounds);
    if (length(recipe.swingTurn) > 0) {
        shape.swingTurn = rounded(recipe.swingTurn * dice.around(1));
        shape.swingShift = rounded(recipe.swingShift * dice.around(1));
        shape.swingPeriod = rounded(dice.between(6, 8.5), 10);
    }
    level.limit = level.planet ? 3 : -3;
    return level;
}

// Lets a marble fall from far above and returns where it lies still.
bool comesToRest(const Level& level, const vec3& from, vec3& place) {
    Level still = level;
    still.start = from;
    still.flag = from * 50.0 + vec3(0, 900, 0);
    Run run(still);
    int calm = 0;
    for (int i = 0; i < 360 && run.state() == Run::State::rolling; ++i) {
        run.step({});
        calm = length(run.marble().speed) < 0.4 * level.radius ? calm + 1 : 0;
        if (calm > 20) {
            place = run.marble().at;
            return true;
        }
    }
    return false;
}

// Does the marble lie on the round table instead of the landscape itself?
bool onTable(const Level& level, const vec3& place) {
    return level.shape.core == Trim::plane && abs(place.y - level.shape.coreSize - level.radius) < 0.3 * level.radius;
}

// A way over the bare table with nothing in between is dull.
bool dull(const Level& level, const Solid& solid, const vec3& flag) {
    if (level.planet || !onTable(level, level.start) || !onTable(level, flag)) return false;
    for (int i = 1; i < 100; ++i) {
        if (solid.clearance(mix(level.start, flag, i / 100.0)) < 0.5 * level.radius) return false;
    }
    return true;
}

bool freePole(const Level& level, const Solid& solid, const vec3& at, const vec3& up) {
    for (int i = 0; i <= 14; ++i) {
        if (solid.clearance(at + up * (i * 0.5 * level.radius)) < (i < 2 ? 0.9 : 0.45) * level.radius) return false;
    }
    return true;
}

int search(const Recipe& recipe, std::uint32_t seed, int count, const std::string& folder) {
    for (int n = 0; n < count; ++n) {
        Dice dice(seed * 10007u + static_cast<std::uint32_t>(n));
        Level level = randomLevel(recipe, dice);
        level.sum = "0";
        const Solid solid(level.shape.at(0));

        // Places where a marble can lie.
        std::vector<vec3> places;
        for (int i = 0; i < 40; ++i) {
            vec3 from;
            if (level.planet) {
                from = normalize(dice.around(1)) * 1.8;
            } else {
                const vec3 aside = dice.around(1.5);
                from = {aside.x, 2.2, aside.z};
            }
            const vec3 down = level.planet ? normalize(-from) : vec3(0, -1, 0);
            real t = 0;
            bool met = false;
            for (int k = 0; k < 200 && t < 4.5; ++k) {
                const real d = solid.clearance(from + down * t) - level.radius;
                if (d < 1e-3 * level.radius) {
                    met = true;
                    break;
                }
                t += d;
            }
            vec3 place;
            if (met && comesToRest(level, from + down * (t - 0.01 * level.radius), place)) places.push_back(place);
        }
        if (places.size() < 5) {
            std::fprintf(stderr, "%d: only %zu places to lie on\n", n, places.size());
            continue;
        }
        // The start with the largest surroundings, not on the table if possible.
        std::stable_partition(places.begin(), places.end(), [&](const vec3& place) { return !onTable(level, place); });
        std::size_t most = 0;
        std::vector<vec3> tried(places.begin(), places.begin() + std::min<std::ptrdiff_t>(4, std::ssize(places)));
        for (const vec3& place : tried) {
            Level probe = level;
            probe.start = place;
            Pathfinder::Limits limits;
            limits.nodes = 500;
            limits.rough = true;
            limits.cell = 2.5;
            limits.speedCell = 0;
            limits.hold = 20;
            const std::size_t reached = Pathfinder(probe, limits, false).nodes().size();
            if (reached > most) {
                most = reached;
                level.start = place;
            }
        }
        if (most < 400) {
            std::fprintf(stderr, "%d: the largest area has only %zu places\n", n, most);
            continue;
        }
        // The flag: one of the places, as far away as possible, with a pole that is free and a way that can be rolled.
        const auto worth = [&](const vec3& place) { return length(place - level.start) * (onTable(level, place) ? 1.0 : 1.5); };
        std::sort(places.begin(), places.end(), [&](const vec3& a, const vec3& b) { return worth(a) > worth(b); });
        int looked = 0;
        for (const vec3& place : places) {
            const vec3 up = level.planet ? normalize(place) : vec3(0, 1, 0);
            if (length(place - level.start) < 25 * level.radius || dull(level, solid, place)) continue;
            if (!freePole(level, solid, place, up)) continue;
            if (++looked > 6) break;
            Level made = level;
            made.start = rounded(level.start, 100000);
            made.flag = rounded(place - up * level.radius, 100000);
            const vec3 way = made.flag - made.start;
            const vec3 upStart = level.planet ? normalize(made.start) : vec3(0, 1, 0);
            const vec3 north = made.startNorth();
            made.heading = rounded(std::atan2(dot(way, cross(north, upStart)), dot(way, north)) * 180 / 3.14159265358979, 10);
            made.limit = made.planet ? 3 : -3;
            Pathfinder::Limits rough;
            rough.nodes = 3000;
            rough.rough = true;
            rough.cell = 2.5;
            rough.speedCell = 0;
            rough.hold = 20;
            const Pathfinder first(made, rough, true);
            if (!first.solution()) continue;
            // The limit lies under everything the marble has reached.
            real lowest = made.planet ? 0 : 1e9;
            for (const Pathfinder::Node& node : first.nodes()) {
                lowest = made.planet ? std::max(lowest, length(node.marble.at)) : std::min(lowest, node.marble.at.y);
            }
            made.limit = made.planet ? rounded(lowest + 15 * level.radius, 100)
                                     : rounded(std::min(lowest, made.flag.y) - 8 * level.radius, 100);
            made = readLevel(writeLevel(made));
            Pathfinder::Limits full;
            full.nodes = 4000;
            full.cell = 2;
            const Pathfinder finder(made, full, true);
            const auto solution = finder.solution();
            if (!solution) continue;
            const auto medal = [&](real factor) { return static_cast<int>(std::ceil(static_cast<real>(*solution->result) * factor / 30) * 30); };
            made.medals = {medal(1.2), medal(1.7), medal(3)};
            const std::string base = folder + "/" + recipe.name + "-" + std::to_string(seed) + "-" + std::to_string(n);
            std::ofstream(base + ".level") << writeLevel(made);
            std::ofstream(base + ".replay") << solution->text();
            std::printf("%s steps %d places %zu fallen %.2f rounds %d radius %.3f way %.0f climb %.1f\n", base.c_str(),
                        static_cast<int>(*solution->result), finder.nodes().size(),
                        finder.fallen() / (9.0 * static_cast<real>(finder.nodes().size())), made.shape.rounds, made.radius,
                        length(made.flag - made.start) / made.radius, (made.flag.y - made.start.y) / made.radius);
            std::fflush(stdout);
            break;
        }
    }
    return 0;
}

// ------------------------------------------------------------------------------- a new course for a given shape

std::vector<vec3> restingPlaces(const Level& level, Dice& dice, int drops) {
    const Solid solid(level.shape.at(0));
    std::vector<vec3> places;
    for (int i = 0; i < drops; ++i) {
        vec3 from;
        if (level.planet) {
            from = normalize(dice.around(1)) * 1.8;
        } else {
            const vec3 aside = dice.around(1.6);
            from = {aside.x, 2.2, aside.z};
        }
        const vec3 down = level.planet ? normalize(-from) : vec3(0, -1, 0);
        real t = 0;
        bool met = false;
        for (int k = 0; k < 300 && t < 4.5; ++k) {
            const real d = solid.clearance(from + down * t) - level.radius;
            if (d < 1e-3 * level.radius) {
                met = true;
                break;
            }
            t += d;
        }
        vec3 place;
        if (met && comesToRest(level, from + down * (t - 0.01 * level.radius), place) && !level.lost(place)) {
            places.push_back(place);
        }
    }
    return places;
}

real headingTowards(const Level& level, const vec3& way) {
    const vec3 up = level.planet ? normalize(level.start) : vec3(0, 1, 0);
    const vec3 north = level.startNorth();
    return std::atan2(dot(way, cross(north, up)), dot(way, north)) * 180 / 3.14159265358979;
}

int medal(std::int64_t steps, real factor) {
    return static_cast<int>(std::ceil((static_cast<real>(steps) * factor + 30) / 30 - 1e-9) * 30);
}

// Room for the marble at the foot and a pole that does not pass through anything.
bool roomForFlag(const Level& level, const Solid& solid, const vec3& at, const vec3& up) {
    for (int i = 0; i <= 14; ++i) {
        if (solid.clearance(at + up * (i * 0.5 * level.radius)) < (i < 3 ? 0.8 : 0.15) * level.radius) return false;
    }
    return true;
}

// The run that ends in this place of a grown tree.
Replay runTo(const Level& level, const Pathfinder& tree, int node, int hold, std::uint16_t heading) {
    Replay replay;
    replay.levelName = level.name;
    replay.levelSum = level.sum;
    replay.program = programVersion;
    std::vector<int> way{node};
    while (tree.nodes()[static_cast<std::size_t>(way.back())].parent >= 0) {
        way.push_back(tree.nodes()[static_cast<std::size_t>(way.back())].parent);
    }
    for (std::size_t i = way.size() - 1; i-- > 0;) {
        replay.add({tree.nodes()[static_cast<std::size_t>(way[i])].keys, heading}, hold);
    }
    return replay;
}

// Keeps the landscape and the size of the marble and looks for a start, a flag and a heading with a good way in
// between: a run of MIN to MAX seconds with turns, landscape to look at and a flag that stands on the ground. No
// straight player wins, and the greedy player does not win either (with `easy`: not faster than the silver time).
// Writes the best way of each start.
int course(const std::string& path, real shortest, real longest, std::uint32_t seed, const std::string& out,
           bool easy, int nodes, int starts) {
    const Level given = readLevelFile(path);
    Dice dice(seed);
    constexpr int hold = 18;
    int made = 0;
    std::vector<vec3> places = restingPlaces(given, dice, 40 + 20 * starts);
    const Solid solid(given.shape.at(0));
    for (int begun = 0; begun < starts && !places.empty();) {
        const auto place = static_cast<std::size_t>(dice.between(0, static_cast<real>(places.size())));
        Level level = given;
        vec3 start = places[place];
        places.erase(places.begin() + static_cast<std::ptrdiff_t>(place));
        // In a moving landscape the marble came to rest a little later than at GO: lift it out of the ground.
        const vec3 upwards = level.planet ? normalize(start) : vec3(0, 1, 0);
        for (int i = 0; i < 20 && solid.clearance(start) < 0.995 * level.radius; ++i) start = start + upwards * (0.1 * level.radius);
        level.start = rounded(start, 100000);
        level.flag = level.start * 50.0 + vec3(0, 900, 0);
        level.heading = rounded(dice.between(-180, 180), 10);
        level.sum = "0";
        if (!auditLevel(level, nullptr, {10, 1}).empty()) continue;
        Pathfinder::Limits wide;
        wide.nodes = nodes;
        wide.cell = 4;
        wide.speedCell = 20;
        wide.hold = hold;
        wide.steps = static_cast<std::int64_t>(longest * 60);
        const Pathfinder tree(level, wide, false);
        if (tree.nodes().size() < 1000) continue;   // shut in
        ++begun;

        // The ways with turns and detours first.
        struct End {
            int node;
            real worth;
        };
        std::vector<End> ends;
        real lowest = level.planet ? 0 : 1e9;
        for (std::size_t i = 0; i < tree.nodes().size(); ++i) {
            const Pathfinder::Node& node = tree.nodes()[i];
            lowest = level.planet ? std::max(lowest, length(node.marble.at)) : std::min(lowest, node.marble.at.y);
            const real apart = length(node.marble.at - level.start);
            if (!node.onGround || static_cast<real>(node.steps) < shortest * 60 || apart < 15 * level.radius) continue;
            if (level.planet && dot(normalize(node.marble.at), normalize(level.start)) > 0.3) continue;
            TurnCounter counter;
            real way = 0;
            bool passed = false;   // was here before: the way is a loop
            for (int n = static_cast<int>(i); n > 0;) {
                const Pathfinder::Node& here = tree.nodes()[static_cast<std::size_t>(n)];
                const vec3 at = here.marble.at;
                counter.visit(at, level.planet ? normalize(at) : vec3(0, 1, 0), 1.5 * level.radius);
                way += length(at - tree.nodes()[static_cast<std::size_t>(here.parent)].marble.at);
                passed = passed || (node.steps - here.steps > 90 && length(at - node.marble.at) < 8 * level.radius);
                n = here.parent;
            }
            if (passed) continue;
            ends.push_back({static_cast<int>(i), std::min(counter.turns(), 6) + 2 * std::min(way / apart, real(3))});
        }
        std::sort(ends.begin(), ends.end(), [](const End& a, const End& b) {
            return a.worth != b.worth ? a.worth > b.worth : a.node < b.node;
        });

        int hangs = 0, checked = 0, straight = 0, greedyWins = 0, quick = 0, unsound = 0, unseen = 0, plain = 0;
        std::vector<vec3> tried;
        struct Found {
            Level level;
            Replay run;
            Difficulty difficulty;
            real scenery = 0, worth = -1e9;
            int pixels = 0;
        } best;
        for (std::size_t e = 0; e < ends.size() && tried.size() < 100 && checked < 5; ++e) {
            const int index = ends[e].node;
            const vec3 at = tree.nodes()[static_cast<std::size_t>(index)].marble.at;
            const vec3 up = level.planet ? normalize(at) : vec3(0, 1, 0);
            if (std::any_of(tried.begin(), tried.end(), [&](const vec3& t) { return length(t - at) < 5 * level.radius; })) continue;
            tried.push_back(at);
            Level next = level;
            next.flag = rounded(at - up * level.radius, 100000);
            if (!roomForFlag(level, solid, at, up) || !flagStands(next)) { ++hangs; continue; }
            next.limit = level.planet ? std::max(given.limit, rounded(lowest + 6 * level.radius, 100))
                                      : std::min(given.limit, rounded(std::min(lowest, next.flag.y) - 6 * level.radius, 100));
            // The view at GO: the flag is well inside the picture, but not straight ahead.
            const std::uint16_t rolled = level.startHeading();
            const real aside = dice.between(14, 38) * (dice.between(0, 1) < 0.5 ? -1 : 1);
            next.heading = rounded(std::remainder(headingTowards(next, next.flag - next.start) + aside, 360.0), 10);
            next = readLevel(writeLevel(next));
            Replay solution = runTo(next, tree, index, hold, rolled);
            const Run end = playReplay(solution, next);
            if (end.state() != Run::State::goal || static_cast<real>(end.steps()) < shortest * 60) { ++quick; continue; }
            solution.result = end.steps();
            if (anyStraightPlayer(next)) { ++straight; continue; }
            const auto greedy = greedyPlayer(next);
            next.medals = {medal(*solution.result, 1.3), medal(*solution.result, 2), medal(*solution.result, 4)};
            if (greedy && (!easy || *greedy < next.medals[1])) { ++greedyWins; continue; }
            const int pixels = next.planet ? -1 : flagPixels(next);
            if (!next.planet && pixels < 90) { ++unseen; continue; }
            // The tree covers everything and is coarse. An exact search for this flag alone often finds a faster way.
            Pathfinder::Limits direct;
            direct.nodes = nodes;
            direct.steps = *solution.result;
            if (const auto faster = Pathfinder(next, direct, true).solution()) {
                if (*faster->result < *solution.result) solution = *faster;
            }
            if (static_cast<real>(*solution.result) < shortest * 60) { ++quick; continue; }
            next.medals = {medal(*solution.result, 1.3), medal(*solution.result, 2), medal(*solution.result, 4)};
            next = readLevel(writeLevel(next));
            solution.levelSum = next.sum;
            const Difficulty d = difficultyOf(next, solution);
            const double seen = scenery(next, solution);
            if ((d.direct && d.detour < 1.4) || (d.turns == 0 && d.detour < 1.4) || seen < 1.2 || d.falls > 0.75) { ++plain; continue; }
            ++checked;
            const real worth = std::min(d.turns, 5) + 2 * std::min(d.detour, 3.0) + 0.8 * std::min(seen, 6.0) + std::min(d.seconds, 15.0) / 3 - 3 * std::max(d.falls - 0.5, 0.0);
            if (worth <= best.worth) continue;
            AuditSize size;
            size.points = 500;
            size.moments = 4;
            const auto problems = auditLevel(next, &solution, size);
            if (!problems.empty()) {
                if (++unsound == 1) std::fprintf(stderr, "  %s\n", problems[0].c_str());
                continue;
            }
            best = {next, solution, d, seen, worth, pixels};
        }
        std::fprintf(stderr, "%s r %.4f: %zu places, %zu far enough, %zu tried; hang %d quick %d straight %d greedy %d unseen %d plain %d "
                     "unsound %d good %d\n", given.name.c_str(), level.radius, tree.nodes().size(), ends.size(), tried.size(), hangs, quick,
                     straight, greedyWins, unseen, plain, unsound, checked);
        if (best.worth > 0) {
            const std::string base = out + "-" + std::to_string(made++);
            std::ofstream(base + ".level") << writeLevel(best.level);
            std::ofstream(base + ".replay") << best.run.text();
            const Difficulty& d = best.difficulty;
            std::printf("%s worth %.2f radius %.4f seconds %.1f falls %.2f turns %d detour %.2f scenery %.2f number %.1f pixels %d\n",
                        base.c_str(), best.worth, best.level.radius, d.seconds, d.falls, d.turns, d.detour, best.scenery,
                        d.number(), best.pixels);
            std::fflush(stdout);
        }
    }
    return made > 0 ? 0 : 1;
}

int solve(const std::string& levelPath, const std::string& replayPath, int nodes) {
    const Level level = readLevelFile(levelPath);
    Pathfinder::Limits limits;
    limits.nodes = nodes;
    const Pathfinder finder(level, limits, true);
    if (!finder.solution()) {
        std::cerr << "no run found with " << finder.nodes().size() << " places\n";
        return 1;
    }
    std::ofstream file(replayPath);
    file << finder.solution()->text();
    file.close();
    if (!file) {
        std::cerr << "cannot write '" << replayPath << "'\n";
        return 2;
    }
    std::cout << level.name << "  steps " << *finder.solution()->result << "  time "
              << timeText(*finder.solution()->result) << "  places " << finder.nodes().size() << "\n";
    return 0;
}

// Prints everything that is known about a course.
int judge(const std::string& levelPath, const std::string& replayPath) {
    const Level level = readLevelFile(levelPath);
    const Replay run = Replay::readFile(replayPath);
    const Difficulty d = difficultyOf(level, run);
    const auto greedy = greedyPlayer(level);
    std::printf("%-18s radius %.4f seconds %.1f falls %.2f turns %d number %.1f detour %.2f%s straight %s greedy %s pixels %d"
                " scenery %.2f flag %s\n",
                level.name.c_str(), level.radius, d.seconds, d.falls, d.turns, d.number(), d.detour, d.direct ? " free" : "",
                anyStraightPlayer(level) ? "wins" : "no", greedy ? timeText(*greedy).c_str() : "no",
                level.planet ? -1 : flagPixels(level), scenery(level, run), flagStands(level) ? "stands" : "HANGS");
    return 0;
}

int run(int argc, char** argv) {
    const std::string command = argc > 1 ? argv[1] : "";
    if (command == "recipes") {
        for (const Recipe& recipe : recipes) std::cout << recipe.name << "\n";
        return 0;
    }
    if (command == "solve" && (argc == 4 || argc == 5)) {
        const auto nodes = argc == 5 ? readWhole(argv[4]) : 20000;
        if (nodes && *nodes > 0 && *nodes <= 1000000) return solve(argv[2], argv[3], static_cast<int>(*nodes));
    }
    if (command == "judge" && argc == 4) return judge(argv[2], argv[3]);
    if (command == "course" && argc >= 7 && argc <= 10) {
        const auto shortest = readReal(argv[3]);
        const auto longest = readReal(argv[4]);
        const auto seed = readWhole(argv[5]);
        const bool easy = argc > 7 && std::strcmp(argv[7], "easy") == 0;
        const auto starts = argc > 8 ? readWhole(argv[8]) : 3;
        const auto nodes = argc > 9 ? readWhole(argv[9]) : 14000;
        if (shortest && longest && seed && starts && nodes && *starts > 0 && *starts <= 1000 && *nodes > 0 && *nodes <= 100000) {
            return course(argv[2], *shortest, *longest, static_cast<std::uint32_t>(*seed), argv[6], easy,
                          static_cast<int>(*nodes), static_cast<int>(*starts));
        }
    }
    if (command == "search" && argc == 6) {
        const auto seed = readWhole(argv[3]);
        const auto count = readWhole(argv[4]);
        for (const Recipe& recipe : recipes) {
            if (std::strcmp(argv[2], recipe.name) == 0 && seed && count && *count > 0 && *count <= 100000) {
                return search(recipe, static_cast<std::uint32_t>(*seed), static_cast<int>(*count), argv[5]);
            }
        }
    }
    std::cerr << "usage: level_workshop search RECIPE SEED COUNT FOLDER\n"
                 "       level_workshop solve LEVEL REPLAY [NODES]\n"
                 "       level_workshop course LEVEL MIN MAX SEED OUTNAME [easy|hard] [STARTS] [NODES]\n"
                 "       level_workshop judge LEVEL REPLAY\n"
                 "       level_workshop recipes\n";
    return 2;
}

}  // namespace
}  // namespace marble

int main(int argc, char** argv) {
    try {
        return marble::run(argc, argv);
    } catch (const std::exception& problem) {
        std::cerr << "level_workshop: " << problem.what() << "\n";
        return 2;
    }
}
