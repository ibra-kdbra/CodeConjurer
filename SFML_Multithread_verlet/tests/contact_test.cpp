#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <vector>

#include "printing.hpp"
#include "verlet/random.hpp"
#include "verlet/scene.hpp"
#include "verlet/world.hpp"

using namespace verlet;

namespace {

#ifdef VERLET_SANITIZED
constexpr int part = 4;  // a quarter of the discs or of the time, sanitizers are slow
#else
constexpr int part = 1;
#endif

Vec2 momentum(const World& world) {
    Vec2 sum;
    for (World::Id id = 0; id < world.size(); ++id) sum = sum + world.velocity(id);
    return sum;
}

void expect_inside(const World& world) {
    const Settings& s = world.settings();
    for (World::Id id = 0; id < world.size(); ++id) {
        const Vec2 p = world.position(id);
        ASSERT_TRUE(p.x >= s.radius && p.x <= s.width - s.radius && p.y >= s.radius && p.y <= s.height - s.radius)
            << "disc " << id << " at " << p.x << ", " << p.y;
    }
}

Settings weightless() {
    Settings s;
    s.gravity = {0, 0};
    return s;
}

TEST(Contacts, AHitKeepsTheMomentum) {
    TaskPool pool(1);
    for (const double restitution : {0.0, 0.7, 1.0}) {
        Settings s = weightless();
        s.restitution = restitution;
        // Head-on, and then slightly off centre.
        for (const double beside : {0.0, 0.3}) {
            World world(s, pool);
            world.add({45, 50}, {10, 0});
            world.add({55, 50 + beside}, {-4, 0});
            for (int frame = 0; frame < 120; ++frame) world.advance_frame();
            const Vec2 after = momentum(world);
            EXPECT_NEAR(after.x, 6.0, 1e-9 * 10);
            EXPECT_NEAR(after.y, 0.0, 1e-9 * 10);
            EXPECT_LT(world.contacts().max_overlap, 1e-9);
            const Vec2 way = world.position(1) - world.position(0);
            const double parting = dot(world.velocity(1) - world.velocity(0), way) / std::sqrt(dot(way, way));
            if (beside == 0.0) {
                EXPECT_NEAR(parting, 14 * restitution, 0.02);
            } else {
                EXPECT_GE(parting, -1e-9) << "still flying into each other";
            }
        }
    }
}

TEST(Contacts, ACrowdPushesItselfApartCalmly) {
    TaskPool pool(1);
    for (const int discs : {12, 100}) {
        for (std::uint64_t seed = 1; seed <= 10; ++seed) {
            Settings s = weightless();
            World world(s, pool);
            Random random(seed);
            for (int i = 0; i < discs; ++i) world.add({50 + random.between(0, 0.6), 50 + random.between(0, 0.6)});
            double fastest = 0.0;
            for (int frame = 0; frame < 300; ++frame) {
                world.advance_frame();
                fastest = std::max(fastest, world.max_disc_speed());
            }
            EXPECT_LE(fastest, Settings::pushed_speed_factor * s.separation_speed) << discs << " discs, seed " << seed;
            EXPECT_LE(world.contacts().max_overlap, 0.01) << discs << " discs, seed " << seed;
        }
    }
}

TEST(Contacts, DiscsAtOnePointSeparate) {
    TaskPool pool(1);
    for (const int discs : {2, 3}) {
        World world(weightless(), pool);
        for (int i = 0; i < discs; ++i) world.add({50, 50});
        for (int frame = 0; frame < 60; ++frame) world.advance_frame();
        EXPECT_LT(world.contacts().max_overlap, 1e-6) << discs << " discs";
    }
    // Two at the same point and one very close to it, this time falling to the floor.
    World world({}, pool);
    world.add({50, 50});
    world.add({50, 50});
    world.add({50.005, 50});
    for (int frame = 0; frame < 600; ++frame) world.advance_frame();
    EXPECT_LT(world.contacts().max_overlap, 0.01);
}

TEST(Contacts, AHundredDiscsInOneCellAllSeparate) {
    TaskPool pool(1);
    World world(weightless(), pool);
    Random random(9);
    for (int i = 0; i < 100; ++i) world.add({50 + random.between(0, 0.9), 50 + random.between(0, 0.9)});
    for (int frame = 0; frame < 600; ++frame) world.advance_frame();
    EXPECT_LE(world.contacts().max_overlap, 0.05);
}

TEST(Contacts, SettledPileIsCalmAndTight) {
    TaskPool pool(2);
    SceneOptions options = scene_defaults(SceneKind::rain);
    options.settings.width = options.settings.height = 100;
    options.discs = 3000 / part;
    Scene scene(options, pool);
    int frames = 0;
    for (; !scene.complete(); ++frames) {
        ASSERT_LT(frames, 5000);
        scene.advance_frame();
    }
    for (int frame = 0; frame < 900; ++frame) scene.advance_frame();
    const ContactSummary contacts = scene.world().contacts();
    EXPECT_GT(contacts.pairs, options.discs) << "a pile has many touching pairs";
    EXPECT_LE(contacts.max_overlap, 0.05);
    EXPECT_LE(contacts.mean_overlap, 0.01);
    EXPECT_LE(scene.world().rms_speed(), 1.0);
}

TEST(Contacts, AHardImpactDoesNotSquashThePile) {
    // A tall block falls deep under four times the usual gravity. Three iterations alone are not enough for this.
    TaskPool pool(1);
    for (const double restitution : {0.0, 0.05, 0.3, 0.8}) {
        SceneOptions options = scene_defaults(SceneKind::block);
        options.settings.width = 20;
        options.settings.height = 200;
        options.settings.gravity = {0, 40};
        options.settings.restitution = restitution;
        options.discs = 600;
        Scene scene(options, pool);
        for (int frame = 0; frame < 180; ++frame) {
            scene.advance_frame();
            ASSERT_LE(scene.world().contacts().max_overlap, 0.06)
                << "restitution " << restitution << ", frame " << frame;
        }
    }
}

TEST(Contacts, FastDiscsFlyThroughEachOtherAndTheWorldKnows) {
    TaskPool pool(1);
    for (const int steps : {8, 64}) {
        Settings s = weightless();
        s.steps_per_frame = steps;
        World world(s, pool);
        world.add({31.2, 50}, {600, 0});
        world.add({70, 50}, {-600, 0});
        EXPECT_EQ(world.longest_move(), 0.0) << "nothing has moved yet";
        for (int frame = 0; frame < 4; ++frame) world.advance_frame();
        EXPECT_NEAR(world.longest_move(), 600.0 / 60 / steps, 1e-12);
        const bool passed_through = world.position(0).x > world.position(1).x;
        EXPECT_EQ(passed_through, steps == 8);
        EXPECT_EQ(world.longest_move() > World::safe_move, steps == 8);
    }
}

TEST(Contacts, MoreDiscsThanTheBoxCanHold) {
    TaskPool pool(2);
    for (const double restitution : {0.0, 0.5, 1.0}) {
        Settings s;
        s.width = s.height = 30;
        s.restitution = restitution;
        World world(s, pool);
        Random random(1);
        bool crowded = false;
        for (int i = 0; i < 1200; ++i) {
            crowded = world.add({random.between(0.5, 29.5), random.between(0.5, 29.5)}).crowded || crowded;
        }
        EXPECT_TRUE(crowded);
        const double fall = std::sqrt(2 * 10.0 * 30);
        const double limit = Settings::pushed_speed_factor * s.separation_speed + fall;
        for (int frame = 0; frame < 120 / part; ++frame) {
            world.advance_frame();
            // False for NaN as well.
            ASSERT_LE(world.max_disc_speed(), limit) << "restitution " << restitution << ", frame " << frame;
        }
        expect_inside(world);
    }

    SceneOptions options = scene_defaults(SceneKind::rain);
    options.settings.width = options.settings.height = 30;
    options.discs = 1200;
    EXPECT_THROW(Scene(options, pool), std::invalid_argument);
}

TEST(Contacts, SeveralHitsAtOnceKeepTheEnergyWithRestitutionOne) {
    TaskPool pool(1);
    Settings s = weightless();
    s.restitution = 1;
    // One disc flies into a gap between two others and hits both in the same step.
    World world(s, pool);
    world.add({40, 50}, {30, 0});
    world.add({50, 49.45}, {-1, 0});
    world.add({50, 50.55}, {-1, 0});
    const double start = world.energy().total();
    for (int frame = 0; frame < 60; ++frame) world.advance_frame();
    EXPECT_NEAR(world.energy().total(), start, 1e-9 * start);
    EXPECT_NEAR(momentum(world).x, 28.0, 1e-9);
    EXPECT_NEAR(momentum(world).y, 0.0, 1e-9);
    EXPECT_LT(world.velocity(0).x, 5.0);
    EXPECT_GT(world.velocity(1).x, 5.0);
    EXPECT_GT(world.velocity(2).x, 5.0);
}

TEST(Contacts, AGasKeepsItsEnergyWithRestitutionOne) {
    TaskPool pool(2);
    // The second one is so dense that most hits come several at a time.
    for (const std::size_t discs : {std::size_t{400}, std::size_t{1300}}) {
        SceneOptions options = scene_defaults(SceneKind::gas);
        options.settings.width = options.settings.height = 40;
        options.settings.restitution = 1;
        options.discs = discs;
        Scene scene(options, pool);
        const double start = scene.world().energy().total();
        for (int frame = 0; frame < 300 / part; ++frame) scene.advance_frame();
        EXPECT_NEAR(scene.world().energy().total(), start, 1e-9 * start) << discs << " discs";
        // Hits have mixed the speeds until they follow the law of Maxwell: in two dimensions the mean of v^4 is then
        // twice the square of the mean of v^2. At the start it is 1.4 times.
        double second = 0.0;
        double fourth = 0.0;
        for (World::Id id = 0; id < discs; ++id) {
            const double square = dot(scene.world().velocity(id), scene.world().velocity(id));
            second += square / static_cast<double>(discs);
            fourth += square * square / static_cast<double>(discs);
        }
        EXPECT_NEAR(fourth / (second * second), 2.0, 0.3) << discs << " discs";
    }
}

class SceneEnergy : public testing::TestWithParam<SceneKind> {};

TEST_P(SceneEnergy, NeverRises) {
    TaskPool pool(2);
    for (const double restitution : {0.0, 0.8, 1.0}) {
        SceneOptions options = scene_defaults(GetParam());
        options.settings.width = options.settings.height = 60;
        options.settings.restitution = restitution;
        options.discs = 900 / part;
        Scene scene(options, pool);
        const double start = scene.world().energy().total();
        double lowest = start;
        for (int frame = 0; frame < 900; ++frame) {
            scene.advance_frame();
            const double now = scene.world().energy().total();
            ASSERT_LE(now, lowest + 0.005 * start) << "restitution " << restitution << ", frame " << frame;
            lowest = std::min(lowest, now);
        }
        if (restitution < 1) {
            EXPECT_LT(lowest, 0.8 * start) << "restitution " << restitution;
        } else {
            EXPECT_GT(lowest, 0.99 * start) << "nothing is lost but by hits too slow to bounce";
        }
    }
}

INSTANTIATE_TEST_SUITE_P(CompleteScenes, SceneEnergy, testing::Values(SceneKind::block, SceneKind::gas),
                         [](const auto& info) { return std::string(name_of(info.param)); });

}  // namespace
