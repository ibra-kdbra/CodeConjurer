#include "trig/curve.hpp"

#include <algorithm>
#include <cmath>

namespace trig {

namespace {

constexpr double quarter = pi / 2;   // of a turn: extremes, turning points, zeros and poles are all at multiples of it
constexpr double tolerance = 0.1;    // pixels between the drawn line and the curve
constexpr double margin = 12;        // pixels outside the plot, so that the ends of thick lines cannot be seen
constexpr double longest = 1e9;      // pixels of a straight piece; a longer one could not be cut exactly at the edges of the plot
constexpr int deepest = 60;

double cross(Point a, Point b) { return a.x * b.y - a.y * b.x; }
double dot(Point a, Point b) { return a.x * b.x + a.y * b.y; }
Point minus(Point a, Point b) { return {a.x - b.x, a.y - b.y}; }

/// The graphs of the inverse functions are those of sine, cosine and tangent with exchanged axes. Drawn that way they have no place with an
/// infinite slope and reach their ends exactly. So a curve is (t, wave(t)) or (wave(t), t).
///
/// The steep parts of the tangent are drawn from their values, too: where the value is v, the pole is atan(1 / v) away. Calculated from x,
/// two neighbouring numbers could be many pixels apart there, and the pole would not be where it is.
class Tracer {
public:
    Tracer(Function f, const Frame& frame)
        : wave_(f == Function::Sin || f == Function::Asin   ? Function::Sin
                : f == Function::Cos || f == Function::Acos ? Function::Cos
                                                            : Function::Tan),
          function_(f),
          path_(isInverse(f) ? Path::Mirrored : f == Function::Tan ? Path::Branch : Path::Wave),
          frame_(frame),
          visible_(frame.plot.grown(margin)) {}

    std::vector<Line> run() {
        if (frame_.plot.empty()) return {};
        // The visible range of t and of the values.
        double low = frame_.planeX(visible_.x), high = frame_.planeX(visible_.right());
        double floor = frame_.planeY(visible_.bottom()), ceiling = frame_.planeY(visible_.y);
        const bool mirrored = path_ == Path::Mirrored;
        if (mirrored) {
            std::swap(low, floor);
            std::swap(high, ceiling);
            low = std::max(low, function_ == Function::Acos ? 0.0 : -quarter);
            high = std::min(high, function_ == Function::Acos ? pi : quarter);
        }
        if (low > high) return {};
        if (!mirrored && pi * frame_.scaleX < 1) {
            columns(floor, ceiling);
        } else if (path_ == Path::Branch) {
            for (double k = std::floor(low / pi); k <= std::ceil(high / pi); ++k) branch(k, floor, ceiling);
        } else {
            for (double k = std::floor(low / quarter); k * quarter < high; ++k) {
                const double from = std::max(low, k * quarter);
                const double to = std::min(high, (k + 1) * quarter);
                if (from < to) piece(from, to, at(from), at(to), 0);
            }
        }
        return std::move(lines_);
    }

private:
    enum class Path {
        Wave,      // (t, wave(t))
        Mirrored,  // (wave(t), t)
        Branch,    // t is counted from the middle of a branch of the tangent
        Flank      // t is the value of the tangent
    };

    double value(double t) const { return wave_ == Function::Sin ? std::sin(t) : wave_ == Function::Cos ? std::cos(t) : std::tan(t); }

    Point at(double t) const {
        switch (path_) {
            case Path::Wave: return {frame_.pixelX(t), frame_.pixelY(value(t))};
            case Path::Mirrored: return {frame_.pixelX(value(t)), frame_.pixelY(t)};
            case Path::Branch: return {origin_ + t * frame_.scaleX, frame_.pixelY(value(t))};
            default: return {origin_ - std::atan(1 / t) * frame_.scaleX, frame_.pixelY(t)};
        }
    }

    /// The direction of the curve in pixels.
    Point direction(double t) const {
        if (path_ == Path::Flank) return {frame_.scaleX / (1 + t * t), -frame_.scaleY};
        double slope = 0;
        if (wave_ == Function::Sin) {
            slope = std::cos(t);
        } else if (wave_ == Function::Cos) {
            slope = -std::sin(t);
        } else {
            const double v = std::tan(t);
            slope = 1 + v * v;
        }
        return path_ == Path::Mirrored ? Point{slope * frame_.scaleX, -frame_.scaleY} : Point{frame_.scaleX, -slope * frame_.scaleY};
    }

    /// The part of the tangent between two poles: from below up to the value -1, the flat middle, and from 1 upwards.
    void branch(double k, double floor, double ceiling) {
        const double left = frame_.pixelOfPi(k - 0.5), right = frame_.pixelOfPi(k + 0.5);
        if (right < visible_.x || left > visible_.right()) return;
        path_ = Path::Flank;
        origin_ = left;
        const Point lower = at(-1);
        if (floor < -1) piece(floor, -1, at(floor), lower, 0);
        origin_ = right;
        const Point upper = at(1);
        path_ = Path::Branch;
        origin_ = frame_.pixelOfPi(k);
        piece(-quarter / 2, quarter / 2, lower, upper, 0);
        path_ = Path::Flank;
        origin_ = right;
        if (ceiling > 1) piece(1, ceiling, upper, at(ceiling), 0);
    }

    /// Between two multiples of a quarter turn the curve only rises or only falls, and bends to one side only. So it stays inside the
    /// rectangle of its ends, and inside the triangle of the chord and the tangents at both ends.
    void piece(double from, double to, Point a, Point b, int depth) {
        if (std::max(a.x, b.x) < visible_.x || std::min(a.x, b.x) > visible_.right() || std::max(a.y, b.y) < visible_.y ||
            std::min(a.y, b.y) > visible_.bottom())
            return;
        const double middle = from + (to - from) / 2;
        if (depth >= deepest || middle <= from || middle >= to || straight(a, b, direction(from), direction(to))) {
            add(a, b);
            return;
        }
        const Point c = at(middle);
        piece(from, middle, a, c, depth + 1);
        piece(middle, to, c, b, depth + 1);
    }

    static bool straight(Point a, Point b, Point tangentA, Point tangentB) {
        const Point chord = minus(b, a);
        const double length = std::hypot(chord.x, chord.y);
        if (length <= tolerance) return true;
        if (length > longest) return false;
        double smaller = 1;
        for (Point tangent : {tangentA, tangentB}) {
            const double along = dot(tangent, chord);
            if (along <= 0) return false;
            smaller = std::min(smaller, std::abs(cross(tangent, chord)) / along);
        }
        return length * smaller <= tolerance;  // not less than the height of the triangle
    }

    /// Adds the visible part of a straight line and joins it to the last one if they touch.
    void add(Point a, Point b) {
        double from = 0;
        double to = 1;
        const Point d = minus(b, a);
        const auto cut = [&](double start, double change, double low, double high) {
            if (change == 0) return start >= low && start <= high;
            double enter = (low - start) / change;
            double leave = (high - start) / change;
            if (enter > leave) std::swap(enter, leave);
            from = std::max(from, enter);
            to = std::min(to, leave);
            return from <= to;
        };
        if (!cut(a.x, d.x, visible_.x, visible_.right()) || !cut(a.y, d.y, visible_.y, visible_.bottom())) return;
        const Point first = from > 0 ? Point{a.x + d.x * from, a.y + d.y * from} : a;
        const Point second = to < 1 ? Point{a.x + d.x * to, a.y + d.y * to} : b;
        const bool joined = !lines_.empty() && lines_.back().back().x == first.x && lines_.back().back().y == first.y;
        if (!joined) lines_.push_back({first});
        lines_.back().push_back(second);
    }

    /// Many waves in one pixel: the picture of the curve is a band.
    void columns(double floor, double ceiling) {
        const int count = static_cast<int>(std::ceil(frame_.plot.width));
        const double top = std::max(frame_.pixelY(ceiling), visible_.y);
        const double bottom = std::min(frame_.pixelY(floor), visible_.bottom());
        bool upwards = false;
        for (int column = 0; column < count; ++column) {
            const double x = frame_.plot.x + column + 0.5;
            if (wave_ == Function::Tan) {
                // Every column has a pole, so all values are there.
                lines_.push_back({{x, top}, {x, bottom}});
                continue;
            }
            const auto [low, high] = rangeOf(frame_.planeX(x - 0.5), frame_.planeX(x + 0.5));
            Point first{x, frame_.pixelY(high)};
            Point second{x, frame_.pixelY(low)};
            if (upwards) std::swap(first, second);
            upwards = !upwards;
            if (previous_) add(*previous_, first);
            add(first, second);
            previous_ = second;
        }
    }

    /// The smallest and the largest value of sine or cosine from t = a to t = b.
    std::pair<double, double> rangeOf(double a, double b) const {
        double low = std::min(value(a), value(b));
        double high = std::max(value(a), value(b));
        const double firstTop = wave_ == Function::Sin ? quarter : 0;
        const auto contains = [&](double place) { return std::floor((b - place) / (2 * pi)) >= std::ceil((a - place) / (2 * pi)); };
        if (contains(firstTop)) high = 1;
        if (contains(firstTop + pi)) low = -1;
        return {low, high};
    }

    Function wave_;
    Function function_;
    Path path_;
    double origin_ = 0;  // the middle or the pole of the branch, in pixels
    Frame frame_;
    Rect visible_;
    std::vector<Line> lines_;
    std::optional<Point> previous_;
};

}  // namespace

std::vector<Line> curveLines(Function f, const Frame& frame) { return Tracer(f, frame).run(); }

}  // namespace trig
