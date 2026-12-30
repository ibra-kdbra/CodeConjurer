// The rules of the simulation: ways, targets, groups, crossing units.
#include <algorithm>
#include <array>
#include <cmath>
#include <ctime>
#include <map>
#include <random>
#include <set>
#include <string>
#include <thread>

#include "check.hpp"
#include "muster/world.hpp"
#include "slow.hpp"

using namespace muster;

// GCC and Clang tell in different ways that a sanitizer makes everything slow.
#if defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_THREAD__)
#define SANITIZED
#elif defined(__has_feature)
#if __has_feature(address_sanitizer) || __has_feature(thread_sanitizer)
#define SANITIZED
#endif
#endif

namespace {

constexpr double pi = 3.14159265358979323846;

class Random {
public:
    explicit Random(unsigned seed) : engine_(seed) {}
    long whole(long low, long high) { return low + static_cast<long>(engine_() % static_cast<unsigned long>(high - low + 1)); }
    double real(double low, double high) { return low + (high - low) * (static_cast<double>(engine_()) / 4294967296.0); }
    bool chance(double p) { return real(0, 1) < p; }

private:
    std::mt19937 engine_;
};

// The eight ways to turn and to mirror a world of 1000 x 1000.
Point turned(Point p, int how) {
    if (how & 1) p.x = 1000 - p.x;
    if (how & 2) p.y = 1000 - p.y;
    if (how & 4) std::swap(p.x, p.y);
    return p;
}

double wholeWay(const World& world, UnitId id) { return lengthOfWay(world.unit(id)->position, world.way(id)); }

int restingAfter(World& world, int limit) {
    int steps = 0;
    while (!world.atRest() && steps < limit) {
        world.step();
        ++steps;
    }
    return steps;
}

UnitId added(World& world, Point place, const UnitSpec& spec = {}) {
    Refusal why = Refusal::None;
    const auto id = world.addUnit(place, spec, &why);
    if (!id) NOTE_FAILURE(std::string("unit not possible: ") + explain(why));
    return id.value_or(0);
}

bool isAt(const World& world, UnitId id, Point place) { return world.unit(id)->position == place; }

void checkEverythingIsFine(const World& world) {
    if (const auto pair = world.findOverlap()) NOTE_FAILURE("the units " + std::to_string(pair->first) + " and " + std::to_string(pair->second) + " overlap");
    for (const Unit& u : world.units()) {
        const double half = u.spec.size / 2;
        const Point p = u.position;
        CHECK(std::isfinite(p.x) && std::isfinite(p.y));
        CHECK(p.x >= half && p.y >= half && p.x <= world.width() - half && p.y <= world.height() - half);
        for (const Wall& w : world.walls())
            CHECK(p.x + half <= w.area.left || p.x - half >= w.area.right || p.y + half <= w.area.top || p.y - half >= w.area.bottom);
    }
}

// The places where units rest or are going to rest never overlap, at any time.
void checkFinalPlaces(const World& world) {
    const std::vector<Unit> units = world.units();
    for (std::size_t i = 0; i < units.size(); ++i) {
        const Point a = world.finalPlace(units[i].id);
        for (std::size_t j = i + 1; j < units.size(); ++j) {
            const Point b = world.finalPlace(units[j].id);
            const double apart = (units[i].spec.size + units[j].spec.size) / 2;
            if (std::abs(a.x - b.x) < apart && std::abs(a.y - b.y) < apart)
                NOTE_FAILURE("units " + std::to_string(units[i].id) + " and " + std::to_string(units[j].id) + " want the same place");
        }
    }
}

}  // namespace

// --- Ways ---

TEST(ways_of_the_table) {
    struct Case {
        std::vector<Point> resting;
        double length;
        std::vector<Point> corners;  // or the mirrored ones
    };
    std::vector<Point> wall;
    for (int y = 25; y <= 975; y += 50) wall.push_back({500, static_cast<double>(y)});
    std::vector<Point> opened = wall;
    std::erase(opened, Point{500, 925});
    const std::vector<Case> cases{
        {{}, 800, {}},
        {{{500, 500}}, 807.107, {{450, 450}, {550, 450}}},
        {{{500, 460}}, 800.286, {{450, 510}, {550, 510}}},
        {{{500, 410}, {500, 500}, {500, 590}}, 853.923, {{450, 360}, {550, 360}}},
        {{{500, 450}, {500, 550}}, 800, {}},
        {{{500, 451}, {500, 550}}, 827.464, {{450, 401}, {550, 401}}},
        {opened, 1201.136, {{450, 925}, {550, 925}}},
    };
    for (const Case& c : cases) {
        for (int how = 0; how < 8; ++how) {
            World world(1000, 1000);
            const UnitId unit = added(world, turned({100, 500}, how));
            for (const Point p : c.resting) added(world, turned(p, how));
            world.go({unit}, turned({900, 500}, how));
            CHECK_NEAR(wholeWay(world, unit), c.length, 0.0006);
            std::vector<Point> way = world.way(unit);
            CHECK_EQUAL(way.size(), c.corners.size() + 1);
            CHECK(way.back() == turned({900, 500}, how));
            way.pop_back();
            std::vector<Point> expected;
            std::vector<Point> mirrored;
            for (const Point p : c.corners) {
                expected.push_back(turned(p, how));
                mirrored.push_back(turned({p.x, 1000 - p.y}, how));
            }
            CHECK(way == expected || way == mirrored);
        }
    }
}

TEST(closed_wall_has_no_way) {
    for (int how = 0; how < 8; ++how) {
        World world(1000, 1000);
        const UnitId unit = added(world, turned({100, 500}, how));
        for (int y = 25; y <= 975; y += 50) added(world, turned({500, static_cast<double>(y)}, how));
        world.go({unit}, turned({900, 500}, how));
        restingAfter(world, 1000);
        CHECK(isAt(world, unit, turned({450, 500}, how)));  // the nearest place on this side
    }
}

TEST(way_between_two_diagonal_units) {
    World world(1000, 1000);
    const UnitId unit = added(world, {100, 100});
    added(world, {175, 225});
    added(world, {225, 175});
    world.go({unit}, {300, 300});
    CHECK_NEAR(wholeWay(world, unit), 353.553, 0.0006);
    const std::vector<Point> way = world.way(unit);
    CHECK_EQUAL(way.size(), std::size_t{2});
    CHECK((way[0] == Point{125, 275}) || (way[0] == Point{275, 125}));
}

// Two obstacles that touch the moving unit at one corner only: the way leads exactly through this point.
TEST(way_from_corner_to_corner) {
    World world(1000, 1000);
    const UnitId unit = added(world, {300, 600});
    added(world, {400, 400});
    added(world, {500, 500});
    world.go({unit}, {600, 300});
    slow::Scene scene{{25, 25, 975, 975}, {{350, 350, 450, 450}, {450, 450, 550, 550}}};
    CHECK_NEAR(wholeWay(world, unit), scene.shortest({300, 600}, {600, 300}), 1e-6);
    CHECK_NEAR(wholeWay(world, unit), std::hypot(300, 300), 1e-6);
}

TEST(random_scenes_against_a_slow_search) {
    Random random(20240517);
    int reachable = 0;
    int unreachable = 0;
    int bent = 0;
    for (int scene = 0; scene < 500; ++scene) {
        const long half = scene % 3 == 0 ? random.whole(4, 100) : 25;
        const long side = random.whole(std::max(100L, 3 * half), 500 + 4 * half);
        World world(static_cast<double>(side), static_cast<double>(side));
        const auto place = [&] { return slow::Spot{random.whole(half, side - half), random.whole(half, side - half)}; };
        slow::Scene slowly{{half, half, side - half, side - half}, {}};
        const UnitSpec spec{.size = static_cast<double>(2 * half)};
        const slow::Spot start = place();
        const UnitId unit = added(world, {static_cast<double>(start.x), static_cast<double>(start.y)}, spec);
        const long obstacles = random.whole(0, 30);
        for (long i = 0; i < obstacles; ++i) {
            slow::Box box{};
            if (random.chance(0.4)) {
                const long w = random.whole(10, side / 2);
                const long h = random.chance(0.5) ? 10 : random.whole(10, side / 3);
                box = {random.whole(0, side - w), random.whole(0, side - h), 0, 0};
                box.right = box.left + w;
                box.bottom = box.top + h;
                if (random.chance(0.5) && side >= 100) box = {box.top, box.left, box.top + h, box.left + w};
                if (box.right > side || box.bottom > side) continue;
                if (!world.addWall({static_cast<double>(box.left), static_cast<double>(box.top), static_cast<double>(box.right), static_cast<double>(box.bottom)})) continue;
            } else {
                const long other = random.chance(0.5) ? half : random.whole(4, std::min(100L, side / 2));
                const slow::Spot p{random.whole(other, side - other), random.whole(other, side - other)};
                if (!world.addUnit({static_cast<double>(p.x), static_cast<double>(p.y)}, {.size = static_cast<double>(2 * other)})) continue;
                box = {p.x - other, p.y - other, p.x + other, p.y + other};
            }
            slowly.blocks.push_back({box.left - half, box.top - half, box.right + half, box.bottom + half});
        }
        slow::Spot goal{};
        bool found = false;
        for (int i = 0; i < 200 && !found; ++i) found = slowly.isFree(goal = place());
        if (!found) continue;
        const double shortest = slowly.shortest(start, goal);
        const Point target{static_cast<double>(goal.x), static_cast<double>(goal.y)};
        world.go({unit}, target);
        if (!std::isfinite(shortest)) {
            ++unreachable;
            CHECK(!(world.finalPlace(unit) == target));
            continue;
        }
        ++reachable;
        CHECK(world.finalPlace(unit) == target);
        const double length = wholeWay(world, unit);
        if (length > shortest * (1 + 1e-9) + 1e-6 || length < shortest * (1 - 1e-9) - 1e-6)
            NOTE_FAILURE("scene " + std::to_string(scene) + ": length " + std::to_string(length) + ", shortest " + std::to_string(shortest));
        slow::Spot from = start;
        for (const Point corner : world.way(unit)) {
            const slow::Spot to{std::lround(corner.x), std::lround(corner.y)};
            CHECK(corner == (Point{static_cast<double>(to.x), static_cast<double>(to.y)}));
            CHECK(slowly.isFree(to) && slowly.isOpen(from, to));
            from = to;
        }
        bent += world.way(unit).size() > 1;
        // On the way the unit never overlaps anything, and it arrives in the time that the length allows.
        const int due = static_cast<int>(std::ceil(length / 200 * 60 - 1e-6));
        int steps = 0;
        while (!world.atRest() && steps < due + 5) {
            world.step();
            ++steps;
            const Point p = world.unit(unit)->position;
            for (const slow::Box& b : slowly.blocks)
                CHECK(p.x <= static_cast<double>(b.left) || p.x >= static_cast<double>(b.right) || p.y <= static_cast<double>(b.top) || p.y >= static_cast<double>(b.bottom));
        }
        CHECK(std::abs(steps - due) <= 1);
        CHECK(isAt(world, unit, target));
    }
    std::printf("       %d scenes with a way (%d with corners), %d without\n", reachable, bent, unreachable);
    CHECK(reachable > 250 && unreachable > 30 && bent > 120);
}

// The memory of the visibility graph must not differ from a fresh start when obstacles come and go.
TEST(ways_after_changes) {
    Random random(77);
    World world(1500, 1500);
    std::vector<UnitId> resting;
    std::vector<WallId> walls;
    const UnitId walker = added(world, {30, 30});
    int compared = 0;
    for (int round = 0; round < 400; ++round) {
        for (int i = 0; i < 3; ++i) {
            if (random.chance(0.55)) {
                if (const auto id = world.addUnit({static_cast<double>(random.whole(25, 1475)), static_cast<double>(random.whole(25, 1475))})) resting.push_back(*id);
            } else if (random.chance(0.4)) {
                const double x = static_cast<double>(random.whole(0, 1200));
                const double y = static_cast<double>(random.whole(0, 1200));
                if (const auto id = world.addWall({x, y, x + static_cast<double>(random.whole(10, 300)), y + static_cast<double>(random.whole(10, 300))})) walls.push_back(*id);
            } else if (random.chance(0.5) && !resting.empty()) {
                const std::size_t k = static_cast<std::size_t>(random.whole(0, static_cast<long>(resting.size()) - 1));
                world.removeUnit(resting[k]);
                resting.erase(resting.begin() + static_cast<std::ptrdiff_t>(k));
            } else if (!walls.empty()) {
                const std::size_t k = static_cast<std::size_t>(random.whole(0, static_cast<long>(walls.size()) - 1));
                world.removeWall(walls[k]);
                walls.erase(walls.begin() + static_cast<std::ptrdiff_t>(k));
            }
        }
        const Point target{random.real(0, 1500), random.real(0, 1500)};
        world.go({walker}, target);
        World fresh(1500, 1500);
        const UnitId same = added(fresh, world.unit(walker)->position);
        for (const Wall& w : world.walls()) CHECK(fresh.addWall(w.area).has_value());
        for (const UnitId id : resting) added(fresh, world.unit(id)->position);
        fresh.go({same}, target);
        CHECK(world.finalPlace(walker) == fresh.finalPlace(same));
        CHECK_NEAR(wholeWay(world, walker), wholeWay(fresh, same), 1e-6);
        ++compared;
        restingAfter(world, static_cast<int>(random.whole(0, 200)));
        if (!world.atRest()) world.stop({walker});
        restingAfter(world, 100);
    }
    CHECK_EQUAL(compared, 400);
}

// --- Targets ---

TEST(targets_of_the_table) {
    struct Case {
        Point wanted;
        std::vector<Point> resting;
        std::vector<Point> places;
    };
    const std::vector<Case> cases{
        {{3, 998}, {}, {{25, 975}}},
        {{0, 0}, {}, {{25, 25}}},
        {{-70, 4000}, {}, {{25, 975}}},
        {{500, 500}, {{520, 500}}, {{470, 500}}},
        {{500, 500}, {{500, 500}}, {{500, 450}, {450, 500}, {550, 500}, {500, 550}}},
        {{340, 300}, {{300, 300}, {380, 300}}, {{340, 250}, {340, 350}}},
        {{990, 990}, {{960, 960}}, {{975, 910}, {910, 975}}},
    };
    for (const Case& c : cases) {
        for (int how = 0; how < 8; ++how) {
            World world(1000, 1000);
            const UnitId unit = added(world, turned({100, 700}, how));
            for (const Point p : c.resting) added(world, turned(p, how));
            world.go({unit}, turned(c.wanted, how));
            restingAfter(world, 2000);
            const Point place = world.unit(unit)->position;
            CHECK(std::any_of(c.places.begin(), c.places.end(), [&](Point p) { return turned(p, how) == place; }));
        }
    }
}

TEST(nearest_place_against_all_whole_places) {
    Random random(4711);
    int blocked = 0;
    for (int scene = 0; scene < 500; ++scene) {
        const long half = random.whole(4, 20);
        const long side = random.whole(100, 240);
        World world(static_cast<double>(side), static_cast<double>(side));
        slow::Scene slowly{{half, half, side - half, side - half}, {}};
        const slow::Spot start{random.whole(half, side - half), random.whole(half, side - half)};
        const UnitId unit = added(world, {static_cast<double>(start.x), static_cast<double>(start.y)}, {.size = static_cast<double>(2 * half)});
        for (long i = random.whole(0, 30); i > 0; --i) {
            const long other = random.whole(4, 25);
            const slow::Spot p{random.whole(other, side - other), random.whole(other, side - other)};
            if (!world.addUnit({static_cast<double>(p.x), static_cast<double>(p.y)}, {.size = static_cast<double>(2 * other)})) continue;
            const long d = other + half;
            slowly.blocks.push_back({p.x - d, p.y - d, p.x + d, p.y + d});
        }
        const slow::Spot wanted{random.whole(half, side - half), random.whole(half, side - half)};
        blocked += !slowly.isFree(wanted);
        world.go({unit}, {static_cast<double>(wanted.x), static_cast<double>(wanted.y)});
        const Point place = world.finalPlace(unit);
        // All borders are whole numbers, so the nearest place is one too.
        CHECK_NEAR(std::hypot(place.x - static_cast<double>(wanted.x), place.y - static_cast<double>(wanted.y)), slowly.nearest(start, wanted), 1e-9);
    }
    CHECK(blocked > 100);
}

TEST(no_better_place_means_staying) {
    World world(300, 100);
    const UnitId unit = added(world, {25, 50});
    world.addWall({60, 0, 70, 100});
    world.go({unit}, {290, 50});
    restingAfter(world, 100);
    CHECK(isAt(world, unit, {35, 50}));
    world.go({unit}, {290, 50});
    CHECK(world.atRest());
    CHECK(isAt(world, unit, {35, 50}));
}

TEST(order_to_the_present_place) {
    World world(1000, 1000);
    const UnitId unit = added(world, {333.25, 471.5});
    for (int i = 0; i < 100; ++i) {
        world.go({unit}, {333.25, 471.5});
        CHECK(world.atRest());
        world.step();
        CHECK(isAt(world, unit, {333.25, 471.5}));
    }
}

TEST(enclosed_place_does_not_count) {
    World world(1000, 1000);
    const UnitId unit = added(world, {100, 500});
    world.addWall({600, 400, 800, 410});
    world.addWall({600, 590, 800, 600});
    world.addWall({600, 410, 610, 590});
    world.addWall({790, 410, 800, 590});
    world.go({unit}, {700, 500});
    restingAfter(world, 3000);
    CHECK(world.atRest());
    const Point p = world.unit(unit)->position;  // beside one of the four walls
    CHECK((p == Point{700, 375}) || (p == Point{700, 625}) || (p == Point{575, 500}) || (p == Point{825, 500}));
}

// --- Groups ---

TEST(places_of_groups) {
    World world(1000, 1000);
    std::vector<UnitId> five;
    for (int i = 0; i < 5; ++i) five.push_back(added(world, {100.0 + 60 * i, 800}));
    world.go(five, {500, 500});
    restingAfter(world, 2000);
    std::set<std::pair<double, double>> places;
    for (const Unit& u : world.units()) places.insert({u.position.x, u.position.y});
    CHECK((places == std::set<std::pair<double, double>>{{500, 500}, {500, 450}, {450, 500}, {550, 500}, {500, 550}}));
    world.removeUnit(five[2]);
    five.erase(five.begin() + 2);
    world.go(five, {25, 25});
    restingAfter(world, 2000);
    places.clear();
    for (const Unit& u : world.units()) places.insert({u.position.x, u.position.y});
    CHECK((places == std::set<std::pair<double, double>>{{25, 25}, {75, 25}, {25, 75}, {75, 75}}));
}

// The places of a group are found one after the other: each is the nearest one that is left.
TEST(places_of_a_group_are_the_nearest_ones) {
    Random random(99);
    for (int scene = 0; scene < 60; ++scene) {
        World world(300, 300);
        slow::Scene slowly{{10, 10, 290, 290}, {}};
        const auto spot = [&] { return slow::Spot{random.whole(10, 290), random.whole(10, 290)}; };
        for (int i = 0; i < 12; ++i) {
            const slow::Spot p = spot();
            if (world.addUnit({static_cast<double>(p.x), static_cast<double>(p.y)}, {.size = 20})) slowly.blocks.push_back({p.x - 20, p.y - 20, p.x + 20, p.y + 20});
        }
        std::vector<UnitId> group;
        slow::Spot any{};
        while (group.size() < 9) {
            const slow::Spot p = spot();
            if (const auto id = world.addUnit({static_cast<double>(p.x), static_cast<double>(p.y)}, {.size = 20})) {
                if (group.empty()) any = p;
                const std::vector<bool> seen = slowly.reachable(any);
                if (seen[static_cast<std::size_t>((p.y - 10) * 281 + p.x - 10)])
                    group.push_back(*id);
                else
                    world.removeUnit(*id);
            }
        }
        const slow::Spot target = spot();
        world.go(group, {static_cast<double>(target.x), static_cast<double>(target.y)});
        std::vector<Point> places;
        for (const UnitId id : group) places.push_back(world.finalPlace(id));
        const auto apart = [&](Point p) { return std::hypot(p.x - static_cast<double>(target.x), p.y - static_cast<double>(target.y)); };
        std::sort(places.begin(), places.end(), [&](Point a, Point b) { return apart(a) < apart(b); });
        CHECK_NEAR(apart(places[0]), slowly.nearest(any, target), 1e-9);
        checkFinalPlaces(world);
        restingAfter(world, 5000);
        CHECK(world.atRest());
        checkEverythingIsFine(world);
    }
}

TEST(exchange_is_never_worse_than_the_order_of_selection) {
    Random random(3);
    double given = 0;
    double chosen = 0;
    for (int scene = 0; scene < 80; ++scene) {
        World world(1000, 1000);
        for (int i = 0; i < 5; ++i) {
            const double x = static_cast<double>(random.whole(0, 700));
            const double y = static_cast<double>(random.whole(0, 700));
            world.addWall({x, y, x + static_cast<double>(random.whole(10, 300)), y + static_cast<double>(random.whole(10, 300))});
        }
        std::vector<UnitId> group;
        while (group.size() < 8)
            if (const auto id = world.addUnit({random.real(25, 975), random.real(25, 975)})) group.push_back(*id);
        std::vector<UnitId> selected = group;
        for (std::size_t i = selected.size() - 1; i > 0; --i) std::swap(selected[i], selected[static_cast<std::size_t>(random.whole(0, static_cast<long>(i)))]);
        const Point target{random.real(25, 975), random.real(25, 975)};
        std::vector<Point> starts;
        for (const UnitId id : selected) starts.push_back(world.unit(id)->position);
        world.go(selected, target);
        double sum = 0;
        std::vector<Point> places;
        for (std::size_t i = 0; i < selected.size(); ++i) {
            sum += lengthOfWay(starts[i], world.way(selected[i]));
            places.push_back(world.finalPlace(selected[i]));
        }
        const auto [px, py] = target;
        std::stable_sort(places.begin(), places.end(), [&, x = px, y = py](Point a, Point b) { return std::hypot(a.x - x, a.y - y) < std::hypot(b.x - x, b.y - y) - 1e-9; });
        // The same walls, one unit after the other to the place that it would get without an exchange.
        double plain = 0;
        for (std::size_t i = 0; i < selected.size(); ++i) {
            World alone(1000, 1000);
            const UnitId unit = added(alone, starts[i]);
            for (const Wall& w : world.walls()) alone.addWall(w.area);
            alone.go({unit}, places[i]);
            if (!(alone.finalPlace(unit) == places[i])) plain = 1e9;  // it cannot get there at all
            plain += wholeWay(alone, unit);
        }
        if (plain < 1e9) {
            given += plain;
            chosen += sum;
        }
    }
    std::printf("       all ways together: %.0f without exchange, %.0f with\n", given, chosen);
    CHECK(chosen < 0.95 * given);
}

TEST(same_order_again_moves_nobody) {
    Random random(8);
    World world(1000, 1000);
    world.addWall({450, 300, 480, 800});
    std::vector<UnitId> group;
    while (group.size() < 25) {
        const UnitSpec spec{.size = group.size() % 3 == 0 ? 30.0 : group.size() % 3 == 1 ? 50.0 : 74.0};
        if (const auto id = world.addUnit({random.real(40, 960), random.real(40, 960)}, spec)) group.push_back(*id);
    }
    for (int round = 0; round < 5; ++round) {
        const Point target{random.real(0, 1000), random.real(0, 1000)};
        world.go(group, target);
        restingAfter(world, 5000);
        CHECK(world.atRest());
        std::map<UnitId, Point> places;
        for (const Unit& u : world.units()) places[u.id] = u.position;
        for (int i = 0; i < 100; ++i) {
            world.go(group, target);
            CHECK(world.atRest());
            world.step();
        }
        for (const Unit& u : world.units()) CHECK(u.position == places[u.id]);
    }
}

// More units than places: everybody finds a place, nobody overlaps, and the order can be repeated.
TEST(group_in_a_pocket) {
    World world(400, 300);
    world.addWall({150, 0, 160, 300});
    std::vector<UnitId> group;
    for (const Point p : {Point{25, 25}, Point{75, 25}, Point{25, 80}, Point{80, 80}, Point{25, 140}, Point{90, 200}, Point{30, 260}, Point{120, 270}}) group.push_back(added(world, p));
    for (const Point target : {Point{75, 150}, Point{390, 290}, Point{60, 70}, Point{10, 280}}) {
        world.go(group, target);
        checkFinalPlaces(world);
        restingAfter(world, 3000);
        CHECK(world.atRest());
        checkEverythingIsFine(world);
        std::vector<Point> before;
        for (const Unit& u : world.units()) before.push_back(u.position);
        world.go(group, target);
        restingAfter(world, 3000);
        std::vector<Point> after;
        for (const Unit& u : world.units()) after.push_back(u.position);
        CHECK(before == after);
    }
}

TEST(full_world_stays_as_it_is) {
    World world(1000, 1000);
    std::vector<UnitId> all;
    for (int y = 0; y < 20; ++y)
        for (int x = 0; x < 20; ++x) all.push_back(added(world, {25.0 + 50 * x, 25.0 + 50 * y}));
    Refusal why = Refusal::None;
    CHECK(!world.addUnitNear({500, 500}, {}, &why));
    CHECK(why == Refusal::NoRoom);
    for (const Point target : {Point{500, 500}, Point{0, 0}, Point{312, 844}}) {
        world.go(all, target);
        restingAfter(world, 2000);
        CHECK(world.atRest());
        checkEverythingIsFine(world);
        world.go({all[37]}, target);
        restingAfter(world, 2000);
        CHECK(world.atRest());
        checkEverythingIsFine(world);
    }
    // With one hole a unit can go there.
    world.removeUnit(all[210]);
    world.go({all[211]}, {525, 525});
    restingAfter(world, 100);
    CHECK(isAt(world, all[211], {525, 525}));
}

// --- On the way ---

TEST(speed_and_arrival) {
    World world(1000, 1000);
    const UnitId unit = added(world, {100, 500});
    added(world, {500, 500});
    world.go({unit}, {900, 500});
    for (int i = 0; i < 60; ++i) world.step();
    const Point p = world.unit(unit)->position;
    CHECK_NEAR(p.x, 297.99, 0.005);
    CHECK(std::abs(p.y - 471.72) < 0.005 || std::abs(p.y - 528.28) < 0.005);
    CHECK_NEAR(60 + restingAfter(world, 1000), 807.107 / 200 * 60, 1.0);
    CHECK(isAt(world, unit, {900, 500}));

    // The rest of a step at a corner is used on the next part.
    World corner(1000, 1000);
    const UnitId other = added(corner, {100, 500}, {.speed = 4567});
    added(corner, {500, 500});
    corner.go({other}, {900, 500});
    CHECK_EQUAL(restingAfter(corner, 1000), static_cast<int>(std::ceil(807.10678 / 4567 * 60)));
}

TEST(new_obstacle_on_the_way) {
    World world(1000, 1000);
    const UnitId unit = added(world, {100, 500});
    world.go({unit}, {900, 500});
    for (int i = 0; i < 60; ++i) world.step();
    added(world, {600, 500});
    CHECK(world.unit(unit)->state == State::Moving);
    slow::Scene scene{{25, 25, 975, 975}, {{550, 450, 650, 550}}};
    CHECK_NEAR(wholeWay(world, unit), scene.shortest({300, 500}, {900, 500}), 0.002);
    restingAfter(world, 1000);
    CHECK(isAt(world, unit, {900, 500}));
}

TEST(target_is_taken) {
    World world(1000, 1000);
    const UnitId unit = added(world, {100, 500});
    world.go({unit}, {900, 500});
    for (int i = 0; i < 30; ++i) world.step();
    added(world, {880, 500});
    restingAfter(world, 1000);
    CHECK(isAt(world, unit, {930, 500}));
    checkEverythingIsFine(world);
}

TEST(reservations_of_others_count) {
    World world(1000, 1000);
    const UnitId far = added(world, {100, 100});
    const UnitId near = added(world, {500, 300});
    world.go({far}, {500, 500});
    world.go({near}, {500, 500});
    restingAfter(world, 1000);
    CHECK(isAt(world, far, {500, 500}));
    CHECK_NEAR(std::abs(world.unit(near)->position.x - 500) + std::abs(world.unit(near)->position.y - 500), 50, 1e-9);
}

TEST(reservation_ends_with_the_order) {
    // 1: another order, 2: stopped, 3: removed, 4: moved by hand
    for (int how = 1; how <= 4; ++how) {
        World world(1000, 1000);
        const UnitId first = added(world, {100, 100});
        const UnitId second = added(world, {900, 900});
        world.go({first}, {500, 500});
        for (int i = 0; i < 20; ++i) world.step();
        if (how == 1) world.go({first}, {100, 900});
        if (how == 2) world.stop({first});
        if (how == 3) world.removeUnit(first);
        if (how == 4) {
            world.grab(first);
            world.drag(first, {200, 200});
            world.release(first);
            CHECK(isAt(world, first, {200, 200}));
        }
        world.go({second}, {500, 500});
        restingAfter(world, 2000);
        CHECK(isAt(world, second, {500, 500}));
    }
}

TEST(arrived_and_moved_away_leaves_its_place_free) {
    World world(1000, 1000);
    const std::vector<UnitId> group{added(world, {100, 100}), added(world, {160, 100}), added(world, {220, 100})};
    world.go(group, {500, 500});
    restingAfter(world, 1000);
    UnitId middle = 0;
    for (const UnitId id : group)
        if (isAt(world, id, {500, 500})) middle = id;
    CHECK(middle != 0);
    world.go({middle}, {900, 900});
    restingAfter(world, 1000);
    const UnitId next = added(world, {500, 800});
    world.go({next}, {500, 500});
    restingAfter(world, 1000);
    CHECK(isAt(world, next, {500, 500}));
}

TEST(units_that_cross_come_apart) {
    for (int delay = 0; delay < 40; ++delay) {
        World world(1000, 1000);
        const UnitId a = added(world, {400, 500});
        const UnitId b = added(world, {600, 500});
        world.go({a}, {500, 500});
        for (int i = 0; i < delay; ++i) world.step();
        world.go({b}, {300, 500});  // goes over the place where the first one arrives
        restingAfter(world, 1000);
        CHECK(world.atRest());
        CHECK(isAt(world, a, {500, 500}));
        CHECK(isAt(world, b, {300, 500}));
    }
}

TEST(stop_on_top_of_each_other) {
    World world(1000, 1000);
    const UnitId a = added(world, {400, 500});
    const UnitId b = added(world, {600, 500});
    world.go({b}, {900, 500});
    world.go({a}, {800, 500});
    world.go({b}, {200, 500});
    for (int i = 0; i < 30; ++i) world.step();
    world.stop({a, b});
    CHECK(world.unit(a)->state == State::Resting);
    CHECK(isAt(world, a, {500, 500}));
    restingAfter(world, 200);
    CHECK(world.atRest());
    checkEverythingIsFine(world);
    CHECK_NEAR(distance(world.unit(b)->position, {500, 500}), 50, 1e-9);
}

// A corridor for one unit, closed at one end. Units cross inside, and one is stopped where there is only room for one.
TEST(crossing_in_a_dead_end) {
    Random random(5);
    for (int round = 0; round < 200; ++round) {
        World world(400, 200);
        world.addWall({0, 0, 300, 70});
        world.addWall({0, 130, 300, 200});
        const UnitId a = added(world, {25, 100});
        const UnitId b = added(world, {75, 100});
        const UnitId c = added(world, {350, 100});
        const std::array<UnitId, 3> all{a, b, c};
        for (int i = 0; i < 12; ++i) {
            const UnitId id = all[static_cast<std::size_t>(random.whole(0, 2))];
            if (random.chance(0.25))
                world.stop({id});
            else
                world.go({id}, {random.real(0, 400), random.real(0, 200)});
            checkFinalPlaces(world);
            for (long k = random.whole(0, 50); k > 0; --k) world.step();
        }
        const int steps = restingAfter(world, 6000);
        CHECK(world.atRest());
        CHECK(steps < 3000);
        checkEverythingIsFine(world);
    }
}

TEST(waiting_unit_goes_on_when_the_way_opens) {
    World world(1000, 200);
    const UnitId unit = added(world, {100, 100});
    world.go({unit}, {900, 100});
    for (int i = 0; i < 30; ++i) world.step();
    const auto wall = world.addWall({500, 0, 520, 190});  // leaves no room for a unit
    CHECK(wall.has_value());
    restingAfter(world, 2000);
    CHECK(isAt(world, unit, {475, 100}));  // a wall cuts it off for good: the nearest place on this side

    // Something that can go away again: a unit in the only opening.
    World gate(1000, 300);
    gate.addWall({500, 0, 520, 120});
    gate.addWall({500, 180, 520, 300});
    const UnitId walker = added(gate, {200, 150});
    gate.go({walker}, {900, 150});
    for (int i = 0; i < 30; ++i) gate.step();
    const UnitId plug = added(gate, {510, 150});
    CHECK(gate.unit(walker)->state == State::Waiting);
    CHECK(gate.unit(walker)->target.has_value());
    for (int i = 0; i < 60; ++i) gate.step();
    CHECK(gate.unit(walker)->state == State::Waiting);
    CHECK(isAt(gate, walker, {300, 150}));
    gate.removeUnit(plug);
    restingAfter(gate, 1000);
    CHECK(isAt(gate, walker, {900, 150}));

    // After two seconds it takes the nearest place that it can reach, and stays there.
    gate.go({walker}, {100, 150});
    for (int i = 0; i < 30; ++i) gate.step();
    const UnitId again = added(gate, {510, 150});
    restingAfter(gate, 2000);
    CHECK(gate.atRest());
    CHECK(isAt(gate, walker, {545, 100}));
    gate.removeUnit(again);
    for (int i = 0; i < 60; ++i) gate.step();
    CHECK(isAt(gate, walker, {545, 100}));
}

TEST(further_targets) {
    World world(1000, 1000);
    const UnitId unit = added(world, {100, 100});
    world.goAfterwards({unit}, {500, 100});  // rests: goes at once
    CHECK(world.unit(unit)->state == State::Moving);
    world.goAfterwards({unit}, {500, 500});
    world.goAfterwards({unit}, {100, 500});
    CHECK_EQUAL(world.unit(unit)->further.size(), std::size_t{2});
    const int steps = restingAfter(world, 5000);
    CHECK(isAt(world, unit, {100, 500}));
    CHECK_NEAR(steps, 1200 / 200.0 * 60, 1);  // no time is lost at the targets
    world.goAfterwards({unit}, {900, 500});
    world.goAfterwards({unit}, {900, 100});
    world.go({unit}, {100, 100});  // a new order replaces all
    restingAfter(world, 5000);
    CHECK(isAt(world, unit, {100, 100}));
}

// --- The arrangements that once went wrong ---

TEST(second_unit_finds_a_nearer_place) {
    // Eight units on an arc around the lower right corner, with one opening. One of the other two is on its way into the
    // opening when both are sent into the corner.
    for (int when = 0; when <= 300; when += 5) {
        World world(1000, 1000);
        for (const double degrees : {0, 10, 20, 31, 59, 70, 80, 90})
            added(world, {975 - 330 * std::cos(degrees * pi / 180), 975 - 330 * std::sin(degrees * pi / 180)});
        const UnitId first = added(world, {300, 300});
        const UnitId second = added(world, {200, 420});
        world.go({second}, {900, 900});
        for (int i = 0; i < when; ++i) world.step();
        world.go({first, second}, {975, 975});
        restingAfter(world, 5000);
        CHECK(world.atRest());
        checkEverythingIsFine(world);
        CHECK(isAt(world, first, {975, 975}) || isAt(world, second, {975, 975}));
    }
}

TEST(edge_to_edge_and_near_the_border) {
    World world(1000, 1000);
    for (int i = 0; i < 10; ++i) added(world, {300.0 + 50 * i, 975});
    for (int i = 0; i < 10; ++i) added(world, {300.0 + 50 * i, 925});
    const UnitId unit = added(world, {100, 975});
    for (const Point target : {Point{950, 999}, Point{500, 975}, Point{1000, 1000}, Point{0, 1000}, Point{525, 950}}) {
        world.go({unit}, target);
        restingAfter(world, 2000);
        CHECK(world.atRest());
        checkEverythingIsFine(world);
    }
}

TEST(new_units_never_overlap) {
    World world(1000, 1000);
    int count = 0;
    while (world.addUnitNear({500, 500})) ++count;
    CHECK(count > 300 && count <= 400);
    checkEverythingIsFine(world);
    std::printf("       %d units created at the same place\n", count);
}

// --- By hand ---

TEST(dragging) {
    World world(1000, 1000);
    const UnitId unit = added(world, {100, 500});
    added(world, {500, 500});
    CHECK(world.grab(unit));
    CHECK(world.unit(unit)->state == State::Held);
    world.drag(unit, {900, 500});  // one quick movement: it must not jump through the other one
    CHECK(isAt(world, unit, {450, 500}));
    world.drag(unit, {900, 430});  // now it slides along the edge and on
    CHECK(isAt(world, unit, {900, 430}));
    world.drag(unit, {2000, -300});
    CHECK(isAt(world, unit, {975, 25}));
    world.release(unit);
    CHECK(world.unit(unit)->state == State::Resting);
    CHECK(isAt(world, unit, {975, 25}));
    CHECK(!world.grab(77));
    world.drag(77, {0, 0});
    world.release(77);
}

TEST(dragging_never_overlaps) {
    Random random(12);
    for (int scene = 0; scene < 40; ++scene) {
        World world(600, 600);
        std::vector<slow::Box> blocks;
        const UnitId unit = added(world, {300, 300}, {.size = 40});
        for (int i = 0; i < 40; ++i) {
            const long half = random.whole(4, 40);
            const slow::Spot p{random.whole(half, 600 - half), random.whole(half, 600 - half)};
            if (world.addUnit({static_cast<double>(p.x), static_cast<double>(p.y)}, {.size = static_cast<double>(2 * half)}))
                blocks.push_back({p.x - half - 20, p.y - half - 20, p.x + half + 20, p.y + half + 20});
        }
        world.grab(unit);
        slow::Scene slowly{{20, 20, 580, 580}, blocks};
        const std::vector<bool> reachable = slowly.reachable({300, 300});
        for (int i = 0; i < 100; ++i) {
            world.drag(unit, {random.real(-300, 900), random.real(-300, 900)});
            const Point p = world.unit(unit)->position;
            for (const slow::Box& b : blocks)
                CHECK(p.x <= static_cast<double>(b.left) || p.x >= static_cast<double>(b.right) || p.y <= static_cast<double>(b.top) || p.y >= static_cast<double>(b.bottom));
            // It has not jumped into a part that is closed off: one of the whole places around it can be reached.
            bool inside = false;
            for (const double x : {std::floor(p.x), std::ceil(p.x)})
                for (const double y : {std::floor(p.y), std::ceil(p.y)})
                    inside = inside || reachable[static_cast<std::size_t>((static_cast<long>(y) - 20) * 561 + static_cast<long>(x) - 20)];
            CHECK(inside);
        }
        world.release(unit);
        restingAfter(world, 1000);
        checkEverythingIsFine(world);
    }
}

TEST(dragging_a_moving_unit_ends_its_order) {
    World world(1000, 1000);
    const UnitId unit = added(world, {100, 100});
    world.go({unit}, {900, 100});
    world.goAfterwards({unit}, {900, 900});
    for (int i = 0; i < 30; ++i) world.step();
    world.grab(unit);
    world.drag(unit, {300, 600});
    world.release(unit);
    for (int i = 0; i < 100; ++i) world.step();
    CHECK(isAt(world, unit, {300, 600}));
    CHECK(world.atRest());
}

TEST(hand_and_target_at_the_same_place) {
    World world(1000, 1000);
    const UnitId walker = added(world, {100, 500});
    const UnitId other = added(world, {800, 800});
    world.go({walker}, {800, 500});
    for (int i = 0; i < 30; ++i) world.step();
    world.grab(other);
    world.drag(other, {790, 500});
    restingAfter(world, 300);                       // the walker arrives while the other one hangs above its target
    CHECK(isAt(world, walker, {800, 500}));
    world.release(other);
    restingAfter(world, 300);
    checkEverythingIsFine(world);

    world.go({walker}, {100, 500});
    for (int i = 0; i < 30; ++i) world.step();
    world.grab(other);
    world.drag(other, {110, 500});
    world.release(other);                           // put down on the target of the walker
    CHECK(isAt(world, other, {110, 500}));
    restingAfter(world, 1000);
    CHECK(world.atRest());
    checkEverythingIsFine(world);
}

// --- Walls, limits, wrong values ---

TEST(walls) {
    World world(1000, 1000);
    added(world, {500, 500});
    Refusal why = Refusal::None;
    CHECK(!world.addWall({400, 400, 480, 480}, &why));
    CHECK(why == Refusal::OnUnit);
    CHECK(world.addWall({400, 400, 475, 600}, &why).has_value());  // touches it
    CHECK(!world.addWall({-1, 0, 10, 10}, &why) && why == Refusal::OutsideWorld);
    CHECK(!world.addWall({0, 0, 0, 10}, &why) && why == Refusal::BadNumber);
    CHECK(!world.addWall({0, 0, std::nan(""), 10}, &why) && why == Refusal::BadNumber);
    CHECK(!world.addUnit({410, 410}, {}, &why) && why == Refusal::OnWall);
    CHECK(!world.addUnit({520, 520}, {}, &why) && why == Refusal::OnUnit);
    CHECK(!world.addUnit({24, 500}, {}, &why) && why == Refusal::OutsideWorld);
    CHECK(!world.addUnit({1e300, 500}, {}, &why) && why == Refusal::OutsideWorld);
    CHECK(!world.addUnit({HUGE_VAL, 500}, {}, &why) && why == Refusal::BadNumber);
    CHECK(!world.addUnit({100, 100}, {.size = 7}, &why) && why == Refusal::BadNumber);
    CHECK(!world.addUnit({100, 100}, {.size = 201}, &why) && why == Refusal::BadNumber);
    CHECK(!world.addUnit({100, 100}, {.speed = std::nan("")}, &why) && why == Refusal::BadNumber);
    CHECK(!world.addUnitNear({100, 100}, {.size = std::nan("")}, &why) && why == Refusal::BadNumber);
    CHECK(world.addUnit({100, 100}, {.size = 8}, &why).has_value() && why == Refusal::None);
    CHECK(!world.removeWall(9) && !world.removeUnit(99) && !world.unit(99));
    world.go({99, 1, 1, 99}, {200, 200});
    world.go({1}, {std::nan(""), 3});
    CHECK_EQUAL(world.way(99).size(), std::size_t{0});
    int thrown = 0;
    for (const double side : {99.0, 20001.0, std::nan(""), -5.0}) {
        try {
            World bad(side, 500);
        } catch (const std::invalid_argument&) {
            ++thrown;
        }
    }
    CHECK_EQUAL(thrown, 4);
    World small(100, 100);
    CHECK(!small.addUnitNear({50, 50}, {.size = 200}, &why) && why == Refusal::OutsideWorld);
    CHECK(small.addUnitNear({50, 50}, {.size = 100}).has_value());
}

TEST(wall_drawn_through_ways_and_targets) {
    Random random(31);
    int refused = 0;
    int accepted = 0;
    for (int scene = 0; scene < 150; ++scene) {
        World world(500, 500);
        std::vector<UnitId> units;
        while (units.size() < 12)
            if (const auto id = world.addUnitNear({random.real(0, 500), random.real(0, 500)})) units.push_back(*id);
        for (int i = 0; i < 15; ++i) {
            for (const UnitId id : units)
                if (random.chance(0.5)) world.go({id}, {random.real(0, 500), random.real(0, 500)});
            for (long k = random.whole(0, 40); k > 0; --k) world.step();
            const double x = 10.0 * static_cast<double>(random.whole(0, 40));
            const double y = 10.0 * static_cast<double>(random.whole(0, 40));
            const bool flat = random.chance(0.5);
            const Rect area{x, y, std::min(500.0, x + (flat ? 200 : 10)), std::min(500.0, y + (flat ? 10 : 200))};
            Refusal why = Refusal::None;
            if (world.addWall(area, &why)) {
                ++accepted;
            } else {
                ++refused;
                CHECK(why == Refusal::OnUnit || why == Refusal::NoRoom);
            }
            checkFinalPlaces(world);
        }
        restingAfter(world, 20000);
        CHECK(world.atRest());
        checkEverythingIsFine(world);
    }
    std::printf("       %d walls drawn, %d refused because a unit was in the way\n", accepted, refused);
    CHECK(accepted > 100);
}

TEST(all_sizes_together) {
    Random random(64);
    World world(2000, 2000);
    std::vector<UnitId> units;
    for (int i = 0; i < 60; ++i) {
        const UnitSpec spec{.size = random.real(8, 200), .speed = random.real(50, 1000)};
        if (const auto id = world.addUnitNear({random.real(0, 2000), random.real(0, 2000)}, spec)) units.push_back(*id);
    }
    for (int round = 0; round < 10; ++round) {
        world.go(units, {random.real(0, 2000), random.real(0, 2000)});
        checkFinalPlaces(world);
        restingAfter(world, 20000);
        CHECK(world.atRest());
        checkEverythingIsFine(world);
    }
}

// The most important rule: whatever happens before, at the end nothing overlaps.
TEST(random_orders) {
    int longest = 0;
    for (unsigned scene = 0; scene < 200; ++scene) {
        Random random(1000 + scene);
        const double side = static_cast<double>(random.whole(400, 1000));
        World world(side, side);
        std::vector<WallId> walls;
        for (long i = random.whole(0, 6); i > 0; --i) {
            const double x = random.real(0, side - 20);
            const double y = random.real(0, side - 20);
            const bool flat = random.chance(0.5);
            const Rect area{x, y, std::min(side, x + (flat ? random.real(20, side) : 12)), std::min(side, y + (flat ? 12 : random.real(20, side)))};
            if (const auto id = world.addWall(area)) walls.push_back(*id);
        }
        const long count = random.whole(2, 60);
        const auto place = [&] { return Point{random.real(-50, side + 50), random.real(-50, side + 50)}; };
        const auto spec = [&] { return scene % 4 == 0 ? UnitSpec{.size = random.real(20, 90), .speed = random.real(80, 400)} : UnitSpec{}; };
        for (long i = 0; i < count; ++i) world.addUnitNear(place(), spec());
        for (int order = 0; order < 50; ++order) {
            std::vector<UnitId> ids = world.unitIds();
            std::vector<UnitId> some;
            const double share = random.real(0, 1);
            for (const UnitId id : ids)
                if (random.chance(share)) some.push_back(id);
            const double what = random.real(0, 1);
            if (what < 0.6) {
                world.go(some, place());
            } else if (what < 0.7) {
                world.goAfterwards(some, place());
            } else if (what < 0.8) {
                world.stop(some);
            } else if (what < 0.9 && !ids.empty()) {
                const UnitId id = ids[static_cast<std::size_t>(random.whole(0, static_cast<long>(ids.size()) - 1))];
                world.grab(id);
                for (int i = 0; i < 3; ++i) {
                    world.drag(id, place());
                    world.step();
                }
                world.release(id);
            } else if (what < 0.94) {
                world.addUnitNear(place(), spec());
            } else if (what < 0.97 && !ids.empty()) {
                world.removeUnit(ids[static_cast<std::size_t>(random.whole(0, static_cast<long>(ids.size()) - 1))]);
            } else if (!walls.empty()) {
                world.removeWall(walls.back());
                walls.pop_back();
            }
            checkFinalPlaces(world);
            for (long i = random.chance(0.3) ? 0 : random.whole(0, 90); i > 0; --i) world.step();
        }
        const int steps = restingAfter(world, 60 * 120);
        longest = std::max(longest, steps);
        if (!world.atRest()) NOTE_FAILURE("scene " + std::to_string(scene) + " does not come to rest");
        checkEverythingIsFine(world);
        if (check::failures() > 0) {
            std::printf("       first problem in scene %u\n", scene);
            break;
        }
    }
    std::printf("       the longest time until everything rested: %.1f s\n", longest / 60.0);
}

// Every scene has its own world; the worlds share nothing, so the number of threads cannot matter.
TEST(worlds_in_several_threads) {
    const auto play = [](unsigned seed) {
        Random random(seed);
        World world(800, 800);
        for (int i = 0; i < 25; ++i) world.addUnitNear({random.real(0, 800), random.real(0, 800)});
        for (int i = 0; i < 10; ++i) {
            std::vector<UnitId> some;
            for (const UnitId id : world.unitIds())
                if (random.chance(0.5)) some.push_back(id);
            world.go(some, {random.real(0, 800), random.real(0, 800)});
            for (int k = 0; k < 40; ++k) world.step();
        }
        std::vector<Point> places;
        for (const Unit& u : world.units()) places.push_back(u.position);
        return places;
    };
    constexpr unsigned scenes = 8;
    std::vector<std::vector<Point>> alone(scenes);
    for (unsigned s = 0; s < scenes; ++s) alone[s] = play(s);
    for (const unsigned threads : {2U, 3U, 8U}) {
        std::vector<std::vector<Point>> together(scenes);
        std::vector<std::thread> workers;
        for (unsigned t = 0; t < threads; ++t)
            workers.emplace_back([&, t] {
                for (unsigned s = t; s < scenes; s += threads) together[s] = play(s);
            });
        for (std::thread& w : workers) w.join();
        CHECK(together == alone);
    }
}

TEST(a_target_given_up_is_followed_by_the_next_one) {
    World world(1000, 100);  // a corridor as wide as the unit
    const UnitId unit = added(world, {50, 50}, {.size = 100});
    world.go({unit}, {900, 50});
    world.goAfterwards({unit}, {100, 50});
    for (int i = 0; i < 30; ++i) world.step();
    const double front = world.unit(unit)->position.x + 50;
    CHECK(world.addWall({front, 0, front + 10, 100}).has_value());  // nothing nearer to the first target can be reached
    CHECK(restingAfter(world, 1000) < 1000);
    CHECK(isAt(world, unit, {100, 50}));
    CHECK(world.unit(unit)->further.empty());
}

TEST(a_unit_in_the_hand_reserves_nothing) {
    World world(1000, 1000);
    const UnitId held = added(world, {100, 100});
    const UnitId other = added(world, {500, 500});
    CHECK(world.grab(held));
    world.drag(held, {800, 800});
    world.go({other}, {100, 100});  // where the unit in the hand has been
    restingAfter(world, 1000);      // the unit in the hand never rests
    CHECK(isAt(world, other, {100, 100}));
}

// --- Speed ---

// Far above what a usual computer needs, so that a slow or busy one passes as well. A mistake in the search costs seconds.
constexpr double timeLimit = 1000;  // milliseconds

TEST(speed_with_many_sizes) {
#if defined(__OPTIMIZE__) && !defined(SANITIZED)
    constexpr bool strict = true;
#else
    constexpr bool strict = false;
#endif
    // Every size needs its own graph. Forty of them must all be kept: built again for every unit, an order takes seconds.
    Random random(1);
    World world(10000, 10000);
    while (world.walls().size() < 1000) {
        const double x = random.real(0, 9900);
        const double y = random.real(0, 9900);
        world.addWall({x, y, x + random.real(20, 80), y + random.real(20, 80)});
    }
    std::vector<UnitId> group;
    while (world.unitCount() < 500) {
        UnitSpec spec;
        spec.size = 20 + 2 * static_cast<double>(world.unitCount() % 40);
        const auto id = world.addUnit({random.real(0, 10000), random.real(0, 10000)}, spec);
        if (id && group.size() < 100) group.push_back(*id);
    }
    world.go(group, {1000, 5000});
    const std::clock_t start = std::clock();
    world.go(group, {5000, 5000});
    const double order = 1000.0 * static_cast<double>(std::clock() - start) / CLOCKS_PER_SEC;
    std::printf("       100 units of 40 sizes: a second order after %.1f ms\n", order);
    if (strict) CHECK(order < timeLimit);
}

TEST(speed_of_large_worlds) {
#if defined(__OPTIMIZE__) && !defined(SANITIZED)
    constexpr bool strict = true;
#else
    constexpr bool strict = false;
#endif
    // Time of the processor, the best of three tries: other programs on the computer count as little as possible.
    const auto milliseconds = [](std::clock_t since) { return 1000.0 * static_cast<double>(std::clock() - since) / CLOCKS_PER_SEC; };
    double best = 1e9;
    for (int attempt = 0; attempt < 3; ++attempt) {
        Random random(7);
        World world(3000, 3000);
        while (world.unitCount() < 300) world.addUnit({random.real(0, 3000), random.real(0, 3000)});
        std::vector<UnitId> group;
        while (group.size() < 100)
            if (const auto id = world.addUnit({random.real(0, 1000), random.real(0, 1000)})) group.push_back(*id);
        const std::clock_t start = std::clock();
        world.go(group, {2400, 2400});
        const auto isWaiting = [&] {
            const std::vector<Unit> units = world.units();
            return std::any_of(units.begin(), units.end(), [](const Unit& u) { return u.state == State::Waiting; });
        };
        while (isWaiting()) world.step();
        best = std::min(best, milliseconds(start));
    }
    std::printf("       100 units among 300 resting ones: all ways after %.1f ms\n", best);
    if (strict) CHECK(best < timeLimit);

    Random random(11);
    World world(10000, 10000);
    while (world.walls().size() < 1000) {
        const double x = random.real(0, 9400);
        const double y = random.real(0, 9400);
        const double length = random.real(20, 600);
        random.chance(0.5) ? world.addWall({x, y, x + length, y + 20}) : world.addWall({x, y, x + 20, y + length});
    }
    while (world.unitCount() < 1000) world.addUnit({random.real(0, 10000), random.real(0, 10000)});
    std::clock_t start = std::clock();
    world.go(world.unitIds(), {4000, 6000});
    const double order = milliseconds(start);
    double worst = 0;
    int steps = 0;
    for (; !world.atRest() && steps < 60 * 300; ++steps) {
        start = std::clock();
        world.step();
        worst = std::max(worst, milliseconds(start));
    }
    std::printf("       1000 units, 1000 walls: order %.1f ms, slowest of %d steps %.1f ms\n", order, steps, worst);
    CHECK(world.atRest());
    checkEverythingIsFine(world);
    if (strict) CHECK(order < timeLimit && worst < timeLimit);
}

int main(int argc, char** argv) { return check::main(argc, argv); }
