// The ground: a square field of heights that goes on in all directions.
#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "vec.hpp"

namespace nimbus {

// Heights between 0 and 1 on a grid.
class HeightField {
public:
    // Behind the edge a field that fits together is repeated, another one is mirrored.
    enum class Edge { Repeat, Mirror };

    HeightField(int width, int depth, std::vector<float> heights, Edge edge);
    // Hills from a fractal sum of gradient noise.
    static HeightField hills(int size, std::uint32_t seed, int threads);
    // A grey picture in the format PGM with 8 or 16 bits, black is low. Throws std::runtime_error.
    static HeightField read(const std::string& path);

    // The same ground with half as many points in both directions.
    HeightField halved() const;

    static constexpr int largest = 8192;  // columns or rows of a picture

    int width() const { return width_; }
    int depth() const { return depth_; }
    Edge edge() const { return edge_; }
    const std::vector<float>& heights() const { return heights_; }

    struct Sample {
        double height;
        double alongX;  // slopes, in heights per column and per row
        double alongZ;
    };
    // Smooth (quadratic B-splines) between the grid points; the point (i, j) of the grid lies at (i + 0.5, j + 0.5).
    Sample at(double column, double row) const;
    // No slope of the smooth surface is larger than this, in heights per column.
    double steepest() const { return steepest_; }

private:
    std::size_t index(int column, int row) const;

    int width_;
    int depth_;
    std::vector<float> heights_;
    Edge edge_;
    double steepest_ = 0;
};

// A field with its place and size in the world.
class Ground {
public:
    // The longer side of the field is `extent` units long; its middle lies below the origin.
    Ground(std::shared_ptr<const HeightField> field, double level, double height, double extent);

    double heightAt(double x, double z) const;
    Vec3 normalAt(double x, double z) const;
    // The distance along the ray to the first point of the ground, if there is one before `farthest`. Below the ground it is 0.
    std::optional<double> hit(const Ray& ray, double farthest) const;

    // For the shaders.
    const HeightField& field() const { return *field_; }
    const std::shared_ptr<const HeightField>& sharedField() const { return field_; }
    double level() const { return level_; }
    double height() const { return height_; }
    double cell() const { return cell_; }              // edge of a grid cell in units
    double steepest() const { return steepest_; }      // of the ground in the world
    static constexpr int mostSteps = 500;              // of the search for a hit

private:
    std::shared_ptr<const HeightField> field_;
    double level_;
    double height_;
    double cell_;
    double steepest_;
};

}  // namespace nimbus
