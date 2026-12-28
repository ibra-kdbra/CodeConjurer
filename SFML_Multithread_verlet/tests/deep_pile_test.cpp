#include <gtest/gtest.h>

#include "verlet/scene.hpp"

using namespace verlet;

namespace {

#ifdef VERLET_SANITIZED
// Sanitizers are slow. A small block needs a lower box, or it would still be falling when the test looks.
constexpr int discs = 1500;
constexpr double height = 80;
#else
constexpr int discs = 12000;
constexpr double height = 300;
#endif

TEST(DeepPile, StaysTight) {
    TaskPool pool(2);
    SceneOptions options = scene_defaults(SceneKind::block);
    options.settings.width = 60;
    options.settings.height = height;
    options.discs = discs;
    Scene scene(options, pool);
    for (int frame = 0; frame < 600; ++frame) scene.advance_frame();
    EXPECT_LE(scene.world().contacts().max_overlap, 0.05);
    EXPECT_LE(scene.world().contacts().mean_overlap, 0.01);
    EXPECT_LE(scene.world().rms_speed(), 2.0) << "10 s after the start it still moves a little";
}

}  // namespace
