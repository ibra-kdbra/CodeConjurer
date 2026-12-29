// Sky, sun and stars.
#pragma once

#include <cstdint>
#include <vector>

#include "vec.hpp"

namespace nimbus {

// Elevation above the horizon, azimuth 0 towards +z and 90 towards +x, in degrees.
Vec3 directionOf(double elevation, double azimuth);

// Light that is scattered once in an atmosphere around a planet. Its density falls exponentially with the height, with one
// scale for the molecules of the air (Rayleigh) and one for haze (Mie). Ozone in the stratosphere swallows a little
// light, which keeps the sky blue after sunset. Lengths are kilometres.
class Atmosphere {
public:
    Atmosphere();

    // The share of light from space that comes through to a place at this height, from a direction whose sine of the
    // elevation is `up`. It goes softly to 0 where the planet is in the way.
    Vec3 transmittance(double height, double up) const;
    // The light that comes from the direction, for a sun of strength 1.
    Vec3 radiance(double height, const Vec3& direction, const Vec3& toSun) const;

    static constexpr double lowest = 0.2;    // heights of an observer
    static constexpr double highest = 20;

private:
    struct Density {
        double air;
        double haze;
        double ozone;
    };
    static Density densityAt(double height);
    static Vec3 extinction(const Density& density);

    static constexpr int heights = 48;
    static constexpr int directions = 96;
    std::vector<Vec3> table_;  // transmittance above the horizon
};
const Atmosphere& atmosphere();  // the only one, made at the first call

// The sun disc, 0 to 1. The edge is soft, at least as wide as `pixel` (an angle).
double sunDisc(const Vec3& direction, const Vec3& toSun, double radius, double pixel);

// Stars belong to directions of the world. The sphere is divided like the faces of a cube, each with starCells x starCells
// cells that hold at most one star.
inline constexpr int starCells = 48;
inline constexpr double starShare = 0.2;  // of the cells
struct Star {
    bool exists = false;
    Vec3 direction;
    double brightness = 0;
    double warmth = 0;  // 0 blue, 1 orange
};
struct StarCell {
    int face;  // 0 to 5: +x, -x, +y, -y, +z, -z
    int column;
    int row;
};
StarCell starCellOf(const Vec3& direction);
Star starIn(const StarCell& cell, std::uint32_t seed);
// The light of the star in this direction, black where there is none. `pixel` is the angle between two pixels: a star is
// never drawn much smaller than that.
Vec3 starLight(const Vec3& direction, std::uint32_t seed, double pixel);
// 0 by day, 1 when the sun is more than 12 degrees below the horizon.
double nightAt(double sunElevation);

}  // namespace nimbus
