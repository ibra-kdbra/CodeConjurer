#include <gtest/gtest.h>

#include <cmath>
#include <limits>
#include <stdexcept>
#include <vector>

#include "verlet/world.hpp"

using namespace verlet;

namespace {

constexpr double nan = std::numeric_limits<double>::quiet_NaN();
constexpr double infinity = std::numeric_limits<double>::infinity();

Settings tall_box() {
    Settings s;
    s.width = 10;
    s.height = 1000;
    s.gravity = {0, 20};
    return s;
}

TEST(FreeFall, FollowsTheLawForAnyNumberOfSteps) {
    TaskPool pool(1);
    for (const int steps : {1, 8, 32}) {
        Settings s = tall_box();
        s.steps_per_frame = steps;
        World world(s, pool);
        world.add({5, 1});
        for (int frame = 0; frame < 240; ++frame) world.advance_frame();
        EXPECT_NEAR(world.seconds(), 4.0, 1e-12);
        EXPECT_NEAR(world.position(0).y - 1, 160.0, 0.16) << steps << " steps";
        EXPECT_NEAR(world.position(0).y - 1, 160.0, 1e-8) << "exact for constant gravity, apart from rounding";
        EXPECT_NEAR(world.velocity(0).y, 80.0, 1e-9);
        EXPECT_EQ(world.position(0).x, 5.0);
    }
}

TEST(FreeFall, DragDoesNotDependOnTheSteps) {
    TaskPool pool(1);
    for (const double drag : {0.05, 0.5, 3.0}) {
        const double t = 4.0;
        // Solution of dv/dt = g - c v from rest.
        const double speed = 20 / drag * (1 - std::exp(-drag * t));
        const double fallen = 20 / drag * (t - (1 - std::exp(-drag * t)) / drag);
        for (const int steps : {1, 8, 32}) {
            Settings s = tall_box();
            s.drag = drag;
            s.steps_per_frame = steps;
            World world(s, pool);
            world.add({5, 1});
            for (int frame = 0; frame < 240; ++frame) world.advance_frame();
            EXPECT_NEAR(world.position(0).y - 1, fallen, 0.01 * fallen) << "drag " << drag << ", " << steps << " steps";
            EXPECT_NEAR(world.velocity(0).y, speed, 1e-9 * speed) << "the speed is exact";
        }
    }
}

TEST(FreeFall, StrongestDragStaysFinite) {
    TaskPool pool(1);
    Settings s = tall_box();
    s.drag = 1000;
    s.frame_seconds = 1;
    s.steps_per_frame = 1;
    World world(s, pool);
    world.add({5, 1}, {30, 0});
    for (int i = 0; i < 5; ++i) world.advance_frame();
    EXPECT_NEAR(world.velocity(0).y, 0.02, 1e-9);
    EXPECT_NEAR(world.velocity(0).x, 0.0, 1e-9);
}

TEST(StartVelocity, IsNotChangedByTheStepLength) {
    TaskPool pool(1);
    for (const int steps : {1, 8}) {
        Settings s;
        s.gravity = {0, 0};
        s.steps_per_frame = steps;
        World world(s, pool);
        world.add({50, 50}, {12, -7});
        EXPECT_EQ(world.velocity(0), (Vec2{12, -7}));
        world.advance_frame();
        EXPECT_NEAR(world.position(0).x - 50, 12.0 / 60, 1e-9 * 12 / 60);
        EXPECT_NEAR(world.position(0).y - 50, -7.0 / 60, 1e-9 * 7 / 60);
        EXPECT_EQ(world.velocity(0), (Vec2{12, -7})) << "untouched discs keep their speed to the last bit";
    }
}

TEST(Walls, ADiscTouchesWhenItsCentreIsOneRadiusAway) {
    TaskPool pool(1);
    Settings s;
    s.width = 20.5;  // not a whole number
    s.height = 10.25;
    for (const Vec2 gravity : {Vec2{0, 10}, Vec2{0, -10}, Vec2{10, 0}, Vec2{-10, 0}}) {
        s.gravity = gravity;
        World world(s, pool);
        world.add({7, 4});
        for (int frame = 0; frame < 300; ++frame) world.advance_frame();
        const Vec2 p = world.position(0);
        if (gravity.y > 0) { EXPECT_EQ(p.y, 9.75); }
        if (gravity.y < 0) { EXPECT_EQ(p.y, 0.5); }
        if (gravity.x > 0) { EXPECT_EQ(p.x, 20.0); }
        if (gravity.x < 0) { EXPECT_EQ(p.x, 0.5); }
        EXPECT_LT(world.max_disc_speed(), 0.05);
        EXPECT_NEAR(world.energy().potential, 0.0, 1e-12);
    }
}

TEST(Walls, NeverAddEnergy) {
    TaskPool pool(1);
    for (const double restitution : {0.0, 0.5, 1.0}) {
        Settings s;
        s.width = 20;
        s.height = 20;
        s.restitution = restitution;
        World world(s, pool);
        world.add({10, 3}, {37, 0});
        double lowest = world.energy().total();
        const double start = lowest;
        for (int frame = 0; frame < 1200; ++frame) {
            world.advance_frame();
            const double now = world.energy().total();
            ASSERT_LE(now, lowest + 0.005 * start) << "restitution " << restitution << ", frame " << frame;
            lowest = std::min(lowest, now);
        }
        if (restitution == 1.0) {
            EXPECT_GT(lowest, 0.95 * start);
        }
        if (restitution == 0.0) {
            EXPECT_LT(lowest, 0.01 * start);
        }
    }
}

TEST(Walls, ABallBouncesToTheSameHeightWithRestitutionOne) {
    TaskPool pool(1);
    for (const Vec2 gravity : {Vec2{0, 10}, Vec2{0, -10}, Vec2{-7, 3}}) {
        Settings s;
        s.width = s.height = 20;
        s.gravity = gravity;
        s.restitution = 1;
        World world(s, pool);
        world.add({10, 10}, {3, 0});
        const double start = world.energy().total();
        for (int frame = 0; frame < 3600; ++frame) world.advance_frame();
        EXPECT_NEAR(world.energy().total(), start, 1e-9 * start) << gravity.x << ", " << gravity.y;
    }
}

TEST(Input, SettingsOutsideTheirRangeAreRefused) {
    TaskPool pool(1);
    const auto refused = [&](auto change) {
        Settings s;
        change(s);
        EXPECT_THROW(World(s, pool), std::invalid_argument);
    };
    for (const double bad : {0.0, -1.0, nan, infinity}) {
        refused([&](Settings& s) { s.width = bad; });
        refused([&](Settings& s) { s.height = bad; });
        refused([&](Settings& s) { s.radius = bad; });
        refused([&](Settings& s) { s.frame_seconds = bad; });
        refused([&](Settings& s) { s.separation_speed = bad; });
    }
    for (const double bad : {-0.1, nan, infinity}) {
        refused([&](Settings& s) { s.drag = bad; });
        refused([&](Settings& s) { s.restitution = bad; });
    }
    for (const double bad : {nan, infinity, -infinity}) {
        refused([&](Settings& s) { s.gravity.x = bad; });
        refused([&](Settings& s) { s.gravity.y = bad; });
    }
    refused([](Settings& s) { s.restitution = 1.1; });
    refused([](Settings& s) { s.width = 0.99; });  // smaller than one disc
    refused([](Settings& s) { s.steps_per_frame = 0; });
    refused([](Settings& s) { s.steps_per_frame = -3; });
    refused([](Settings& s) { s.steps_per_frame = 1001; });
    refused([](Settings& s) { s.iterations = 0; });
    refused([](Settings& s) { s.iterations = 101; });
    refused([](Settings& s) { s.max_iterations = 2; });  // less than iterations
    refused([](Settings& s) { s.max_iterations = 101; });
    EXPECT_NO_THROW(World(Settings{}, pool));
}

TEST(Input, ABadDiscChangesNothing) {
    TaskPool pool(1);
    World world({}, pool);  // 100 x 100, radius 0.5
    world.add({50, 50}, {1, 2});
    const std::uint64_t before = world.checksum();
    for (const Vec2 bad : {Vec2{nan, 20}, Vec2{20, nan}, Vec2{infinity, 20}, Vec2{20, -infinity}, Vec2{0.4, 20},
                           Vec2{20, 99.6}, Vec2{-5, 20}, Vec2{1e300, 20}}) {
        EXPECT_THROW(world.add(bad), std::invalid_argument);
        EXPECT_THROW(world.add({{{10, 10}, {0, 0}}, {bad, {0, 0}}}), std::invalid_argument);
    }
    for (const Vec2 bad : {Vec2{nan, 0}, Vec2{0, infinity}, Vec2{2e6, 0}}) {
        EXPECT_THROW(world.add({20, 20}, bad), std::invalid_argument);
    }
    EXPECT_EQ(world.size(), 1u);
    EXPECT_EQ(world.checksum(), before);
    EXPECT_THROW(world.position(1), std::out_of_range);
    EXPECT_THROW(world.velocity(1), std::out_of_range);
}

TEST(Input, AddReportsACrowdedBox) {
    TaskPool pool(1);
    Settings s;
    s.width = 10;
    s.height = 10;
    World world(s, pool);
    int added = 0;
    while (!world.add({5, 5}).crowded) ++added;
    // 0.85 * 100 / (pi / 4) = 108.2
    EXPECT_EQ(added, 108);
}

TEST(World, AnEmptyWorldIsFine) {
    TaskPool pool(2);
    World world({}, pool);
    world.advance_frame();
    EXPECT_EQ(world.size(), 0u);
    EXPECT_EQ(world.energy().total(), 0.0);
    EXPECT_EQ(world.rms_speed(), 0.0);
    EXPECT_EQ(world.contacts().pairs, 0u);
    EXPECT_EQ(world.checksum(), 0xCBF29CE484222325u) << "the start value of FNV-1a";
}

}  // namespace
