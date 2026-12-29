// The shapes of the pieces, made of closed surfaces that are calculated here.
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <vector>

#include "chess3d/rules/move.hpp"
#include "chess3d/scene/vec.hpp"

namespace scene {

struct Vertex {
    std::array<float, 3> position;
    std::array<float, 3> normal;  // of length 1, away from the body
};

/// Triangles, counter-clockwise when seen from outside.
struct Mesh {
    std::vector<Vertex> vertices;
    std::vector<std::uint32_t> indices;
};

/// The outline of the round pieces: distance from the axis and height, from the bottom to the top.
struct ProfilePoint {
    double radius;
    double height;
};

/// How finely round surfaces are divided.
enum class Detail { Low, Normal, High };

/// A piece in the middle of the square around the origin, standing on y = 0. The knight looks forward and to the left: White plays along
/// negative z.
Mesh pieceMesh(chess::Kind kind, Detail detail);

/// The height of a piece.
double pieceHeight(chess::Kind kind);

/// The outline of a pawn, for pictures without depth.
std::vector<ProfilePoint> pawnProfile();

/// A box between two corners.
Mesh boxMesh(Vec3 low, Vec3 high);

/// The distance along the ray to the nearest triangle, or empty.
std::optional<double> hit(const Mesh& mesh, const Ray& ray);

}  // namespace scene
