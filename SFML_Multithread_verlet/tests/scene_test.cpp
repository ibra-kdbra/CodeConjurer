#include <gtest/gtest.h>

#include <stdexcept>
#include <string>

#include "printing.hpp"
#include "verlet/scene.hpp"

using namespace verlet;

namespace {

class EveryScene : public testing::TestWithParam<SceneKind> {};

TEST_P(EveryScene, StaysInsideAndBecomesComplete) {
    TaskPool pool(2);
    SceneOptions options = scene_defaults(GetParam());
    options.discs = 600;
    Scene scene(options, pool);
    const Settings& s = scene.world().settings();
    for (int frame = 0; frame < 300; ++frame) {
        scene.advance_frame();
        for (World::Id id = 0; id < scene.world().size(); ++id) {
            const Vec2 p = scene.world().position(id);
            ASSERT_TRUE(p.x >= s.radius && p.x <= s.width - s.radius) << "frame " << frame << ", disc " << id;
            ASSERT_TRUE(p.y >= s.radius && p.y <= s.height - s.radius) << "frame " << frame << ", disc " << id;
        }
    }
    EXPECT_TRUE(scene.complete());
    EXPECT_EQ(scene.world().size(), 600u);
    EXPECT_EQ(scene.frames_done(), 300u);
}

TEST_P(EveryScene, DependsOnTheSeedOnly) {
    TaskPool pool(1);
    const auto run = [&](std::uint64_t seed) {
        SceneOptions options = scene_defaults(GetParam());
        options.discs = 300;
        options.seed = seed;
        Scene scene(options, pool);
        for (int frame = 0; frame < 60; ++frame) scene.advance_frame();
        return scene.world().checksum();
    };
    EXPECT_EQ(run(1), run(1));
    EXPECT_NE(run(1), run(2));
}

TEST_P(EveryScene, RefusesMoreDiscsThanFit) {
    TaskPool pool(1);
    SceneOptions options = scene_defaults(GetParam());
    options.settings.width = 20;
    options.settings.height = 10;
    options.discs = 217;  // 0.85 * 200 / (pi / 4) = 216.4
    EXPECT_THROW(Scene(options, pool), std::invalid_argument);
    options.discs = 0;
    EXPECT_THROW(Scene(options, pool), std::invalid_argument);
    options.discs = World::max_discs + 1;
    EXPECT_THROW(Scene(options, pool), std::invalid_argument);
    options.discs = 150;
    EXPECT_NO_THROW(Scene(options, pool));
}

TEST_P(EveryScene, StartsWithoutOverlap) {
    TaskPool pool(1);
    for (const std::size_t discs : {1u, 7u, 100u, 5000u}) {
        SceneOptions options = scene_defaults(GetParam());
        options.discs = discs;
        const Scene scene(options, pool);
        EXPECT_LT(scene.world().contacts().max_overlap, 1e-9) << discs << " discs";
    }
}

TEST_P(EveryScene, WorksInTheSmallestBox) {
    TaskPool pool(1);
    SceneOptions options = scene_defaults(GetParam());
    options.settings.width = options.settings.height = 1.0;
    options.discs = 1;
    Scene scene(options, pool);
    for (int frame = 0; frame < 60; ++frame) scene.advance_frame();
    EXPECT_EQ(scene.world().size(), 1u);
    EXPECT_EQ(scene.world().position(0), (Vec2{0.5, 0.5}));
}

TEST_P(EveryScene, WorksWithTinyDiscsInAHugeBox) {
    TaskPool pool(1);
    // 2^32 discs fit side by side, so the number of places in the whole box has more than 64 bits.
    for (const double radius : {1e-6, 0.5 / 4096}) {
        SceneOptions options = scene_defaults(GetParam());
        options.settings.width = options.settings.height = 1048576;
        options.settings.radius = radius;
        options.discs = 20;
        Scene scene(options, pool);
        for (int frame = 0; frame < 30; ++frame) scene.advance_frame();
        EXPECT_EQ(scene.world().size(), 20u) << radius;
        EXPECT_LT(scene.world().contacts().max_overlap, 0.05) << radius;
    }
}

TEST_P(EveryScene, WorksWithTheLargestDiscs) {
    TaskPool pool(1);
    SceneOptions options = scene_defaults(GetParam());
    options.settings.width = options.settings.height = 1e9;
    options.settings.radius = 1e6;
    options.discs = 200;
    Scene scene(options, pool);
    for (int frame = 0; frame < 60; ++frame) scene.advance_frame();
    EXPECT_GT(scene.world().size(), 0u);
    EXPECT_LT(scene.world().contacts().max_overlap, 0.05);
    EXPECT_LT(scene.world().max_disc_speed(), 2 * World::max_speed);
}

TEST_P(EveryScene, WorksInNarrowBoxes) {
    TaskPool pool(1);
    for (const Vec2 size : {Vec2{1, 100}, Vec2{1.2, 100}, Vec2{1.6, 100}, Vec2{100, 1}, Vec2{100, 1.5}}) {
        SceneOptions options = scene_defaults(GetParam());
        options.settings.width = size.x;
        options.settings.height = size.y;
        options.discs = 90;
        Scene scene(options, pool);
        EXPECT_LT(scene.world().contacts().max_overlap, 1e-9) << size.x << " x " << size.y;
        for (int frame = 0; frame < 60; ++frame) scene.advance_frame();
        EXPECT_LT(scene.world().contacts().max_overlap, 0.05) << size.x << " x " << size.y;
    }
}

TEST(BlockScene, FillsItsPatternToTheLastPlace) {
    TaskPool pool(1);
    for (const Vec2 size : {Vec2{20, 10}, Vec2{10, 20}, Vec2{1, 30}, Vec2{30, 1}, Vec2{3, 3}, Vec2{1.6, 9}}) {
        SceneOptions options = scene_defaults(SceneKind::block);
        options.settings.width = size.x;
        options.settings.height = size.y;
        std::size_t most = 0;
        for (options.discs = 1;; ++options.discs) {
            try {
                const Scene scene(options, pool);
                EXPECT_LT(scene.world().contacts().max_overlap, 1e-9) << options.discs;
                most = options.discs;
            } catch (const std::invalid_argument& error) {
                EXPECT_NE(std::string(error.what()).find("at most " + std::to_string(most) + " "), std::string::npos)
                    << size.x << " x " << size.y << ", " << options.discs << " discs: " << error.what();
                break;
            }
        }
    }
}

TEST_P(EveryScene, NameLeadsBackToTheScene) {
    EXPECT_EQ(scene_from_name(name_of(GetParam())), GetParam());
    EXPECT_EQ(scene_from_name("snow"), std::nullopt);
}

INSTANTIATE_TEST_SUITE_P(Scenes, EveryScene, testing::ValuesIn(all_scenes),
                         [](const auto& info) { return std::string(name_of(info.param)); });

TEST(Scene, AddingCanBePaused) {
    TaskPool pool(1);
    Scene scene(scene_defaults(SceneKind::jet), pool);
    scene.advance_frame();
    const std::size_t before = scene.world().size();
    EXPECT_GT(before, 0u);
    scene.paused_adding = true;
    for (int i = 0; i < 10; ++i) scene.advance_frame();
    EXPECT_EQ(scene.world().size(), before);
    scene.paused_adding = false;
    scene.advance_frame();
    EXPECT_GT(scene.world().size(), before);
}

}  // namespace
