#pragma once

#include <algorithm>

#include "verlet/vec2.hpp"

namespace verlet::viewer {

/// Says which part of the box the window shows. One scale for both directions, so a disc is always round.
class Camera {
public:
    static constexpr double margin = 1.05;  ///< fit() leaves a little space around the box

    Camera(Vec2 window, Vec2 box) : window_(window), box_(box) { fit(); }

    void fit() {
        centre_ = box_ * 0.5;
        scale_ = fitting_scale();
        fitted_ = true;
    }

    /// Fits again if nobody has moved the view since. Otherwise the point in the middle and the scale stay.
    void resize(Vec2 window) {
        window_ = {std::max(window.x, 1.0), std::max(window.y, 1.0)};
        if (fitted_) fit();
    }

    void drag(Vec2 pixels) {
        centre_ = limited(centre_ - pixels * (1.0 / scale_));
        fitted_ = false;
    }

    /// Changes the scale, but what lies under `pixel` stays there.
    void zoom(double factor, Vec2 pixel) {
        const Vec2 fixed = to_world(pixel);
        scale_ = std::clamp(scale_ * factor, 0.1 * fitting_scale(), 1000.0 * fitting_scale());
        centre_ = limited(fixed - (pixel - window_ * 0.5) * (1.0 / scale_));
        fitted_ = false;
    }

    Vec2 to_world(Vec2 pixel) const { return centre_ + (pixel - window_ * 0.5) * (1.0 / scale_); }
    Vec2 to_pixel(Vec2 point) const { return (point - centre_) * scale_ + window_ * 0.5; }

    Vec2 centre() const { return centre_; }
    Vec2 window() const { return window_; }
    double scale() const { return scale_; }  ///< pixels per length unit

private:
    double fitting_scale() const { return std::min(window_.x / box_.x, window_.y / box_.y) / margin; }

    /// The middle of the window never leaves the box, so nobody can lose it.
    Vec2 limited(Vec2 centre) const {
        return {std::clamp(centre.x, 0.0, box_.x), std::clamp(centre.y, 0.0, box_.y)};
    }

    Vec2 window_;
    Vec2 box_;
    Vec2 centre_;
    double scale_ = 1.0;
    bool fitted_ = true;
};

}  // namespace verlet::viewer
