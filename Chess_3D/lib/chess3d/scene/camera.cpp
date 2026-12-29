#include "chess3d/scene/camera.hpp"

#include <algorithm>
#include <tuple>

namespace scene {

namespace {

const double halfAngle = std::tan(18 * pi / 180);  // of the shorter side of the picture
constexpr double closest = boundingRadius + 0.6;

/// Half the size of the picture at distance 1.
std::pair<double, double> openingFor(double aspect) {
    return aspect >= 1 ? std::pair{halfAngle * aspect, halfAngle} : std::pair{halfAngle, halfAngle / aspect};
}

double aspectOf(const Rect& area) { return area.width > 0 && area.height > 0 ? area.width / area.height : 1; }

/// The angle between -pi and pi that means the same direction.
double wrapped(double angle) { return std::remainder(angle, 2 * pi); }

}  // namespace

double View::standardDistance(double aspect) {
    const auto [tanX, tanY] = openingFor(aspect);
    const Vec3 forward{0, -std::sin(standardAngle), -std::cos(standardAngle)};
    const Vec3 up{0, std::cos(standardAngle), -std::sin(standardAngle)};
    double distance = closest;
    const auto include = [&, tx = tanX, ty = tanY](Vec3 p) {
        // The point is inside when |x| <= margin * tanX * depth, and depth grows with the distance.
        constexpr double margin = 0.95;
        const double depth = dot(p, forward);
        distance = std::max({distance, std::abs(p.x) / (margin * tx) - depth, std::abs(dot(p, up)) / (margin * ty) - depth});
    };
    for (double x : {-1.0, 1.0}) {
        for (double z : {-1.0, 1.0}) {
            include({x * boardHalf, 0, z * boardHalf});
            include({x * boardHalf, -boardThickness, z * boardHalf});
            include({x * 3.9, tallestPiece, z * 3.9});
        }
    }
    return distance;
}

double View::nearestZoom(double aspect) { return closest / standardDistance(aspect); }

View::View(const Viewpoint& from, const Rect& area) : area_(area) {
    const double aspect = aspectOf(area);
    std::tie(tanX_, tanY_) = openingFor(aspect);
    distance_ = std::max(closest, from.zoom * standardDistance(aspect));
    const Vec3 outward{std::sin(from.turn), 0, std::cos(from.turn)};
    eye_ = (outward * std::cos(from.height) + Vec3{0, std::sin(from.height), 0}) * distance_;
    forward_ = eye_ * (-1 / distance_);
    right_ = {outward.z, 0, -outward.x};
    up_ = cross(right_, forward_);
}

std::optional<std::pair<double, double>> View::project(Vec3 point) const {
    const Vec3 d = point - eye_;
    const double depth = dot(d, forward_);
    if (depth <= 1e-9) return std::nullopt;
    const double x = dot(d, right_) / (depth * tanX_);
    const double y = dot(d, up_) / (depth * tanY_);
    return std::pair{area_.x + (x + 1) / 2 * area_.width, area_.y + (1 - y) / 2 * area_.height};
}

std::optional<Ray> View::rayThrough(double px, double py) const {
    if (!area_.contains(px, py)) return std::nullopt;
    const double x = (px - area_.x) / area_.width * 2 - 1;
    const double y = 1 - (py - area_.y) / area_.height * 2;
    return Ray{eye_, normalized(forward_ + right_ * (x * tanX_) + up_ * (y * tanY_))};
}

void View::matrix(float out[16]) const {
    const double n = nearLimit();
    const double f = farLimit();
    const double c = (f + n) / (f - n);
    const double d = -2 * f * n / (f - n);
    const auto column = [&](int i, double r, double u, double w) {
        out[4 * i] = static_cast<float>(r / tanX_);
        out[4 * i + 1] = static_cast<float>(u / tanY_);
        out[4 * i + 2] = static_cast<float>(w * c + (i == 3 ? d : 0));
        out[4 * i + 3] = static_cast<float>(w);
    };
    column(0, right_.x, up_.x, forward_.x);
    column(1, right_.y, up_.y, forward_.y);
    column(2, right_.z, up_.z, forward_.z);
    column(3, -dot(right_, eye_), -dot(up_, eye_), -dot(forward_, eye_));
}

void Camera::glideTo(Viewpoint target, double time, bool animate) {
    now_.turn = wrapped(now_.turn);
    if (!animate) {
        target.turn = wrapped(target.turn);
        now_ = target;
        glide_.reset();
        return;
    }
    target.turn = now_.turn + wrapped(target.turn - now_.turn);
    glide_ = Glide{now_, target, time};
}

void Camera::lookFrom(chess::Color side, double time, bool animate) {
    glideTo({side == chess::Color::White ? 0 : pi, standardAngle, 1}, time, animate);
}

void Camera::lookFromOtherSide(double time, bool animate) {
    Viewpoint target = glide_ ? glide_->to : now_;
    target.turn += pi;
    glideTo(target, time, animate);
}

void Camera::turnBy(double turn, double height) {
    glide_.reset();
    now_.turn = wrapped(now_.turn + turn);
    now_.height = std::clamp(now_.height + height, lowestAngle, steepestAngle);
}

void Camera::zoomBy(double factor, double aspect) {
    if (!(factor > 0) || !std::isfinite(factor)) return;
    const auto change = [&](double& zoom) { zoom = std::clamp(zoom * factor, View::nearestZoom(aspect), farthestZoom); };
    change(now_.zoom);
    if (glide_) {
        change(glide_->from.zoom);
        change(glide_->to.zoom);
    }
}

void Camera::limitZoom(double aspect) { zoomBy(1, aspect); }

bool Camera::advance(double time) {
    if (!glide_) return false;
    const double t = std::clamp((time - glide_->start) / turnSeconds, 0.0, 1.0);
    const double s = t * t * (3 - 2 * t);
    const Viewpoint& a = glide_->from;
    const Viewpoint& b = glide_->to;
    now_ = {a.turn + (b.turn - a.turn) * s, a.height + (b.height - a.height) * s, a.zoom + (b.zoom - a.zoom) * s};
    if (t >= 1) {
        now_ = b;
        now_.turn = wrapped(now_.turn);
        glide_.reset();
    }
    return moving();
}

}  // namespace scene
