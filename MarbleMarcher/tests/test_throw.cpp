// Marbles thrown at every level at random. They must never get into the solid. The depth is measured with a complete
// search for the surface, not with the quick one that the game uses.
//
// The number of marbles per level can be chosen with the variable MARBLE_THROWS.
#include <gtest/gtest.h>

#include <cstdlib>

#include "core/camera.hpp"
#include "core/lines.hpp"
#include "core/run.hpp"
#include "shapes.hpp"

namespace marble {
namespace {

using testing_shapes::Dice;

int throwsPerLevel() {
    const char* text = std::getenv("MARBLE_THROWS");
    const auto count = text != nullptr ? readWhole(text) : std::nullopt;
    return count && *count > 0 && *count <= 100000 ? static_cast<int>(*count) : 16;
}

class Throw : public ::testing::TestWithParam<std::size_t> {};

TEST_P(Throw, NoMarbleGetsIntoTheSolid) {
    const Level& level = allLevels()[GetParam()];
    const real r = level.radius;
    const real allowed = level.shape.moves() ? 0.1 : 0.05;  // between walls that move towards each other it is deeper
    Dice dice(900 + static_cast<std::uint32_t>(GetParam()));
    marble::Run run(level);
    run.change(level, Feel{}, false, false);
    real deepest = 0;
    std::int64_t touches = 0, crushed = 0;
    for (int n = 0; n < throwsPerLevel(); ++n) {
        // A free place somewhere over or in the landscape.
        Marble marble;
        marble.north = level.startNorth();
        const Landscape first = level.shape.at(0);
        for (int i = 0; i < 10000; ++i) {
            marble.at = dice.whole(2) == 0 ? level.start + dice.inCube(12 * r) : dice.inCube(landscapeReach(level));
            if (first.landscapeDistance(marble.at) > r && !level.lost(marble.at)) break;
        }
        marble.speed = dice.direction() * dice.between(0, 60) * r;
        run.jumpTo(marble, 0);
        Steering steering;
        for (int step = 0; step < 600 && run.state() == marble::Run::State::rolling; ++step) {
            if (step % 20 == 0) steering = {static_cast<std::uint8_t>(dice.whole(16)), static_cast<std::uint16_t>(dice.whole(65536))};
            run.step(steering);
            const vec3& at = run.marble().at;
            ASSERT_TRUE(finite(at) && finite(run.marble().speed)) << level.name << " marble " << n << " step " << step;
            if (run.state() == marble::Run::State::crushed) ++crushed;
            if (run.state() != marble::Run::State::rolling || run.solid().clearance(at) >= 0.95 * r) continue;
            ++touches;
            // Most contacts are clear at once; the complete search is slow and needed for the others only.
            Touch touch = nearestTouch(run.solid(), at, 0.95 * r, 0.01 * r, 0.01 * r, 10'000'000);
            ASSERT_TRUE(touch.certain);
            if (touch.found) {
                // A search takes places for solid that are very near to it. In a moving landscape that can be stone that
                // comes out from behind a mirror plane only in the next step, so a finer search has the last word.
                touch = nearestTouch(run.solid(), at, 0.96 * r, 0.001 * r, 0.001 * r, 100'000'000);
                ASSERT_TRUE(touch.certain);
            }
            if (touch.found) deepest = max(deepest, r - touch.distance);
            ASSERT_LE(deepest, allowed * r * 1.0001) << level.name << " marble " << n << " step " << step;
        }
    }
    if (!level.shape.moves()) {
        EXPECT_EQ(crushed, 0) << level.name;
    }
    RecordProperty("deepest", std::to_string(deepest / r));
    RecordProperty("searched", std::to_string(touches));
}

INSTANTIATE_TEST_SUITE_P(All, Throw, ::testing::Range<std::size_t>(0, allLevels().size()),
                         [](const auto& info) { return "Level" + std::to_string(info.param + 1); });

}  // namespace
}  // namespace marble
