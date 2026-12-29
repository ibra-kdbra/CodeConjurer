#include "chess3d/scene/shapes.hpp"

#include <algorithm>
#include <functional>

namespace scene {

namespace {

using chess::Kind;

std::array<float, 3> packed(Vec3 v) { return {static_cast<float>(v.x), static_cast<float>(v.y), static_cast<float>(v.z)}; }
Vec3 unpacked(const std::array<float, 3>& v) { return {v[0], v[1], v[2]}; }

std::uint32_t addVertex(Mesh& mesh, Vec3 position, Vec3 normal) {
    mesh.vertices.push_back({packed(position), packed(normalized(normal))});
    return static_cast<std::uint32_t>(mesh.vertices.size() - 1);
}

void addTriangle(Mesh& mesh, std::uint32_t a, std::uint32_t b, std::uint32_t c) { mesh.indices.insert(mesh.indices.end(), {a, b, c}); }

/// Four corners counter-clockwise, flat.
void addQuad(Mesh& mesh, Vec3 a, Vec3 b, Vec3 c, Vec3 d) {
    const Vec3 normal = cross(b - a, c - a);
    const std::uint32_t first = addVertex(mesh, a, normal);
    addVertex(mesh, b, normal);
    addVertex(mesh, c, normal);
    addVertex(mesh, d, normal);
    addTriangle(mesh, first, first + 1, first + 2);
    addTriangle(mesh, first, first + 2, first + 3);
}

// ---------------------------------------------------------------- turned bodies

/// An outline that is turned around the axis. Between two points it is straight; where two parts meet at a clear angle, the edge is sharp.
class Outline {
public:
    explicit Outline(int curveSteps) : steps_(curveSteps) {}

    Outline& start(double r, double y) {
        points_.push_back({r, y});
        return *this;
    }
    Outline& line(double r, double y) {
        points_.push_back({r, y});
        return *this;
    }
    /// A curve to (r, y) that leaves and arrives in the direction of the control point.
    Outline& curve(double cr, double cy, double r, double y) {
        const ProfilePoint a = points_.back();
        for (int i = 1; i <= steps_; ++i) {
            const double t = static_cast<double>(i) / steps_;
            const double u = 1 - t;
            points_.push_back({u * u * a.radius + 2 * u * t * cr + t * t * r, u * u * a.height + 2 * u * t * cy + t * t * y});
        }
        return *this;
    }
    /// A ring that bulges outwards: half an ellipse from the present point straight up by `rise`.
    Outline& bulge(double rise, double depth) {
        const ProfilePoint a = points_.back();
        const int n = steps_ + 2;
        for (int i = 1; i <= n; ++i) {
            const double angle = pi * i / n;
            points_.push_back({a.radius + depth * std::sin(angle), a.height + rise * (1 - std::cos(angle)) / 2});
        }
        return *this;
    }
    /// Part of a ball around (0, y), from the present height up to the top.
    Outline& ballTop(double radius, double y) {
        const double begin = std::asin(std::clamp((points_.back().height - y) / radius, -1.0, 1.0));
        const int n = 2 * steps_ + 2;
        for (int i = 1; i <= n; ++i) {
            const double angle = begin + (pi / 2 - begin) * i / n;
            points_.push_back({i == n ? 0 : radius * std::cos(angle), y + radius * std::sin(angle)});
        }
        return *this;
    }

    const std::vector<ProfilePoint>& points() const { return points_; }

    void turn(Mesh& mesh, int segments) const {
        const std::size_t parts = points_.size() - 1;
        const auto normalOf = [&](std::size_t part) {
            const double dr = points_[part + 1].radius - points_[part].radius;
            const double dy = points_[part + 1].height - points_[part].height;
            const double n = std::hypot(dr, dy);
            return ProfilePoint{dy / n, -dr / n};
        };
        // Neighbouring parts share a normal unless the edge between them is sharp.
        const auto joined = [&](std::size_t part, std::size_t other) {
            const ProfilePoint a = normalOf(part);
            const ProfilePoint b = normalOf(other);
            if (a.radius * b.radius + a.height * b.height < 0.8) return a;
            const double n = std::hypot(a.radius + b.radius, a.height + b.height);
            return ProfilePoint{(a.radius + b.radius) / n, (a.height + b.height) / n};
        };
        for (std::size_t part = 0; part < parts; ++part) {
            const ProfilePoint lower = points_[part];
            const ProfilePoint upper = points_[part + 1];
            const ProfilePoint lowerNormal = part > 0 ? joined(part, part - 1) : normalOf(part);
            const ProfilePoint upperNormal = part + 1 < parts ? joined(part, part + 1) : normalOf(part);
            const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
            for (int i = 0; i < segments; ++i) {
                const double angle = 2 * pi * i / segments;
                const double c = std::cos(angle);
                const double s = std::sin(angle);
                addVertex(mesh, {lower.radius * c, lower.height, lower.radius * s},
                          {lowerNormal.radius * c, lowerNormal.height, lowerNormal.radius * s});
                addVertex(mesh, {upper.radius * c, upper.height, upper.radius * s},
                          {upperNormal.radius * c, upperNormal.height, upperNormal.radius * s});
            }
            for (int i = 0; i < segments; ++i) {
                const std::uint32_t a = base + 2 * static_cast<std::uint32_t>(i);
                const std::uint32_t b = base + 2 * static_cast<std::uint32_t>((i + 1) % segments);
                if (upper.radius > 0) addTriangle(mesh, a, a + 1, b + 1);
                if (lower.radius > 0) addTriangle(mesh, a, b + 1, b);
            }
        }
    }

private:
    int steps_;
    std::vector<ProfilePoint> points_;
};

// ---------------------------------------------------------------- free surfaces

/// A closed surface like a globe: `at(around, along)` with around in 0..1 and along from one pole (0) to the other (1).
void addGlobe(Mesh& mesh, const std::function<Vec3(double, double)>& at, int around, int along) {
    const auto normalAt = [&](double u, double v) {
        constexpr double step = 1e-4;
        const double low = std::max(v - step, 1e-5);
        const double high = std::min(v + step, 1 - 1e-5);
        const double middle = (low + high) / 2;
        return cross(at(u, high) - at(u, low), at(u + step, middle) - at(u - step, middle));
    };
    const Vec3 bottom = at(0, 0);
    const Vec3 top = at(0, 1);
    // All directions around a pole together give the direction of the pole.
    const auto poleNormal = [&](double v) {
        Vec3 sum;
        for (int i = 0; i < around; ++i) sum = sum + normalized(normalAt(static_cast<double>(i) / around, v));
        return sum;
    };
    const std::uint32_t first = addVertex(mesh, bottom, poleNormal(0));
    for (int j = 1; j < along; ++j)
        for (int i = 0; i < around; ++i) {
            const double u = static_cast<double>(i) / around;
            const double v = static_cast<double>(j) / along;
            addVertex(mesh, at(u, v), normalAt(u, v));
        }
    const std::uint32_t last = addVertex(mesh, top, poleNormal(1));
    const auto place = [&](int i, int j) { return first + 1 + static_cast<std::uint32_t>((j - 1) * around + i % around); };
    for (int i = 0; i < around; ++i) {
        addTriangle(mesh, first, place(i, 1), place(i + 1, 1));
        for (int j = 1; j + 1 < along; ++j) {
            addTriangle(mesh, place(i, j), place(i, j + 1), place(i + 1, j + 1));
            addTriangle(mesh, place(i, j), place(i + 1, j + 1), place(i + 1, j));
        }
        addTriangle(mesh, place(i, along - 1), last, place(i + 1, along - 1));
    }
}

void addBall(Mesh& mesh, Vec3 centre, Vec3 radii, int around) {
    addGlobe(
        mesh,
        [=](double u, double v) {
            const double ring = std::sin(pi * v);
            const double angle = 2 * pi * u;
            return centre + Vec3{radii.x * ring * std::cos(angle), -radii.y * std::cos(pi * v), radii.z * ring * std::sin(angle)};
        },
        around, std::max(6, around / 2));
}

/// One place of a limb: the middle line in the plane of the horse's profile, half its width there, and half its thickness across.
struct Rib {
    double x;
    double y;
    double width;
    double thickness;
};

/// Smooth values between the ribs (a cubic through all of them).
double between(const std::vector<Rib>& ribs, double Rib::*value, double t) {
    const double place = t * static_cast<double>(ribs.size() - 1);
    const std::size_t i = std::min(static_cast<std::size_t>(place), ribs.size() - 2);
    const double f = place - static_cast<double>(i);
    const double b = ribs[i].*value;
    const double c = ribs[i + 1].*value;
    const double a = i > 0 ? ribs[i - 1].*value : 2 * b - c;
    const double d = i + 2 < ribs.size() ? ribs[i + 2].*value : 2 * c - b;
    return b + f * ((c - a) + f * ((2 * a - 5 * b + 4 * c - d) + f * (3 * (b - c) + d - a))) / 2;
}

/// A limb with round ends along the ribs. The profile looks towards negative z, x of a rib counts forward.
void addLimb(Mesh& mesh, const std::vector<Rib>& ribs, double side, int around, int along) {
    const auto at = [ribs, side](double u, double v) {
        // The ends are closed like the ends of an egg.
        constexpr double cap = 0.12;
        const double t = std::clamp(v, 0.0, 1.0);
        const double edge = std::min(t, 1 - t);
        const double shrink = edge < cap ? std::sqrt(std::max(0.0, 1 - (1 - edge / cap) * (1 - edge / cap))) : 1;
        constexpr double step = 1e-3;
        const double before = std::max(0.0, t - step);
        const double after = std::min(1.0, t + step);
        const double dx = between(ribs, &Rib::x, after) - between(ribs, &Rib::x, before);
        const double dy = between(ribs, &Rib::y, after) - between(ribs, &Rib::y, before);
        const double n = std::hypot(dx, dy);
        const double angle = 2 * pi * u;
        const double across = shrink * between(ribs, &Rib::width, t) * std::cos(angle);
        const double thick = shrink * between(ribs, &Rib::thickness, t) * std::sin(angle);
        const double x = between(ribs, &Rib::x, t) + across * dy / n;
        const double y = between(ribs, &Rib::y, t) - across * dx / n;
        return Vec3{side + thick, y, -x};
    };
    addGlobe(mesh, at, around, along);
}

/// A piece of a wall around the axis, for the battlements of the rook.
void addMerlon(Mesh& mesh, double inner, double outer, double low, double high, double from, double to, int steps) {
    const auto at = [](double r, double y, double angle) { return Vec3{r * std::cos(angle), y, r * std::sin(angle)}; };
    for (int i = 0; i < steps; ++i) {
        const double a = from + (to - from) * i / steps;
        const double b = from + (to - from) * (i + 1) / steps;
        addQuad(mesh, at(outer, low, a), at(outer, high, a), at(outer, high, b), at(outer, low, b));
        addQuad(mesh, at(inner, low, b), at(inner, high, b), at(inner, high, a), at(inner, low, a));
        addQuad(mesh, at(inner, high, a), at(inner, high, b), at(outer, high, b), at(outer, high, a));
        addQuad(mesh, at(inner, low, a), at(outer, low, a), at(outer, low, b), at(inner, low, b));
    }
    addQuad(mesh, at(inner, low, from), at(inner, high, from), at(outer, high, from), at(outer, low, from));
    addQuad(mesh, at(outer, low, to), at(outer, high, to), at(inner, high, to), at(inner, low, to));
}

void addBox(Mesh& mesh, Vec3 a, Vec3 b) {
    addQuad(mesh, {a.x, a.y, b.z}, {b.x, a.y, b.z}, {b.x, b.y, b.z}, {a.x, b.y, b.z});
    addQuad(mesh, {b.x, a.y, a.z}, {a.x, a.y, a.z}, {a.x, b.y, a.z}, {b.x, b.y, a.z});
    addQuad(mesh, {a.x, a.y, a.z}, {a.x, a.y, b.z}, {a.x, b.y, b.z}, {a.x, b.y, a.z});
    addQuad(mesh, {b.x, a.y, b.z}, {b.x, a.y, a.z}, {b.x, b.y, a.z}, {b.x, b.y, b.z});
    addQuad(mesh, {a.x, b.y, b.z}, {b.x, b.y, b.z}, {b.x, b.y, a.z}, {a.x, b.y, a.z});
    addQuad(mesh, {a.x, a.y, a.z}, {b.x, a.y, a.z}, {b.x, a.y, b.z}, {a.x, a.y, b.z});
}

// ---------------------------------------------------------------- the pieces

/// Every piece stands on the same kind of foot, wider for the more important ones.
Outline foot(int steps, double r) {
    Outline outline(steps);
    outline.start(0, 0).line(r, 0).line(r, 0.05).bulge(0.09, 0.03).curve(r - 0.02, 0.17, r - 0.07, 0.19);
    return outline;
}

Outline pawnOutline(int steps) {
    Outline o = foot(steps, 0.27);
    o.curve(0.12, 0.24, 0.105, 0.52).line(0.18, 0.55).bulge(0.05, 0.015).line(0.09, 0.63).ballTop(0.165, 0.765);
    return o;
}

Outline rookOutline(int steps) {
    Outline o = foot(steps, 0.32);
    o.curve(0.19, 0.27, 0.185, 0.68).curve(0.19, 0.74, 0.265, 0.77).line(0.265, 0.9).line(0.19, 0.9).line(0.19, 0.86).line(0, 0.86);
    return o;
}

Outline bishopOutline(int steps) {
    Outline o = foot(steps, 0.31);
    o.curve(0.12, 0.3, 0.105, 0.78).line(0.2, 0.81).bulge(0.05, 0.015).line(0.12, 0.9).line(0, 0.9);
    return o;
}

Outline queenOutline(int steps) {
    Outline o = foot(steps, 0.35);
    o.curve(0.13, 0.34, 0.12, 1.0).line(0.215, 1.03).bulge(0.055, 0.015).line(0.13, 1.12);
    o.curve(0.16, 1.28, 0.25, 1.4).line(0.21, 1.41).curve(0.12, 1.36, 0, 1.38);
    return o;
}

Outline kingOutline(int steps) {
    Outline o = foot(steps, 0.36);
    o.curve(0.14, 0.36, 0.13, 1.06).line(0.225, 1.09).bulge(0.06, 0.015).line(0.14, 1.18);
    o.curve(0.15, 1.3, 0.215, 1.44).curve(0.2, 1.5, 0, 1.53);
    return o;
}

/// The head of the bishop with the slanting cut.
void addMitre(Mesh& mesh, int around) {
    const auto at = [](double u, double v) {
        const double angle = 2 * pi * u;
        const double ring = std::sin(pi * v);
        const double height = 0.86 + 0.42 * (1 - std::cos(pi * v)) / 2;
        const double radius = 0.17 * ring * (1.06 - 0.32 * v * v);
        const Vec3 p{radius * std::cos(angle), height, -radius * std::sin(angle)};
        // A plane that rises towards the back; the cut is only on the front half.
        const double away = (p.y - 1.11) - 0.95 * (p.z + 0.02);
        const double slope = std::clamp((-p.z + 0.04) / 0.14, 0.0, 1.0);
        const double front = slope * slope * (3 - 2 * slope);
        const double cut = 0.4 * front * std::exp(-away * away / (2 * 0.024 * 0.024));
        return Vec3{p.x * (1 - cut), p.y, p.z * (1 - cut)};
    };
    addGlobe(mesh, [&](double u, double v) { return at(-u, v); }, around * 3 / 2, around * 3 / 2);
}

/// The angle between the forward direction and the nose of the knight.
constexpr double knightTurn = 60 * pi / 180;

void addKnight(Mesh& mesh, int around, int steps) {
    Outline o = foot(steps, 0.32);
    o.curve(0.24, 0.24, 0.23, 0.27).line(0, 0.29);
    o.turn(mesh, around);
    const std::size_t body = mesh.vertices.size();
    const int limb = std::max(12, around / 2);
    // The neck, from the chest up to the poll.
    addLimb(mesh, {{0.0, 0.2, 0.2, 0.19}, {-0.035, 0.42, 0.205, 0.18}, {-0.075, 0.66, 0.175, 0.15}, {-0.04, 0.88, 0.14, 0.13}, {0.03, 1.02, 0.095, 0.115}},
            0, limb, limb);
    // The head, from behind the ears down to the nose.
    addLimb(mesh, {{-0.05, 1.04, 0.09, 0.105}, {0.06, 0.99, 0.135, 0.13}, {0.17, 0.89, 0.12, 0.115}, {0.27, 0.78, 0.085, 0.095}, {0.34, 0.7, 0.075, 0.09}},
            0, limb, limb);
    // The mane, a narrow ridge along the back of the neck.
    addLimb(mesh, {{0.06, 1.12, 0.05, 0.025}, {-0.08, 1.09, 0.06, 0.03}, {-0.18, 0.93, 0.06, 0.03}, {-0.24, 0.72, 0.055, 0.03}, {-0.235, 0.48, 0.045, 0.028}},
            0, limb, limb);
    for (double side : {-1.0, 1.0}) {
        addLimb(mesh, {{-0.02, 1.06, 0.04, 0.03}, {-0.03, 1.14, 0.034, 0.025}, {-0.015, 1.23, 0.012, 0.012}}, side * 0.07, std::max(8, limb / 2), 10);
        addBall(mesh, {side * 0.116, 0.985, -0.11}, {0.018, 0.022, 0.022}, 8);
    }
    // Turned to the side, so that the players see the head from the side and not only the neck from behind.
    const auto sine = static_cast<float>(std::sin(knightTurn)), cosine = static_cast<float>(std::cos(knightTurn));
    for (std::size_t i = body; i < mesh.vertices.size(); ++i) {
        for (std::array<float, 3>* v : {&mesh.vertices[i].position, &mesh.vertices[i].normal}) {
            const float x = (*v)[0], z = (*v)[2];
            (*v)[0] = x * cosine + z * sine;
            (*v)[2] = z * cosine - x * sine;
        }
    }
}

int curveSteps(Detail detail) { return detail == Detail::Low ? 3 : detail == Detail::Normal ? 6 : 10; }
int roundSteps(Detail detail) { return detail == Detail::Low ? 16 : detail == Detail::Normal ? 32 : 64; }

}  // namespace

Mesh pieceMesh(Kind kind, Detail detail) {
    Mesh mesh;
    const int steps = curveSteps(detail);
    const int around = roundSteps(detail);
    switch (kind) {
        case Kind::Pawn: pawnOutline(steps).turn(mesh, around); break;
        case Kind::Rook: {
            rookOutline(steps).turn(mesh, around);
            constexpr int merlons = 6;
            for (int i = 0; i < merlons; ++i) {
                const double middle = 2 * pi * i / merlons;
                addMerlon(mesh, 0.192, 0.263, 0.88, 1.01, middle - 0.34, middle + 0.34, std::max(2, around / 12));
            }
            break;
        }
        case Kind::Knight: addKnight(mesh, around, steps); break;
        case Kind::Bishop:
            bishopOutline(steps).turn(mesh, around);
            addMitre(mesh, around);
            addBall(mesh, {0, 1.3, 0}, {0.045, 0.045, 0.045}, std::max(8, around / 3));
            break;
        case Kind::Queen: {
            queenOutline(steps).turn(mesh, around);
            constexpr int points = 9;
            for (int i = 0; i < points; ++i) {
                const double angle = 2 * pi * i / points;
                addBall(mesh, {0.225 * std::cos(angle), 1.43, 0.225 * std::sin(angle)}, {0.045, 0.05, 0.045}, std::max(8, around / 4));
            }
            addBall(mesh, {0, 1.42, 0}, {0.085, 0.09, 0.085}, std::max(8, around / 2));
            break;
        }
        case Kind::King:
            kingOutline(steps).turn(mesh, around);
            addBox(mesh, {-0.035, 1.5, -0.035}, {0.035, 1.74, 0.035});
            addBox(mesh, {-0.095, 1.59, -0.034}, {0.095, 1.66, 0.034});
            break;
        case Kind::None: break;
    }
    return mesh;
}

double pieceHeight(Kind kind) {
    switch (kind) {
        case Kind::Pawn: return 0.93;
        case Kind::Knight: return 1.24;
        case Kind::Bishop: return 1.345;
        case Kind::Rook: return 1.01;
        case Kind::Queen: return 1.51;
        case Kind::King: return 1.74;
        case Kind::None: break;
    }
    return 0;
}

std::vector<ProfilePoint> pawnProfile() { return pawnOutline(8).points(); }

Mesh boxMesh(Vec3 low, Vec3 high) {
    Mesh mesh;
    addBox(mesh, low, high);
    return mesh;
}

std::optional<double> hit(const Mesh& mesh, const Ray& ray) {
    std::optional<double> nearest;
    for (std::size_t i = 0; i + 2 < mesh.indices.size(); i += 3) {
        const Vec3 a = unpacked(mesh.vertices[mesh.indices[i]].position);
        const Vec3 ab = unpacked(mesh.vertices[mesh.indices[i + 1]].position) - a;
        const Vec3 ac = unpacked(mesh.vertices[mesh.indices[i + 2]].position) - a;
        const Vec3 p = cross(ray.direction, ac);
        const double determinant = dot(ab, p);
        if (std::abs(determinant) < 1e-14) continue;
        const Vec3 t = ray.origin - a;
        const double u = dot(t, p) / determinant;
        if (u < 0 || u > 1) continue;
        const Vec3 q = cross(t, ab);
        const double v = dot(ray.direction, q) / determinant;
        if (v < 0 || u + v > 1) continue;
        const double distance = dot(ac, q) / determinant;
        if (distance > 0 && (!nearest || distance < *nearest)) nearest = distance;
    }
    return nearest;
}

}  // namespace scene
