// Sky, sun and stars.
#include "common.hpp"
#include "sky.hpp"

using namespace nimbus;
using namespace nimbus::test;

namespace {

Vec3 sky(double sunElevation, double elevation, double azimuth, double height = 0.7) {
    return atmosphere().radiance(height, directionOf(elevation, azimuth), directionOf(sunElevation, 0));
}

TEST(Sky, OrderOfColours) {
    const Vec3 zenith = sky(60, 90, 0);
    EXPECT_GT(zenith.z, zenith.y);
    EXPECT_GT(zenith.y, zenith.x);
    const Vec3 evening = sky(2, 1, 0);
    EXPECT_GT(evening.x, evening.y);
    EXPECT_GT(evening.y, evening.z);
    for (const double elevation : {1.0, 30.0, 90.0})
        for (const double azimuth : {0.0, 90.0, 180.0})
            for (int axis = 0; axis < 3; ++axis) EXPECT_LT(sky(-20, elevation, azimuth)[axis], 0.05 * sky(60, elevation, azimuth)[axis]);
}

TEST(Sky, EveryCameraHeightGivesASky) {
    for (double y = -10; y <= 10; y += 1) {
        Settings s = small();
        s.set(Id::CameraY, y);
        s.set(Id::CameraPitch, 40);
        Workshop workshop(2, 64);
        const Scene scene = workshop.scene(s);
        const Vec3 up = skyAt(scene, directionOf(45, 0));
        for (int axis = 0; axis < 3; ++axis) EXPECT_TRUE(std::isfinite(up[axis]) && up[axis] > 0) << y;
        EXPECT_GT(up.z, 0.1) << y;
    }
}

TEST(Sky, SunDiscHasASoftEdge) {
    const Vec3 sun = directionOf(10, 0);
    const double radius = radians(0.25);
    EXPECT_DOUBLE_EQ(sunDisc(sun, sun, radius, 1e-4), 1);
    EXPECT_NEAR(sunDisc(directionOf(10.25, 0), sun, radius, 1e-4), 0.5, 0.02);
    EXPECT_DOUBLE_EQ(sunDisc(directionOf(11, 0), sun, radius, 1e-4), 0);
}

TEST(Stars, AreFixedToTheSkyAndMoveWithTheCamera) {
    constexpr int width = 320;
    constexpr int height = 180;
    Settings s = small();
    s.set(Id::Coverage, 0);
    s.set(Id::SunElevation, -30);
    s.set(Id::CameraPitch, 20);
    s.set(Id::Stars, 4);
    Workshop workshop(2, 64);
    const Scene before = workshop.scene(s);
    const Ray middle = rayThrough(before, 200, 70, width, height);
    Star star;
    for (int row = 0; row < starCells && !star.exists; ++row)
        for (int column = 0; column < starCells; ++column) {
            const Star one = starIn({starCellOf(middle.direction).face, column, row}, before.seed);
            if (one.exists && one.brightness > 0.05 && dot(one.direction, middle.direction) > 0.995) {
                star = one;
                break;
            }
        }
    ASSERT_TRUE(star.exists);
    const auto placeIn = [&](const Scene& scene) {
        const double depth = dot(star.direction, scene.forward);
        const double x = (dot(star.direction, scene.right) / depth / scene.slope * height + width) / 2;
        const double y = (height - dot(star.direction, scene.up) / depth / scene.slope * height) / 2;
        return std::pair{x, y};
    };
    const auto brightness = [&](const Scene& scene, std::pair<double, double> place) {
        const Behind back = behind(scene, rayThrough(scene, place.first, place.second, width, height), 2 * scene.slope / height);
        return back.light.x + back.light.y + back.light.z;
    };
    const auto first = placeIn(before);
    s.set(Id::CameraYaw, s[Id::CameraYaw] + 10);
    const Scene after = workshop.scene(s);
    const auto second = placeIn(after);
    // Turning to the left (towards a larger azimuth seen from +y) moves the star to the right.
    EXPECT_GT(second.first - first.first, 25);
    EXPECT_GT(brightness(before, first), 1.5 * brightness(before, {first.first + 6, first.second}));
    EXPECT_GT(brightness(after, second), 1.5 * brightness(after, {second.first + 6, second.second}));
}

TEST(Stars, FadeInBetweenFourAndTwelveDegrees) {
    EXPECT_DOUBLE_EQ(nightAt(10), 0);
    EXPECT_DOUBLE_EQ(nightAt(-4), 0);
    EXPECT_GT(nightAt(-8), 0.3);
    EXPECT_LT(nightAt(-8), 0.7);
    EXPECT_DOUBLE_EQ(nightAt(-12), 1);
}

}  // namespace
