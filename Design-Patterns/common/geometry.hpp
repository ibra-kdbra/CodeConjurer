#pragma once

#include <iosfwd>

namespace patterns {

/// A place in the plane, or the way from one place to another.
struct Point {
    double x = 0;
    double y = 0;
};

constexpr Point operator+(Point a, Point b) { return {a.x + b.x, a.y + b.y}; }
constexpr Point operator-(Point a, Point b) { return {a.x - b.x, a.y - b.y}; }
constexpr Point operator-(Point a) { return {-a.x, -a.y}; }
constexpr Point operator*(Point a, double factor) { return {a.x * factor, a.y * factor}; }
constexpr Point operator*(double factor, Point a) { return a * factor; }
/// Division by 0 gives infinity or nan.
constexpr Point operator/(Point a, double divisor) { return {a.x / divisor, a.y / divisor}; }
constexpr Point& operator+=(Point& a, Point b) { return a = a + b; }
constexpr Point& operator-=(Point& a, Point b) { return a = a - b; }
constexpr bool operator==(Point a, Point b) { return a.x == b.x && a.y == b.y; }
constexpr bool operator!=(Point a, Point b) { return !(a == b); }

/// Writes "(1.5, 2)" with as many digits as are needed to read the same point again.
std::ostream& operator<<(std::ostream& out, Point point);

/// Reads what << writes. If that fails, `point` keeps its value and the stream has failed.
std::istream& operator>>(std::istream& in, Point& point);

/// An upright rectangle. The left and the lower edge belong to it, the right and the upper edge
/// do not, so that rectangles side by side share no point. "Lower" means the smaller y.
class Rectangle {
public:
    Rectangle() = default;

    /// Throws std::invalid_argument if width or height is negative or no number.
    static Rectangle from_size(Point origin, double width, double height);
    /// Any two opposite corners, in any order.
    static Rectangle from_corners(Point a, Point b);

    Point origin() const { return low_; }
    Point far_corner() const { return high_; }
    double left() const { return low_.x; }
    double right() const { return high_.x; }
    double bottom() const { return low_.y; }
    double top() const { return high_.y; }
    double width() const { return high_.x - low_.x; }
    double height() const { return high_.y - low_.y; }
    bool empty() const { return !(low_.x < high_.x && low_.y < high_.y); }

    void move_to(Point origin);
    void move_by(Point way);

    bool contains(Point point) const;
    /// The common part; empty if there is none.
    Rectangle intersection(const Rectangle& other) const;
    /// The smallest rectangle around both. An empty one adds nothing.
    Rectangle united(const Rectangle& other) const;

    friend bool operator==(const Rectangle& a, const Rectangle& b) { return a.low_ == b.low_ && a.high_ == b.high_; }
    friend bool operator!=(const Rectangle& a, const Rectangle& b) { return !(a == b); }

private:
    Rectangle(Point low, Point high) : low_(low), high_(high) {}

    Point low_;
    Point high_;
};

}  // namespace patterns
