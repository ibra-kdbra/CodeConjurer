// The eye that looks at the board, how it moves, and the way between points in space and points in the window.
#pragma once

#include <optional>

#include "chess3d/rules/move.hpp"
#include "chess3d/scene/board.hpp"

namespace scene {

/// Where the eye is. It always looks at the middle of the board.
struct Viewpoint {
    double turn = 0;    // around the board: 0 on White's side, pi on Black's side
    double height = 0;  // the angle above the board
    double zoom = 1;    // distance as a multiple of the one that shows the whole board in the standard view
};

constexpr double lowestAngle = 8 * pi / 180;
constexpr double steepestAngle = 89 * pi / 180;
constexpr double standardAngle = 46 * pi / 180;
constexpr double farthestZoom = 1.6;

/// The view for one shape of the picture: everything needed to project a point or to send a ray through a pixel.
class View {
public:
    View(const Viewpoint& from, const Rect& area);

    /// The place of a point in the window, in pixels; empty for points behind the eye.
    std::optional<std::pair<double, double>> project(Vec3 point) const;
    /// The ray from the eye through a place in the window; empty outside the area of the picture.
    std::optional<Ray> rayThrough(double px, double py) const;
    /// How far a point lies in front of the eye, measured along the direction of view.
    double depthOf(Vec3 point) const { return dot(point - eye_, forward_); }

    Vec3 eye() const { return eye_; }
    Vec3 right() const { return right_; }
    Vec3 up() const { return up_; }
    Vec3 forward() const { return forward_; }
    double distance() const { return distance_; }
    double nearLimit() const { return distance_ - boundingRadius; }
    double farLimit() const { return distance_ + boundingRadius; }
    const Rect& area() const { return area_; }

    /// Column by column, as OpenGL wants it: from space to the cube -1..1.
    void matrix(float out[16]) const;

    /// The distance at zoom 1: the whole board with all pieces is in the picture in the standard view.
    static double standardDistance(double aspect);
    /// The smallest zoom that is allowed. The eye stays outside the ball around board and pieces.
    static double nearestZoom(double aspect);

private:
    Rect area_;
    Vec3 eye_;
    Vec3 right_;
    Vec3 up_;
    Vec3 forward_;
    double distance_ = 0;
    double tanX_ = 0;  // half the width of the picture at distance 1
    double tanY_ = 0;
};

/// The eye with its movements. All times are in seconds of any steady clock.
class Camera {
public:
    static constexpr double turnSeconds = 0.7;

    explicit Camera(const Viewpoint& start = {0, standardAngle, 1}) : now_(start) {}

    const Viewpoint& viewpoint() const { return now_; }
    /// Glides to the standard view from the side of one player, the shorter way round.
    void lookFrom(chess::Color side, double time, bool animate = true);
    /// Glides to the other side of the board; angle and zoom stay.
    void lookFromOtherSide(double time, bool animate = true);
    /// Turns by an angle at once. A glide that is under way ends here.
    void turnBy(double turn, double height);
    /// Changes the distance by a factor, within the limits for this shape of the picture.
    void zoomBy(double factor, double aspect);
    /// Keeps the zoom inside the limits after the shape of the picture has changed.
    void limitZoom(double aspect);
    /// Moves on. True while a glide is under way.
    bool advance(double time);
    bool moving() const { return glide_.has_value(); }

private:
    struct Glide {
        Viewpoint from;
        Viewpoint to;
        double start = 0;
    };

    void glideTo(Viewpoint target, double time, bool animate);

    Viewpoint now_;
    std::optional<Glide> glide_;
};

}  // namespace scene
