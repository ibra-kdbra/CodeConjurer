// The patterns of stone, sand, grass and snow, and the marble that rolls in the picture.
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "core/camera.hpp"
#include "core/rolled.hpp"
#include "core/tracer.hpp"
#include "level_texts.hpp"
#include "shapes.hpp"

namespace marble {
namespace {

using testing_shapes::Dice;

vec3 somewhere(Dice& dice, real size) { return {dice.between(-size, size), dice.between(-size, size), dice.between(-size, size)}; }

Scene sceneWith(const std::string& more) {
    const Level level = readLevel(testing_levels::plainText + more);
    return sceneOf(level, level.shape.at(0));
}

// The slope of a pattern makes its light and shadow, so it has to fit the pattern.
TEST(Patterns, SlopesFitTheHeights) {
    const Scene scene;
    Dice dice(3);
    const real h = 1e-5;
    const vec3 steps[3] = {{h, 0, 0}, {0, h, 0}, {0, 0, h}};
    for (int i = 0; i < 3000; ++i) {
        const vec3 p = somewhere(dice, 500);
        const vec4 hill = scene.hills(p), valley = scene.broken(p);
        ASSERT_GE(hill.w, 0);
        ASSERT_LE(hill.w, 1);
        const vec3 hillSlope = scene.slopeOf(hill), valleySlope = scene.slopeOf(valley);
        for (int axis = 0; axis < 3; ++axis) {
            const vec3 unit = steps[axis] / h;
            ASSERT_NEAR((scene.hills(p + steps[axis]).w - scene.hills(p - steps[axis]).w) / (2 * h), dot(hillSlope, unit), 1e-3);
            if (valley.w > 1e-3) {
                ASSERT_NEAR((scene.broken(p + steps[axis]).w - scene.broken(p - steps[axis]).w) / (2 * h), dot(valleySlope, unit), 1e-3);
            }
        }
    }
}

TEST(Patterns, AreRandomEverywhere) {
    const Scene scene;
    const int slots = 16;
    int count[slots] = {};
    double sum = 0, together = 0;
    int n = 0;
    for (int x = -20; x < 20; ++x) {
        for (int y = -20; y < 20; ++y) {
            for (int z = -20; z < 20; ++z) {
                const real value = scene.chance(x, y, z);
                ASSERT_GE(value, 0);
                ASSERT_LT(value, 1);
                ++count[static_cast<int>(value * slots)];
                sum += value;
                together += (value - 0.5) * (scene.chance(x + 1, y, z) - 0.5);
                ++n;
            }
        }
    }
    EXPECT_NEAR(sum / n, 0.5, 0.01);
    EXPECT_NEAR(together / n * 12, 0, 0.02);  // neighbours have nothing to do with each other
    for (const int each : count) EXPECT_NEAR(each * slots / static_cast<double>(n), 1, 0.08);
}

TEST(Patterns, FadeBeforeTheyAreSmallerThanTwoPoints) {
    Scene scene;
    scene.patterns = 1;
    EXPECT_EQ(scene.visible(1, 0.1), 1);
    EXPECT_EQ(scene.visible(1, 0.5), 0);
    for (real width = 0.1; width < 0.5; width += 0.01) EXPECT_GE(scene.visible(1, width), scene.visible(1, width + 0.01));
    scene.patterns = 0;
    EXPECT_EQ(scene.visible(1, 0.001), 0);
}

// The spread of the brightness of a material on level ground.
double contrast(const Scene& scene, real width) {
    Dice dice(5);
    double sum = 0, squares = 0;
    const int n = 4000;
    for (int i = 0; i < n; ++i) {
        const vec3 at = somewhere(dice, 40 * scene.flagUnit);
        const vec3 colour = scene.materialAt({at.x, 0, at.z}, {0, 1, 0}, {0, 1, 0}, {0.4, 0.4, 0.4}, width).colour;
        const double grey = (colour.x + colour.y + colour.z) / 3;
        sum += grey;
        squares += grey * grey;
    }
    const double middle = sum / n;
    return std::sqrt(std::max(0.0, squares / n - middle * middle)) / middle;
}

TEST(Materials, HaveFineDetailNearbyAndNoneWhenSwitchedOff) {
    for (const char* ground : {"stone", "sand", "grass", "snow"}) {
        Scene scene = sceneWith(std::string("ground = ") + ground + "\n");
        const double near = contrast(scene, 0.002 * scene.flagUnit), far = contrast(scene, 5 * scene.flagUnit);
        EXPECT_GT(near, 0.03) << ground;
        EXPECT_LT(far, near) << ground;
        scene.patterns = 0;
        EXPECT_LT(contrast(scene, 0.002 * scene.flagUnit), 1e-6) << ground;
    }
}

TEST(Materials, CoverTheGroundAndNotTheWalls) {
    const std::string blue = "ground_colour = 0.1 0.2 0.9\n", red = "ground_colour = 0.9 0.2 0.1\n";
    for (const char* ground : {"sand", "grass", "snow"}) {
        const std::string kind = std::string("ground = ") + ground + "\n";
        const Scene one = sceneWith(kind + blue), other = sceneWith(kind + red);
        Dice dice(8);
        vec3 sum{0, 0, 0};
        for (int i = 0; i < 500; ++i) {
            const vec3 p = somewhere(dice, 2);
            const vec3 grey{0.5, 0.5, 0.5};
            const auto seen = [&](const Scene& scene, const vec3& normal) {
                return scene.materialAt(p, normal, {0, 1, 0}, grey, 0.01 * scene.flagUnit).colour;
            };
            ASSERT_EQ(length(seen(one, {1, 0, 0}) - seen(other, {1, 0, 0})), 0) << ground;   // a wall
            ASSERT_EQ(length(seen(one, {0, -1, 0}) - seen(other, {0, -1, 0})), 0) << ground;  // a ceiling
            sum = sum + seen(one, {0, 1, 0});
        }
        EXPECT_GT(sum.z, 2 * sum.x) << ground;
        EXPECT_GT(sum.z, 1.5 * sum.y) << ground;
    }
}

// Otherwise the ground would seem to slip away under the marble.
TEST(Materials, MoveWithAMovingLandscape) {
    const Level level = testing_levels::moving();
    const Scene before = sceneOf(level, level.shape.at(0)), later = sceneOf(level, level.shape.at(24));
    ASSERT_GT(before.carriedRounds, 0);
    const vec3 change = later.shift - before.shift;
    ASSERT_GT(length(change), 0.05);
    Dice dice(4);
    int compared = 0;
    for (int i = 0; i < 2000; ++i) {
        const vec3 p = somewhere(dice, 2);
        const Scene::Place place = before.placeOf(p);
        // The way of the landscape, turned back from the folded space.
        const vec3 moved = p - vec3(dot(place.axisX, change), dot(place.axisY, change), dot(place.axisZ, change)) * before.shrink;
        const Scene::Place afterwards = later.placeOf(moved);
        // Only places that stay on their side of the mirrors move like this.
        if (length(place.axisX - afterwards.axisX) + length(place.axisY - afterwards.axisY) + length(place.axisZ - afterwards.axisZ) > 1e-9) continue;
        ++compared;
        ASSERT_LT(length(place.at - afterwards.at), 1e-9);
        ASSERT_GT(length(place.at - before.placeOf(moved).at), 0.1);
    }
    EXPECT_GT(compared, 100);
}

TEST(Materials, TheAxesOfAPlaceTurnSlopesBack) {
    Dice dice(6);
    int compared = 0;
    for (const Level& level : allLevels()) {
        if (!level.shape.moves()) continue;
        const Scene scene = sceneOf(level, level.shape.at(80));
        const real h = 1e-7;
        for (int i = 0; i < 200; ++i) {
            const vec3 p = somewhere(dice, 2);
            const Scene::Place place = scene.placeOf(p);
            const vec3 steps[3] = {{h, 0, 0}, {0, h, 0}, {0, 0, h}}, axes[3] = {place.axisX, place.axisY, place.axisZ};
            for (int axis = 0; axis < 3; ++axis) {
                EXPECT_NEAR(length(axes[axis]), 1, 1e-9);
                const vec3 measured = (scene.placeOf(p + steps[axis]).at - scene.placeOf(p - steps[axis]).at) * (scene.flagUnit / (2 * h));
                compared += length(measured - axes[axis]) < 1e-4;
            }
            compared -= 3;
        }
    }
    EXPECT_GE(compared, -20);  // only a few places are at a mirror
}

TEST(Rolled, RollsWithoutSlipping) {
    const vec3 up{0, 1, 0};
    const real radius = 0.03, step = 1e-4 * radius;
    Dice dice(9);
    Rolled rolled;
    for (int i = 0; i < 500; ++i) {
        const real angle = dice.between(0, 6.283185307179586);
        const vec3 way = vec3(std::cos(angle), 0, std::sin(angle)) * step;
        // The point of the marble that touches the ground stays where it is while the centre moves on.
        const vec3 below = up * -radius;
        const vec3 mark{dot(rolled.x, below), dot(rolled.y, below), dot(rolled.z, below)};
        rolled.roll(way, up, radius);
        const vec3 after = rolled.x * mark.x + rolled.y * mark.y + rolled.z * mark.z;
        ASSERT_LT(length(way + after - below), 1e-3 * step);
    }
}

TEST(Rolled, IsTheSameAgainAfterOneTurn) {
    Rolled rolled;
    const int steps = 1000;
    const real around = 2 * 3.14159265358979323846 * 0.05;
    for (int i = 0; i < steps; ++i) rolled.roll({around / steps, 0.01, 0}, {0, 1, 0}, 0.05);  // going up does not roll
    EXPECT_LT(length(rolled.x - vec3(1, 0, 0)), 1e-9);
    EXPECT_LT(length(rolled.y - vec3(0, 1, 0)), 1e-9);
    const Rolled before = rolled;
    rolled.roll({0, 0, 0}, {0, 1, 0}, 0.05);
    rolled.roll({0, 1, 0}, {0, 1, 0}, 0.05);
    EXPECT_EQ(length(rolled.x - before.x), 0);
}

TEST(Rolled, StaysAtRightAnglesForever) {
    Rolled rolled;
    Dice dice(2);
    for (int i = 0; i < 100'000; ++i) rolled.roll(somewhere(dice, 0.1), normalize(somewhere(dice, 1) + vec3(0, 2, 0)), 0.05);
    EXPECT_NEAR(length(rolled.x), 1, 1e-12);
    EXPECT_NEAR(length(rolled.y), 1, 1e-12);
    EXPECT_NEAR(dot(rolled.x, rolled.y), 0, 1e-12);
    EXPECT_LT(length(cross(rolled.x, rolled.y) - rolled.z), 1e-12);
}

Scene viewOf(const Level& level, int width, int height) {
    const Landscape land = level.shape.at(0);
    Scene scene = sceneOf(level, land);
    World world;
    world.planet = level.planet;
    Chase chase;
    chase.heading = level.heading / 360;
    aim(scene, chaseView(Solid(land), level.start, level.radius, upAt(world, level.start), level.startNorth(), chase), width, height);
    return scene;
}

double difference(const Picture& a, const Picture& b) {
    double sum = 0;
    for (std::size_t i = 0; i < a.rgb.size(); ++i) sum += std::abs(static_cast<double>(a.rgb[i]) - b.rgb[i]);
    return sum / static_cast<double>(a.rgb.size());
}

// Many rays for each point are the measure; the smooth picture comes closer to them than one ray for each point.
TEST(Picture, SmoothEdgesAreNearerToManyRays) {
    const int width = 96, height = 54, times = 6;
    for (const std::size_t number : {std::size_t{0}, std::size_t{4}, allLevels().size() - 1}) {
        const Level& level = allLevels()[number];
        Scene scene = viewOf(level, width, height);
        const Picture large = tracePicture(scene, width * times, height * times, 2);
        Picture many{width, height, std::vector<std::uint8_t>(static_cast<std::size_t>(width * height * 3))};
        for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x) {
                for (int part = 0; part < 3; ++part) {
                    int sum = 0;
                    for (int j = 0; j < times; ++j) {
                        for (int i = 0; i < times; ++i) sum += large.at(x * times + i, y * times + j)[part];
                    }
                    many.rgb[static_cast<std::size_t>((y * width + x) * 3 + part)] = static_cast<std::uint8_t>(sum / (times * times));
                }
            }
        }
        const Picture smooth = smoothPicture(scene, width, height, 2);
        EXPECT_LT(difference(smooth, many), 0.75 * difference(tracePicture(scene, width, height, 2), many)) << level.name;
        EXPECT_EQ(smooth.rgb, smoothPicture(scene, width, height, 1).rgb);
    }
}

}  // namespace
}  // namespace marble
