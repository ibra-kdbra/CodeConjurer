#include <gtest/gtest.h>

#include <algorithm>
#include <sstream>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "verlet/random.hpp"
#include "verlet/scene.hpp"

using namespace verlet;

namespace {

#ifdef VERLET_SANITIZED
constexpr int frames = 20;
#else
constexpr int frames = 60;
#endif

/// Rain, so that discs are added during the run, into a box that already holds a heap with strong overlaps.
std::uint64_t checksum_after(unsigned threads, double width, double height, double restitution) {
    TaskPool pool(threads);
    SceneOptions options = scene_defaults(SceneKind::rain);
    options.settings.width = width;
    options.settings.height = height;
    options.settings.restitution = restitution;
    options.settings.drag = 0.1;
    options.discs = static_cast<std::size_t>(width * height * 0.5);
    Scene scene(options, pool);
    Random random(77);
    for (int i = 0; i < static_cast<int>(width * height / 4); ++i) {
        scene.world().add({random.between(0.5, width - 0.5), random.between(0.5, height - 0.5)});
    }
    for (int frame = 0; frame < frames; ++frame) scene.advance_frame();
    return scene.world().checksum();
}

class SameBits : public testing::TestWithParam<std::pair<double, double>> {};

TEST_P(SameBits, ForAnyNumberOfThreads) {
    const auto [width, height] = GetParam();
    for (const double restitution : {0.0, 0.5}) {
        const std::uint64_t expected = checksum_after(1, width, height, restitution);
        for (const unsigned threads : {1u, 2u, 3u, 4u, 7u, 16u}) {
            const int runs = threads == 1 || restitution > 0 ? 1 : 3;
            for (int run = 0; run < runs; ++run) {
                EXPECT_EQ(checksum_after(threads, width, height, restitution), expected)
                    << threads << " threads, run " << run << ", restitution " << restitution;
            }
        }
    }
}

INSTANTIATE_TEST_SUITE_P(Boxes, SameBits,
                         testing::Values(std::pair{100.0, 100.0}, std::pair{30.0, 60.0}, std::pair{7.5, 200.0},
                                         std::pair{200.0, 7.5}),
                         [](const auto& info) {
                             std::ostringstream text;
                             text << info.param.first << 'x' << info.param.second;
                             std::string name = text.str();
                             std::replace(name.begin(), name.end(), '.', '_');
                             return name;
                         });

TEST(SameBitsAlways, TwoWorldsAtTheSameTimeDoNotDisturbEachOther) {
    const std::uint64_t expected = checksum_after(1, 40, 40, 0.0);
    std::uint64_t results[2] = {};
    std::thread first([&] { results[0] = checksum_after(2, 40, 40, 0.0); });
    std::thread second([&] { results[1] = checksum_after(3, 40, 40, 0.0); });
    first.join();
    second.join();
    EXPECT_EQ(results[0], expected);
    EXPECT_EQ(results[1], expected);
}

}  // namespace
