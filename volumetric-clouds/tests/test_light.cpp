// Rays, the box, absorption, phase function, the way through a uniform cloud and what stands before and behind it.
#include <limits>

#include "common.hpp"
#include "phase.hpp"
#include "sky.hpp"

using namespace nimbus;
using namespace nimbus::test;

namespace {

const Box cube{{-1, -1, -1}, {1, 1, 1}};
const CloudLight dark;  // no light at all: only what comes through counts

// A box of constant extinction between z = 0 and z = -depth, very wide.
struct Slab {
    Box box;
    double extinction;
    double operator()(const Vec3&) const { return extinction; }
};
Slab slab(double extinction, double depth) { return {{{-1000, -1000, -depth}, {1000, 1000, 0}}, extinction}; }

TEST(Rays, BoxTable) {
    auto span = cut(cube, {{0, 0, 5}, {0, 0, -1}});
    ASSERT_TRUE(span);
    EXPECT_DOUBLE_EQ(span->from, 4);
    EXPECT_DOUBLE_EQ(span->to, 6);
    span = cut(cube, {{0, 0, 0}, {0.6, 0.8, 0}});
    ASSERT_TRUE(span);
    EXPECT_DOUBLE_EQ(span->from, 0);
    EXPECT_DOUBLE_EQ(span->to, 1.25);
    EXPECT_FALSE(cut(cube, {{0, 2, 5}, {0, 0, -1}}));
    span = cut(cube, {{0, 1, 5}, {0, 0, -1}});
    if (span) {
        EXPECT_TRUE(std::isfinite(span->from) && std::isfinite(span->to));
    }
}

TEST(Rays, DirectionsOfTheSun) {
    const auto near = [](const Vec3& a, const Vec3& b) { EXPECT_LT(length(a - b), 1e-6); };
    near(directionOf(90, 0), {0, 1, 0});
    near(directionOf(0, 0), {0, 0, 1});
    near(directionOf(0, 90), {1, 0, 0});
    near(directionOf(30, 180), {0, 0.5, -0.8660254});
}

TEST(Rays, DistanceAlongTheRayAndNotAlongTheView) {
    const Vec3 direction = normalize({0.3, 0.4, -1});
    EXPECT_NEAR(4 / -direction.z, 4.472136, 1e-6);
    // Flat ground: the distance that behind() gives leads exactly to it, also at the corner of a picture.
    Settings s = small();
    s.set(Id::TerrainHeight, 0);
    s.set(Id::CameraY, 0.5);
    s.set(Id::CameraPitch, -30);
    Workshop workshop(2, 64);
    const Scene scene = workshop.scene(s);
    for (const double x : {0.5, 80.0, 159.5}) {
        const Ray ray = rayThrough(scene, x, 89.5, 160, 90);
        const Behind back = behind(scene, ray, 0.01);
        ASSERT_LT(back.distance, 1e20);
        EXPECT_NEAR(ray.at(back.distance).y, s[Id::TerrainLevel], 2e-3);
    }
}

TEST(Light, PhaseTable) {
    const double table[4][4] = {{0, 0.079577, 0.079577, 0.079577},
                                {0.3, 0.211124, 0.063634, 0.032961},
                                {0.8, 3.580986, 0.013640, 0.004912},
                                {-0.4, 0.024360, 0.053504, 0.309468}};
    for (const auto& row : table) {
        EXPECT_NEAR(henyeyGreenstein(row[0], 1), row[1], 1e-6);
        EXPECT_NEAR(henyeyGreenstein(row[0], 0), row[2], 1e-6);
        EXPECT_NEAR(henyeyGreenstein(row[0], -1), row[3], 1e-6);
    }
}

TEST(Light, PhaseIntegralIsOne) {
    for (int i = -9; i <= 9; ++i) {
        const double g = 0.1 * i;
        constexpr int parts = 200000;
        double sum = 0;
        for (int k = 0; k < parts; ++k) sum += henyeyGreenstein(g, -1 + (k + 0.5) * 2.0 / parts);
        EXPECT_NEAR(sum * 2 / parts * 2 * pi, 1, 1e-3) << g;
    }
}

TEST(UniformCloud, BackgroundIsWeakenedExponentially) {
    const double table[3][4] = {{0.5, 1, 0.606531, 121}, {0.5, 4, 0.135335, 27}, {3, 2, 0.002479, 0}};
    for (const auto& row : table)
        for (const int steps : {32, 64, 256}) {
            const Slab cloud = slab(row[0], row[1]);
            const Ray ray{{0, 0, 3}, {0, 0, -1}};
            const Passage p = march(cloud, cloud.box, ray, *cut(cloud.box, ray), steps, 0.5, dark);
            EXPECT_NEAR(p.transmittance, row[2], 1e-6);
            EXPECT_EQ(static_cast<int>(200 * p.transmittance), static_cast<int>(row[3]));
        }
}

TEST(UniformCloud, SunBehindTheViewer) {
    const double table[2][3] = {{1, 1, 0.432332}, {2, 3, 0.499997}};
    for (const auto& row : table)
        for (const int steps : {32, 64, 256}) {
            const Slab cloud = slab(row[0], row[1]);
            CloudLight light;
            light.toSun = {0, 0, 1};
            light.sun = all(1);
            light.steps = 8;
            // From outside, and from a place in the middle of the cloud.
            const Ray outside{{0, 0, 3}, {0, 0, -1}};
            const Passage p = march(cloud, cloud.box, outside, *cut(cloud.box, outside), steps, 0.5, light);
            EXPECT_NEAR(p.light.x, row[2], 0.006 * row[2]) << steps;
            const double s = row[0];
            const double d = row[1];
            const Ray inside{{0, 0, -d / 2}, {0, 0, -1}};
            const Passage q = march(cloud, cloud.box, inside, *cut(cloud.box, inside), steps, 0.5, light);
            EXPECT_NEAR(q.light.x, std::exp(-s * d / 2) * (1 - std::exp(-s * d)) / 2, 0.006) << steps;
        }
}

TEST(UniformCloud, SunSideIsBrighterAndMinimumLightHolds) {
    const Slab cloud = slab(8, 1);
    CloudLight light;
    light.sun = all(1);
    const Ray ray{{0, 0, 3}, {0, 0, -1}};
    light.toSun = {0, 0, 1};
    const double front = march(cloud, cloud.box, ray, *cut(cloud.box, ray), 64, 0.5, light).light.x;
    light.toSun = {0, 0, -1};
    const double back = march(cloud, cloud.box, ray, *cut(cloud.box, ray), 64, 0.5, light).light.x;
    EXPECT_GT(front, 5 * back);
    light.minimum = 0.3;
    EXPECT_GE(march(cloud, cloud.box, ray, *cut(cloud.box, ray), 64, 0.5, light).light.x, 0.3 * 0.99);
}

// Whatever the shift of a pixel: a layer that is thinner than a step is neither lost nor far too thick. Otherwise the edges
// of the clouds show the pattern of the shifts.
TEST(Pattern, ThinLayersLookTheSameInEveryPixel) {
    const Box box{{-1, -1, -4}, {1, 1, 0}};
    const Ray ray{{0, 0, 3}, {0, 0, -1}};
    for (const double depth : {-0.3, -1.93, -3.5}) {
        const auto layer = [&](const Vec3& p) { return p.z <= depth && p.z > depth - 0.2 ? 2.0 : 0.0; };
        for (int i = 0; i < 64; ++i) EXPECT_NEAR(march(layer, box, ray, *cut(box, ray), 16, (i + 0.5) / 64, CloudLight{}).transmittance, std::exp(-0.4), 0.07) << depth << " " << i;
    }
}

TEST(Compositing, WhiteObjectBehindInFrontAndInside) {
    Workshop workshop(2, 64);
    Settings s = small();
    s.set(Id::CameraX, 0);
    s.set(Id::CameraY, 0);
    s.set(Id::CameraZ, 5);
    s.set(Id::CameraPitch, 0);
    s.set(Id::CameraView, 45);
    const Scene scene = workshop.scene(s);
    const double extinction = 0.7;
    const Box box{{-9, -9, -1}, {9, 9, 1}};
    const auto cloud = [&](const Vec3&) { return extinction; };
    for (const auto& [x, y] : {std::pair{80, 45}, std::pair{0, 0}, std::pair{159, 89}}) {
        const Ray ray = rayThrough(scene, x + 0.5, y + 0.5, 160, 90);
        // A wall at this depth along the view axis: behind the cloud, in front of it, inside.
        for (const double depth : {8.0, 3.0, 5.0}) {
            const double distance = depth / -ray.direction.z;
            const auto span = before(cut(box, ray), distance);
            double seen = 1;
            if (span) seen = march(cloud, box, ray, *span, 64, 0.5, dark).transmittance;
            const double way = std::max(0.0, std::min(depth, 6.0) - 4) / -ray.direction.z;
            EXPECT_NEAR(seen, std::exp(-extinction * way), 1e-9) << x << " " << depth;
        }
    }
}

TEST(Pattern, ShiftsAreDifferentInEverySquare) {
    std::vector<double> values;
    for (int y = 0; y < 8; ++y)
        for (int x = 0; x < 8; ++x) values.push_back(shiftAt(x + 16, y + 8));
    std::sort(values.begin(), values.end());
    for (int i = 0; i < 64; ++i) EXPECT_DOUBLE_EQ(values[static_cast<std::size_t>(i)], (i + 0.5) / 64);
}

}  // namespace
