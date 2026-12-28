#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

#include "cell_grid.hpp"
#include "verlet/random.hpp"
#include "verlet/world.hpp"

using namespace verlet;

namespace {

using Pairs = std::vector<std::pair<World::Id, World::Id>>;

/// The slow but obviously right way.
Pairs all_overlaps(const World& world) {
    Pairs pairs;
    const double reach = 4 * world.settings().radius * world.settings().radius;
    for (World::Id a = 0; a < world.size(); ++a) {
        for (World::Id b = a + 1; b < world.size(); ++b) {
            const Vec2 delta = world.position(a) - world.position(b);
            if (dot(delta, delta) < reach) pairs.emplace_back(a, b);
        }
    }
    return pairs;
}

TEST(ContactSearch, FindsTheSamePairsAsComparingEverybody) {
    TaskPool pool(3);
    Random random(7);
    std::size_t found = 0;
    for (int layout = 0; layout < 200; ++layout) {
        Settings s;
        s.radius = layout % 3 == 0 ? 0.5 : random.between(0.1, 1.5);
        s.width = random.between(2 * s.radius, 30);
        s.height = random.between(2 * s.radius, 30);
        World world(s, pool);
        const int discs = 1 + static_cast<int>(random.unit() * 150);
        for (int i = 0; i < discs; ++i) {
            Vec2 p{random.between(s.radius, s.width - s.radius), random.between(s.radius, s.height - s.radius)};
            // A third of the discs exactly on multiples of the diameter, where the borders of cells are, and some
            // exactly at a wall.
            const auto snap = [&](double value, double size) {
                const double on_border = std::round(value / (2 * s.radius)) * 2 * s.radius;
                return std::clamp(on_border, s.radius, size - s.radius);
            };
            if (i % 3 == 0) p = {snap(p.x, s.width), snap(p.y, s.height)};
            if (i % 7 == 0) p.x = i % 2 == 0 ? s.radius : s.width - s.radius;
            world.add(p);
        }
        const Pairs expected = all_overlaps(world);
        EXPECT_EQ(world.overlapping_pairs(), expected) << "layout " << layout;
        EXPECT_EQ(world.contacts().pairs, expected.size());
        found += expected.size();
    }
    EXPECT_GT(found, 5000u);  // otherwise the comparison would mean little
}

TEST(ContactSearch, ACellHoldsAnyNumberOfDiscs) {
    TaskPool pool(2);
    World world({}, pool);
    Random random(3);
    for (int i = 0; i < 300; ++i) world.add({random.between(50.0, 50.9), random.between(50.0, 50.9)});
    const Pairs expected = all_overlaps(world);
    EXPECT_GT(expected.size(), 40000u);
    EXPECT_EQ(world.overlapping_pairs(), expected);
}

TEST(CellGrid, OrderIsByCellAndNumberForAnyNumberOfThreads) {
    Random random(11);
    std::vector<Vec2> points;
    std::vector<std::uint32_t> numbers;
    for (std::uint32_t i = 0; i < 20000; ++i) {
        points.push_back({random.between(0, 60), random.between(0, 60)});
        numbers.push_back(19999 - i);
    }
    TaskPool one(1);
    CellGrid reference;
    reference.sort(one, points, numbers, 60, 60, 1);
    for (const unsigned threads : {2u, 7u}) {
        TaskPool pool(threads);
        CellGrid grid;
        for (int again = 0; again < 3; ++again) {
            grid.sort(pool, points, numbers, 60, 60, 1);
            EXPECT_EQ(grid.order(), reference.order());
        }
    }
}

TEST(CellGrid, AHugeEmptyBoxNeedsLittleMemory) {
    TaskPool pool(2);
    CellGrid grid;
    const std::vector<Vec2> points = {{5, 5}, {5.5, 5}, {9e8, 9e8}};
    grid.sort(pool, points, {0, 1, 2}, 1e9, 1e9, 1);
    EXPECT_LE(grid.cells(), 4u * points.size() + 1024u);

    Settings s;
    s.width = s.height = 1e9;
    World world(s, pool);
    world.add({5, 5});
    world.add({5.5, 5});
    world.add({9e8, 9e8});
    world.advance_frame();
    EXPECT_EQ(world.overlapping_pairs(), (Pairs{{0, 1}}));
}

}  // namespace
