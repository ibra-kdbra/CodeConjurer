// The distance function against shapes whose distance is known, and against a slow search for the levels.
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <vector>

#include "core/audit.hpp"
#include "core/camera.hpp"
#include "core/level.hpp"
#include "core/turns.hpp"
#include "shapes.hpp"

namespace marble {
namespace {

using testing_shapes::Dice;

real boxDistance(const vec3& p, const vec3& centre, real half) {
    const vec3 beyond = abs(p - centre) - vec3(half);
    return length(max(beyond, 0.0)) + min(max(beyond.x, max(beyond.y, beyond.z)), 0.0);
}

// The cubes of a Menger sponge with the corners (+-1, +-1, +-1), made as the textbook says: 20 of 27.
std::vector<vec3> mengerCubes(int depth) {
    std::vector<vec3> cubes{{0, 0, 0}};
    real size = 1;
    for (int i = 0; i < depth; ++i) {
        size /= 3;
        std::vector<vec3> next;
        for (const vec3& cube : cubes) {
            for (int x = -1; x <= 1; ++x) {
                for (int y = -1; y <= 1; ++y) {
                    for (int z = -1; z <= 1; ++z) {
                        if ((x == 0) + (y == 0) + (z == 0) < 2) next.push_back(cube + vec3(x, y, z) * (2 * size));
                    }
                }
            }
        }
        cubes = next;
    }
    return cubes;
}

Shape menger(int depth) {
    Shape shape;
    EXPECT_TRUE(setSymmetry(shape, "sponge"));
    shape.rounds = depth;
    shape.scale = 3;
    shape.shift = {-2, -2, -2};
    shape.leafHalf = {1, 1, 1};
    shape.leafRound = 0;
    return shape;
}

const vec3 topCorners[4] = {{0, 1, 0},
                            {2 * std::sqrt(2.0) / 3, -1.0 / 3, 0},
                            {-std::sqrt(2.0) / 3, -1.0 / 3, std::sqrt(6.0) / 3},
                            {-std::sqrt(2.0) / 3, -1.0 / 3, -std::sqrt(6.0) / 3}};

// Sierpinski tetrahedron with a ball in every part: 4^depth centres.
std::vector<vec3> sierpinskiCentres(int depth) {
    std::vector<vec3> centres{{0, 0, 0}};
    real size = 1;
    for (int i = 0; i < depth; ++i) {
        size /= 2;
        std::vector<vec3> next;
        for (const vec3& centre : centres) {
            for (const vec3& corner : topCorners) next.push_back(centre + corner * size);
        }
        centres = next;
    }
    return centres;
}

TEST(Landscape, WithoutFoldingItIsABoxOrABall) {
    Shape shape;
    shape.rounds = 0;
    shape.leafHalf = {0.5, 0.5, 0.5};
    shape.leafRound = 0;
    const Landscape box = shape.at(0);
    shape.leafHalf = {0, 0, 0};
    shape.leafRound = 0.7;
    const Landscape ball = shape.at(0);
    Dice dice(1);
    for (int i = 0; i < 20000; ++i) {
        const vec3 p = dice.inCube(2);
        ASSERT_NEAR(box.landscapeDistance(p), boxDistance(p, {}, 0.5), 1e-12);
        ASSERT_NEAR(ball.landscapeDistance(p), length(p) - 0.7, 1e-12);
    }
}

TEST(Landscape, MengerSpongeAgreesWithItsCubes) {
    Dice dice(2);
    for (int depth = 1; depth <= 3; ++depth) {
        const std::vector<vec3> cubes = mengerCubes(depth);
        ASSERT_EQ(cubes.size(), static_cast<std::size_t>(std::pow(20, depth)));
        const real half = std::pow(1.0 / 3, depth);
        const Landscape land = menger(depth).at(0);
        int solid = 0;
        for (int i = 0; i < 1500; ++i) {
            const vec3 p = dice.inCube(1.3);
            real real_ = 1e9;
            for (const vec3& cube : cubes) real_ = min(real_, boxDistance(p, cube, half));
            const real promised = land.landscapeDistance(p);
            ASSERT_LE(promised, real_ + 1e-12) << "depth " << depth;
            // Free or solid is decided exactly, except on a cube's own face.
            if (abs(real_) > 1e-9) {
                ASSERT_EQ(promised < 0, real_ < 0) << "depth " << depth;
            }
            solid += promised < 0;
        }
        EXPECT_GT(solid, 50);
    }
}

TEST(Landscape, SierpinskiTetrahedronAgreesWithItsBalls) {
    Dice dice(3);
    for (int depth = 1; depth <= 5; ++depth) {
        Shape shape;
        ASSERT_TRUE(setSymmetry(shape, "pyramid"));
        shape.rounds = depth;
        shape.scale = 2;
        shape.shift = {0, -1, 0};
        shape.leafHalf = {0, 0, 0};
        shape.leafRound = 0.8;
        const Landscape land = shape.at(0);
        const std::vector<vec3> centres = sierpinskiCentres(depth);
        const real radius = 0.8 * std::pow(0.5, depth);
        real shortfall = 0;
        for (int i = 0; i < 2000; ++i) {
            const vec3 p = dice.inCube(1.3);
            real real_ = 1e9;
            for (const vec3& centre : centres) real_ = min(real_, length(p - centre) - radius);
            const real promised = land.landscapeDistance(p);
            ASSERT_LE(promised, real_ + 1e-12) << "depth " << depth;
            if (abs(real_) > 1e-9) {
                ASSERT_EQ(promised < 0, real_ < 0);
            }
            shortfall = max(shortfall, real_ - promised);
        }
        // For balls the folding even finds the nearest one.
        EXPECT_LT(shortfall, 1e-9) << "depth " << depth;
    }
}

TEST(Landscape, WheelsHaveTheirNumberOfSpokes) {
    for (int n = 3; n <= 9; ++n) {
        Shape shape;
        ASSERT_TRUE(setSymmetry(shape, "wheel" + std::to_string(n)));
        shape.rounds = 1;
        shape.scale = 1;
        shape.shift = {-1, 0, 0};
        shape.leafHalf = {0, 0, 0};
        shape.leafRound = 0.05;
        const Landscape land = shape.at(0);
        Dice dice(4);
        for (int i = 0; i < 2000; ++i) {
            const vec3 p = dice.inCube(1.4);
            real nearest = 1e9;
            for (int k = 0; k < n; ++k) {
                const SineCosine angle = onCircle(static_cast<real>(k) / n);
                nearest = min(nearest, length(p - vec3(angle.cosine, 0, angle.sine)) - 0.05);
            }
            ASSERT_NEAR(land.landscapeDistance(p), nearest, 1e-9) << n;
        }
    }
}

// The distance to parts that are added, and to what is left after a cut.
TEST(Landscape, CutsAndCores) {
    Shape shape;
    shape.rounds = 0;
    shape.leafRound = 1;
    shape.leafHalf = {0, 0, 0};
    shape.cut = Trim::plane;
    shape.cutSize = 0.2;
    Landscape land = shape.at(0);
    EXPECT_NEAR(land.landscapeDistance({0, 1.2, 0}), 1.0, 1e-12);
    EXPECT_NEAR(land.landscapeDistance({0, -1.5, 0}), 0.5, 1e-12);
    shape.cut = Trim::nothing;
    shape.core = Trim::plane;
    shape.coreSize = -0.5;
    shape.coreWide = 3;
    land = shape.at(0);
    EXPECT_NEAR(land.landscapeDistance({2.5, 0.5, 0}), 1.0, 1e-12);
    EXPECT_NEAR(land.landscapeDistance({0, 1.5, 0}), 0.5, 1e-12);
    EXPECT_NEAR(land.landscapeDistance({5, -4, 0}), 2.0, 1e-12);  // beside the table
    shape.core = Trim::ball;
    shape.coreSize = 1.5;
    land = shape.at(0);
    EXPECT_NEAR(land.landscapeDistance({0, 0, 4}), 2.5, 1e-12);
}

std::vector<real> momentsOf(const Level& level) {
    if (!level.shape.moves()) return {0};
    std::vector<real> moments;
    for (int i = 0; i < 4; ++i) moments.push_back(level.shape.swingPeriod * stepsPerSecond * (0.1 + i * 0.25));
    return moments;
}

TEST(Landscape, NeverChangesFasterThanTheWay) {
    for (const Level& level : allLevels()) {
        for (const real moment : momentsOf(level)) {
            const Landscape land = level.shape.at(moment);
            Dice dice(5);
            for (int i = 0; i < 1500; ++i) {
                const vec3 p = dice.inCube(landscapeReach(level));
                const real step = std::pow(10.0, dice.between(-7, 0)) * level.radius;
                const vec3 q = p + dice.direction() * step;
                const real change = abs(land.landscapeDistance(p) - land.landscapeDistance(q));
                ASSERT_LE(change, step * (1 + 1e-9) + 1e-12) << level.name;
            }
        }
    }
}

// From points close to the surface of every level, the space is searched in a grid: no solid point may be nearer than
// the promise.
TEST(Landscape, ADenseSearchFindsNothingNearerThanPromised) {
    for (const Level& level : allLevels()) {
        const Landscape land = level.shape.at(momentsOf(level).back());
        const Solid solid(land);
        Dice dice(6);
        int tested = 0;
        for (int i = 0; i < 2000 && tested < 12; ++i) {
            const vec3 p = level.start + dice.inCube(6 * level.radius);
            const real promised = land.landscapeDistance(p);
            if (promised < 0.2 * level.radius || promised > 2 * level.radius) continue;
            ++tested;
            constexpr int fine = 14;
            for (int x = -fine; x <= fine; ++x) {
                for (int y = -fine; y <= fine; ++y) {
                    for (int z = -fine; z <= fine; ++z) {
                        const vec3 way = vec3(x, y, z) * (promised / fine);
                        const real away = length(way);
                        if (away >= promised * (1 - 1e-9)) continue;
                        ASSERT_GT(land.landscapeDistance(p + way), 0) << level.name;
                    }
                }
            }
        }
        EXPECT_GE(tested, 5) << level.name;
    }
}

TEST(Landscape, FourAtOnceGiveTheSameBits) {
    for (const Level& level : allLevels()) {
        const Solid solid(level.shape.at(momentsOf(level).back()));
        Dice dice(7);
        for (int i = 0; i < 300; ++i) {
            vec3 points[8];
            real together[8];
            const int count = 1 + dice.whole(8);
            for (int k = 0; k < count; ++k) points[k] = dice.inCube(landscapeReach(level));
            solid.clearances(points, count, together);
            for (int k = 0; k < count; ++k) ASSERT_EQ(together[k], solid.clearance(points[k])) << level.name;
        }
    }
}

// The slope is found by undoing the folding; differences of the distance must agree with it.
TEST(Landscape, SlopeAgreesWithDifferences) {
    for (const Level& level : allLevels()) {
        const Solid solid(level.shape.at(momentsOf(level).back()));
        Dice dice(8);
        int compared = 0;
        for (int i = 0; i < 400; ++i) {
            const vec3 p = dice.inCube(landscapeReach(level));
            const Surface::Slope slope = solid.slope(p);
            ASSERT_NEAR(slope.distance, solid.clearance(p), 1e-12) << level.name;
            ASSERT_NEAR(length(slope.outward), 1, 1e-9);
            const real h = 1e-7;
            if (slope.steady < 10 * h || abs(slope.distance) < 10 * h) continue;
            const real along = (solid.clearance(p + slope.outward * h) - solid.clearance(p - slope.outward * h)) / (2 * h);
            // Inside a box, near its diagonal planes, the nearest side changes.
            if (along > 0.999) ++compared;
        }
        EXPECT_GT(compared, 200) << level.name;
    }
}

// How fast the surface of a moving landscape moves, compared with the landscape one step later.
TEST(Landscape, DriftFollowsTheMovement) {
    int moving = 0;
    for (const Level& level : allLevels()) {
        if (!level.shape.moves()) continue;
        ++moving;
        const Landscape before = level.shape.at(99);
        const Landscape now = level.shape.at(100);
        const Solid solid(before, now);
        const Solid old(before);
        Dice dice(9);
        int compared = 0;
        for (int i = 0; i < 3000 && compared < 200; ++i) {
            vec3 p = level.start + dice.inCube(10 * level.radius);
            for (int k = 0; k < 60; ++k) {
                const Surface::Slope slope = solid.slope(p);
                p = p - slope.outward * slope.distance;
            }
            if (abs(solid.clearance(p)) > 1e-9) continue;
            // The point that is on the surface now was on the surface before, where the drift says.
            const vec3 then = p - solid.drift(p) / stepsPerSecond;
            const real off = old.clearance(then);
            ASSERT_LE(abs(off), 1e-6 + 0.02 * level.radius) << level.name;
            ++compared;
        }
        EXPECT_GE(compared, 100) << level.name;
    }
    EXPECT_GE(moving, 5);
}

// A mirror that cuts through a ball: what is left of the ball and its mirror image is a lens. For points beside the lens
// the folded distance belongs to the part of the ball that has been cut away, so it promises less than there is.
TEST(Surface, TheSearchFindsTheNearestPoint) {
    Shape shape;
    shape.mirrorCount = 1;
    shape.mirrors[0] = {{0, 0, 1}, 0};
    shape.rounds = 1;
    shape.scale = 1;
    shape.shift = {0, 0, 0.2};
    shape.leafHalf = {0, 0, 0};
    shape.leafRound = 0.5;
    const Solid solid(shape.at(0));
    const real rim = std::sqrt(0.25 - 0.04);
    const auto distance = [&](vec3 p) {
        p.z = abs(p.z);
        const vec3 centre(0, 0, -0.2);
        const vec3 on = centre + normalize(p - centre) * 0.5;
        if (on.z >= 0) return length(p - on);
        return std::hypot(std::hypot(p.x, p.y) - rim, p.z);
    };
    Dice dice(10);
    int hidden = 0;
    for (int i = 0; i < 4000; ++i) {
        const vec3 p = dice.inCube(0.8) * vec3(1, 1, 0.2);
        if (solid.clearance(p) <= 0) continue;
        const real exact = distance(p);
        ASSERT_LE(solid.clearance(p), exact + 1e-12);
        const real reach = 0.2;
        const Touch touch = nearestTouch(solid, p, reach, 0.002, 0.012);
        if (exact < reach - 0.002) {
            ASSERT_TRUE(touch.found);
            ASSERT_NEAR(touch.distance, exact, 0.0021);
            ASSERT_NEAR(length(touch.point - p), touch.distance, 1e-9);
            hidden += solid.clearance(p) < exact - 0.004;
        } else if (exact > reach) {
            ASSERT_FALSE(touch.found);
        }
    }
    EXPECT_GT(hidden, 50);  // otherwise the search was not needed at all
}

}  // namespace
}  // namespace marble
