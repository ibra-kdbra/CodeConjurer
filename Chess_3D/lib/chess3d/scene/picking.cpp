#include "chess3d/scene/picking.hpp"

namespace scene {

namespace {

/// The distance along the ray to the plane of the squares.
std::optional<double> distanceToSurface(const Ray& ray) {
    if (ray.direction.y >= -1e-9) return std::nullopt;
    return -ray.origin.y / ray.direction.y;
}

/// True if the ray comes near the axis of a piece at all. Saves looking at its triangles.
bool passes(const Ray& ray, Vec3 foot, double height) {
    constexpr double reach = 0.5;
    const Vec3 centre = foot + Vec3{0, height / 2, 0};
    const Vec3 to = centre - ray.origin;
    const double along = dot(to, ray.direction);
    const double radius = std::hypot(reach, height / 2);
    return along > 0 && dot(to, to) - along * along <= radius * radius;
}

}  // namespace

Picker::Picker(Detail detail) {
    for (int k = 0; k < 6; ++k) shapes_[static_cast<std::size_t>(k)] = pieceMesh(static_cast<chess::Kind>(k), detail);
}

chess::Square Picker::surfaceAt(const View& view, double px, double py) {
    const auto ray = view.rayThrough(px, py);
    if (!ray) return chess::noSquare;
    const auto distance = distanceToSurface(*ray);
    if (!distance) return chess::noSquare;
    const Vec3 point = ray->origin + ray->direction * *distance;
    return scene::squareAt(point.x, point.z);
}

chess::Square Picker::squareAt(const View& view, double px, double py, const chess::Position& position, chess::Square absent) const {
    const auto ray = view.rayThrough(px, py);
    if (!ray) return chess::noSquare;
    chess::Square nearest = chess::noSquare;
    std::optional<double> nearestDistance;
    for (chess::SquareSet set = position.occupied(); set;) {
        const chess::Square s = chess::popLowest(set);
        if (s == absent) continue;
        const chess::Piece piece = position.at(s);
        const Vec3 foot = centreOf(s);
        if (!passes(*ray, foot, pieceHeight(piece.kind))) continue;
        // Black pieces are turned round, so the ray is turned instead.
        const double sign = piece.color == chess::Color::White ? 1 : -1;
        const Vec3 origin = ray->origin - foot;
        const Ray local{{origin.x * sign, origin.y, origin.z * sign}, {ray->direction.x * sign, ray->direction.y, ray->direction.z * sign}};
        const auto distance = hit(shapes_[static_cast<std::size_t>(index(piece.kind))], local);
        if (distance && (!nearestDistance || *distance < *nearestDistance)) {
            nearestDistance = distance;
            nearest = s;
        }
    }
    if (nearest != chess::noSquare) return nearest;
    return surfaceAt(view, px, py);
}

}  // namespace scene
