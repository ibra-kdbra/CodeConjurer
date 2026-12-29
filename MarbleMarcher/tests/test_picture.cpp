// Pictures calculated by the processor. They are the reference for the graphics card.
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>

#include "core/camera.hpp"
#include "core/tracer.hpp"
#include "folder.hpp"
#include "level_texts.hpp"

namespace marble {
namespace {

Scene startScene(const Level& level, int width, int height) {
    const Landscape land = level.shape.at(0);
    Scene scene = sceneOf(level, land);
    World world;
    world.planet = level.planet;
    Chase chase;
    chase.heading = level.heading / 360;
    aim(scene, chaseView(Solid(land), level.start, level.radius, upAt(world, level.start), level.startNorth(), chase), width, height);
    return scene;
}

// Three levels of different kinds.
std::vector<const Level*> someLevels() {
    const auto& all = allLevels();
    return {&all.front(), &all[5], &all[13]};  // all seen from the open
}

vec3 wayThrough(const Scene& scene, int x, int y, int width, int height) {
    const real u = (x + 0.5) / width * 2 - 1;
    const real v = 1 - (y + 0.5) / height * 2;
    return normalize(scene.viewAhead + scene.viewRight * (u * scene.halfWidth) + scene.viewUp * (v * scene.halfHeight));
}

TEST(Picture, ShowsSkyLandscapeAndMarble) {
    const int width = 160, height = 90;
    for (const Level* level : someLevels()) {
        const Scene scene = startScene(*level, width, height);
        const Picture picture = tracePicture(scene, width, height, 2);
        Scene empty = scene;
        empty.marbleShown = 0;
        const Picture without = tracePicture(empty, width, height, 2);
        int sky = 0, solid = 0, changed = 0;
        for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x) {
                const vec3 way = wayThrough(scene, x, y, width, height);
                (scene.travel(scene.eye, way, 0, scene.pointSize * 0.5, 170) < 0 ? sky : solid) += 1;
                int difference = 0;
                for (int part = 0; part < 3; ++part) difference += std::abs(picture.at(x, y)[part] - without.at(x, y)[part]);
                changed += difference > 12;
            }
        }
        EXPECT_GT(solid, width * height / 10) << level->name;
        EXPECT_GT(sky, width * height / 100) << level->name;
        // The marble with its shadow; its disc has a diameter of about a tenth of the picture height or more.
        EXPECT_GT(changed, 40) << level->name;
        EXPECT_LT(changed, width * height / 2) << level->name;
    }
}

TEST(Picture, DoesNotDependOnTheNumberOfThreads) {
    const Scene scene = startScene(allLevels().front(), 80, 45);
    const Picture one = tracePicture(scene, 80, 45, 1);
    EXPECT_EQ(one.rgb, tracePicture(scene, 80, 45, 1).rgb);
    EXPECT_EQ(one.rgb, tracePicture(scene, 80, 45, 3).rgb);
    EXPECT_EQ(one.rgb, tracePicture(scene, 80, 45, 200).rgb);
}

// Looks for the surface along the ray in tiny steps, using only the sign of the distance.
TEST(Picture, NoRayGoesThroughTheSurface) {
    const int width = 160, height = 90;
    for (const Level* level : someLevels()) {
        const Scene scene = startScene(*level, width, height);
        int compared = 0;
        for (int y = 5; y < height; y += 9) {
            for (int x = 4; x < width; x += 9) {
                const vec3 way = wayThrough(scene, x, y, width, height);
                const real found = scene.travel(scene.eye, way, 0, scene.pointSize * 0.5, 170);
                if (found < 0 || found > 60 * level->radius) continue;
                const real fine = 0.004 * level->radius;
                for (real t = 0; t + fine < found; t += fine) {
                    ASSERT_GT(scene.landscapeDistance(scene.eye + way * t), 0) << level->name;
                }
                ++compared;
            }
        }
        EXPECT_GT(compared, 40) << level->name;
    }
}

// A ray arrives when the surface is closer than half a picture point. The calculated distance may be smaller than the
// real one, never larger, so some rays stop too early; that makes thin things a little thicker.
TEST(Picture, RaysStopAtTheSurface) {
    const int width = 160, height = 90;
    for (const Level& level : allLevels()) {
        const Scene scene = startScene(level, width, height);
        const Solid solid(level.shape.at(0));
        int compared = 0, early = 0, tooEarly = 0;
        for (int y = 2; y < height; y += 4) {
            for (int x = 2; x < width; x += 4) {
                const vec3 way = wayThrough(scene, x, y, width, height);
                const real found = scene.travel(scene.eye, way, 0, scene.pointSize * 0.5, 170);
                if (found < 0 || found > 60 * level.radius) continue;
                const real point = scene.pointSize * found;
                const auto touches = [&](real points) {
                    const Touch touch = nearestTouch(solid, scene.eye + way * found, points * point, 0.05 * point, 0.025 * point, 10'000'000);
                    EXPECT_TRUE(touch.certain);
                    return touch.found;
                };
                ++compared;
                early += !touches(1);
                tooEarly += !touches(4);
            }
        }
        EXPECT_GT(compared, 200) << level.name;
        EXPECT_LE(early, compared / 10) << level.name;
        EXPECT_LE(tooEarly, compared / 50) << level.name;
    }
}

TEST(Camera, IsNeverInsideTheLandscape) {
    for (const Level& level : allLevels()) {
        const Landscape land = level.shape.at(0);
        const Solid solid(land);
        World world;
        world.planet = level.planet;
        const vec3 up = upAt(world, level.start);
        for (int heading = 0; heading < 16; ++heading) {
            for (const real pitch : {-35.0, 0.0, 24.0, 85.0}) {
                real reached = 0;
                const View view = chaseView(solid, level.start, level.radius, up, level.startNorth(), {heading / 16.0, pitch, 14}, &reached);
                // The marble itself is free, so 0.9 radii from its centre always are.
                if (reached > 1.31) {
                    ASSERT_GE(solid.clearance(view.eye), 0.1 * level.radius) << level.name;
                }
                ASSERT_LE(length(view.eye - level.start), 14.001 * level.radius);
                // Nothing lies between marble and camera.
                for (int i = 0; i <= 200 && reached > 1.31; ++i) {
                    ASSERT_GT(solid.clearance(mix(level.start, view.eye, i / 200.0)), 0) << level.name;
                }
            }
        }
    }
}

TEST(Camera, WideWindowsSeeMoreNotLess) {
    const Level& level = allLevels().front();
    Scene narrow = startScene(level, 600, 600), wide = startScene(level, 2400, 600);
    EXPECT_EQ(narrow.halfHeight, wide.halfHeight);
    EXPECT_NEAR(wide.halfWidth, 4 * narrow.halfWidth, 1e-12);
    EXPECT_NEAR(narrow.halfHeight, std::tan(3.14159265358979 / 6), 1e-12);
}

TEST(Camera, LooksInTheAskedDirection) {
    const View view = lookAt({1, 2, 3}, {1, 2, -7}, {0, 1, 0});
    EXPECT_NEAR(length(view.ahead - vec3(0, 0, -1)), 0, 1e-12);
    EXPECT_NEAR(length(view.right - vec3(1, 0, 0)), 0, 1e-12);
    EXPECT_NEAR(length(view.up - vec3(0, 1, 0)), 0, 1e-12);
    const View down = lookAt({0, 5, 0}, {0, 0, 0}, {0, 1, 0});  // along the upwards direction
    EXPECT_NEAR(length(down.right), 1, 1e-12);
    EXPECT_NEAR(dot(down.right, down.ahead), 0, 1e-12);
}

TEST(Picture, APixmapHasTheRightSizeOrThereIsAnError) {
    const testing_files::Folder folder;
    const Picture picture = tracePicture(startScene(testing_levels::plain(), 7, 5), 7, 5);
    savePixmap(picture, folder / "a.ppm");
    const std::string file = testing_files::contents(folder / "a.ppm");
    EXPECT_EQ(file.substr(0, 11), "P6\n7 5\n255\n");
    EXPECT_EQ(file.size(), 11u + 7 * 5 * 3);
    EXPECT_THROW(savePixmap(picture, folder / "no/a.ppm"), std::runtime_error);
    EXPECT_THROW(savePixmap(picture, "/dev/full"), std::runtime_error);
}

}  // namespace
}  // namespace marble
