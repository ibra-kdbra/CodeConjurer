// Cellular noise, the textures, the ground and pictures of heights.
#include <cmath>
#include <fstream>

#include "common.hpp"
#include "noise.hpp"
#include "terrain.hpp"

using namespace nimbus;

namespace {

TEST(Noise, TableOfGivenPoints) {
    std::vector<Vec3> points;
    for (int k = 0; k < 2; ++k)
        for (int j = 0; j < 2; ++j)
            for (int i = 0; i < 2; ++i) points.push_back({(i + 0.25) / 2, (j + 0.5) / 2, (k + 0.75) / 2});
    const CellPoints cells(2, points);
    for (const Vec3& place : {Vec3{0, 0, 0}, Vec3{1, 0, 0}, Vec3{0.5, 0.5, 0.5}}) EXPECT_NEAR(cells.nearest(place), 0.306186, 1e-6);
    EXPECT_NEAR(cells.nearest({0.125, 0.25, 0.375}), 0, 1e-6);
    EXPECT_NEAR(cells.nearest({0.9, 0.1, 0.6}), 0.351781, 1e-6);
}

double searchedEverywhere(const CellPoints& cells, const Vec3& place) {
    double best = 100;
    for (const Vec3& p : cells.points()) {
        Vec3 d = p - place;
        for (int axis = 0; axis < 3; ++axis) d[axis] -= std::round(d[axis]);
        best = std::min(best, length(d));
    }
    return best;
}

TEST(Noise, TilesOnAllFacesAndAgreesWithAFullSearch) {
    for (const int count : {1, 2, 7, 32, 64}) {
        const CellPoints cells(count, 11);
        for (int i = 0; i < 40; ++i) {
            const double a = fraction(i * 0.6180339);
            const double b = fraction(i * 0.7548776);
            EXPECT_NEAR(cells.nearest({0, a, b}), cells.nearest({1, a, b}), 1e-6);
            EXPECT_NEAR(cells.nearest({a, 0, b}), cells.nearest({a, 1, b}), 1e-6);
            EXPECT_NEAR(cells.nearest({a, b, 0}), cells.nearest({a, b, 1}), 1e-6);
        }
        for (int i = 0; i < 30; ++i) {
            const Vec3 place{fraction(i * 0.8191725), fraction(i * 0.6710436), fraction(i * 0.5497004)};
            EXPECT_NEAR(cells.nearest(place), searchedEverywhere(cells, place), 1e-5) << count;
        }
    }
}

NoiseRecipe recipe(std::uint32_t seed) {
    NoiseRecipe r;
    r.size = 24;
    r.seed = seed;
    r.cells = {{{8, 4, 2}, {12, 6, 3}, {16, 8, 4}, {64, 7, 1}}};
    return r;
}

TEST(Noise, TexturesDependOnlyOnTheRecipe) {
    const NoiseTexture one(recipe(3), 1);
    const NoiseTexture same(recipe(3), 4);
    const NoiseTexture other(recipe(4), 4);
    EXPECT_EQ(one.texels(), same.texels());
    EXPECT_NE(one.texels(), other.texels());
    for (int i = 0; i < 100; ++i) {
        const Vec3 place{i * 0.173, -i * 0.047, i * 0.011};
        for (std::size_t c = 0; c < 4; ++c) {
            EXPECT_GE(one.at(place)[c], 0);
            EXPECT_LE(one.at(place)[c], 1);
            EXPECT_NEAR(one.at(place)[c], one.at(place + Vec3{1, -1, 2})[c], 1e-9);
        }
    }
    EXPECT_EQ(one.halved().size(), 12);
}

TEST(Terrain, SlopesAndNormals) {
    constexpr int size = 32;
    std::vector<float> plane;
    for (int z = 0; z < size; ++z)
        for (int x = 0; x < size; ++x) plane.push_back(static_cast<float>(x) / size);
    // One unit per cell and as high as wide: the slope in x is 1.
    const Ground ground(std::make_shared<const HeightField>(size, size, plane, HeightField::Edge::Mirror), 0, size, size);
    const Vec3 n = ground.normalAt(0.3, -1.7);
    EXPECT_NEAR(n.x, -0.707107, 1e-5);
    EXPECT_NEAR(n.y, 0.707107, 1e-5);
    EXPECT_NEAR(n.z, 0, 1e-5);

    constexpr int fine = 129;
    constexpr double radius = 100;
    std::vector<float> ball;
    for (int z = 0; z < fine; ++z)
        for (int x = 0; x < fine; ++x) {
            const double a = x - 64;
            const double b = z - 64;
            ball.push_back(static_cast<float>((std::sqrt(radius * radius * 2 - a * a - b * b) - radius) / radius));
        }
    const Ground sphere(std::make_shared<const HeightField>(fine, fine, ball, HeightField::Edge::Mirror), 0, radius, fine);
    for (const double x : {-20.0, 0.0, 30.0})
        for (const double z : {-25.0, 10.0}) {
            const Vec3 expected = normalize({x, std::sqrt(radius * radius * 2 - x * x - z * z), z});
            EXPECT_LT(length(sphere.normalAt(x, z) - expected), 0.01) << x << " " << z;
        }
}

TEST(Terrain, HillsFollowTheSeed) {
    EXPECT_EQ(HeightField::hills(64, 1, 1).heights(), HeightField::hills(64, 1, 3).heights());
    EXPECT_NE(HeightField::hills(64, 1, 1).heights(), HeightField::hills(64, 2, 1).heights());
}

std::string file(const std::string& name, const std::string& content) {
    const std::string path = testing::TempDir() + name;
    std::ofstream(path, std::ios::binary) << content;
    return path;
}

TEST(Terrain, PicturesOfHeights) {
    const HeightField eight = HeightField::read(file("a.pgm", std::string("P5\n# c\n2 2\n255\n") + std::string("\x00\x33\x66\xff", 4)));
    EXPECT_EQ(eight.width(), 2);
    EXPECT_FLOAT_EQ(eight.heights()[3], 1);
    EXPECT_FLOAT_EQ(eight.heights()[1], 0.2F);
    const HeightField sixteen = HeightField::read(file("b.pgm", std::string("P5 1 2 65535\n") + std::string("\xff\xff\x00\x00", 4)));
    EXPECT_FLOAT_EQ(sixteen.heights()[0], 1);
    const std::string wrong[] = {"",
                                 "P6\n1 1\n255\nabc",
                                 "P5\n",
                                 "P5\n0 4\n255\n",
                                 "P5\n-1 4\n255\n",
                                 "P5\n8193 1\n255\n",
                                 "P5\n99999999999999999999 1\n255\n",
                                 "P5\n1 1\n65536\nab",
                                 "P5\n8192 8192\n255\nabc",
                                 "P5\n2 2\n255\nabc",
                                 "P5\n2 2\n255\nabcde",
                                 "P5\n1 1\n100\n\xff"};
    for (const std::string& content : wrong) EXPECT_THROW(HeightField::read(file("w.pgm", content)), std::runtime_error) << content;
    EXPECT_THROW(HeightField::read(testing::TempDir() + "is-not-there.pgm"), std::runtime_error);
    EXPECT_THROW(HeightField::read(testing::TempDir()), std::runtime_error);
}

}  // namespace
