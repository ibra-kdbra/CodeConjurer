// Tiling three-dimensional cellular noise (Worley noise) and the two textures that are made of it.
#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <vector>

#include "vec.hpp"

namespace nimbus {

// The unit cube, divided into n x n x n cells with one point in each. The cube repeats in all directions.
class CellPoints {
public:
    static constexpr int most = 64;  // cells per axis

    CellPoints(int cells, std::uint32_t seed);
    // With given points: point (i, j, k) stands at index (k * cells + j) * cells + i and lies in the cell (i, j, k).
    CellPoints(int cells, std::vector<Vec3> points);

    int cells() const { return cells_; }
    const std::vector<Vec3>& points() const { return points_; }
    // The distance to the nearest point, over the borders of the cube too.
    double nearest(const Vec3& place) const;

private:
    int cells_;
    std::vector<Vec3> points_;      // in the unit cube
    std::vector<float> inCells_;    // the same points as three numbers from 0 to 1 inside of their cell
};

// What a texture depends on. Two equal recipes give the same texture.
struct NoiseRecipe {
    int size = 64;                              // texels per axis, 8 to 256
    std::uint32_t seed = 1;
    std::array<std::array<int, 3>, 4> cells{};  // for each channel fine, medium, coarse
    double roughness = 0.5;                     // the weight of medium against coarse and of fine against medium
    friend bool operator==(const NoiseRecipe&, const NoiseRecipe&) = default;
};

// Four channels, 1 at the points of the cells and falling to 0 at the distance of one cell.
class NoiseTexture {
public:
    using Texel = std::array<std::uint16_t, 4>;

    // Returns early with a useless texture when `cancel` becomes true.
    NoiseTexture(const NoiseRecipe& recipe, int threads, const std::atomic<bool>* cancel = nullptr);

    // The same noise with half as many texels per axis.
    NoiseTexture halved() const;

    int size() const { return size_; }
    const std::vector<Texel>& texels() const { return texels_; }  // x first, then y, then z
    // The value between the texels, linear along each axis; it repeats with the period 1.
    std::array<double, 4> at(const Vec3& place) const;

private:
    NoiseTexture(int size, std::vector<Texel> texels) : size_(size), texels_(std::move(texels)) {}

    int size_;
    std::vector<Texel> texels_;
};

}  // namespace nimbus
