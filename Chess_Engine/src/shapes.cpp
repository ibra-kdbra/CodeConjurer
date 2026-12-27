#include "shapes.hpp"

#include <algorithm>
#include <cmath>

namespace Chess
{

static constexpr double pi = 3.14159265358979;

Path& Path::line(double x, double y) {
   points_.push_back({ x, y });
   return *this;
}

Path& Path::curve(double x1, double y1, double x2, double y2, double x, double y) {
   constexpr int steps = 12;
   const Point p = points_.back();
   for (int i = 1; i <= steps; ++i) {
      const double t = double(i) / steps, u = 1 - t;
      const double a = u * u * u, b = 3 * u * u * t, c = 3 * u * t * t, d = t * t * t;
      points_.push_back({ a * p.x + b * x1 + c * x2 + d * x, a * p.y + b * y1 + c * y2 + d * y });
   }
   return *this;
}

Path& Path::arc(double x, double y, double rx, double ry, double from, double to) {
   const int steps = std::max(1, int(std::abs(to - from) / 10));
   for (int i = 0; i <= steps; ++i) {
      const double angle = (from + (to - from) * i / steps) * pi / 180;
      points_.push_back({ x + rx * std::cos(angle), y + ry * std::sin(angle) });
   }
   return *this;
}

Outline Path::mirrored(double axis) const {
   Outline res = points_;
   for (auto p = points_.rbegin(); p != points_.rend(); ++p) res.push_back({ 2 * axis - p->x, p->y });
   return res;
}

Outline ellipse(double x, double y, double rx, double ry) {
   return Path(x + rx, y).arc(x, y, rx, ry, 0, 360).points();
}

Shape::Shape(const Outline& points, bool closed, double width) : closed_{ closed }, half_width_{ width / 2 } {
   for (size_t i = 0; i < points.size(); ++i) {
      const Point a = points[i];
      left = std::min(left, a.x - half_width_), right  = std::max(right, a.x + half_width_);
      top  = std::min(top, a.y - half_width_),  bottom = std::max(bottom, a.y + half_width_);
      // The last edge of an outline goes back to the first point. A line that is a
      // single point has an edge without length, which makes a dot.
      if (i + 1 == points.size() && !closed && i > 0) break;
      const Point b = points[(i + 1) % points.size()];
      const double dx = b.x - a.x, dy = b.y - a.y, length2 = dx * dx + dy * dy;
      edges_.push_back({ a, dx, dy, length2 > 0 ? 1 / length2 : 0 });
   }
}

double Shape::distance(Point p) const {
   double nearest = 1e18;
   bool inside = false;
   for (const Edge& e: edges_) {
      const double x = p.x - e.from.x, y = p.y - e.from.y;
      const double t = std::clamp((x * e.dx + y * e.dy) * e.inverse_length2, 0.0, 1.0);
      const double to_x = x - t * e.dx, to_y = y - t * e.dy;
      nearest = std::min(nearest, to_x * to_x + to_y * to_y);
      // Does the edge cross the half-line that goes from the point to the right?
      if (closed_ && (y < 0) != (y < e.dy) && x < e.dx * y / e.dy) inside = !inside;
   }
   const double res = std::sqrt(nearest);
   return (inside ? -res : res) - half_width_;
}

double coverage(double distance) { return std::clamp(0.5 - distance, 0.0, 1.0); }

Canvas::Canvas(int width, int height)
   : width_{ width }, height_{ height }, pixels_(size_t(width) * size_t(height)) {}

void Canvas::blend(int x, int y, Rgb color, double opacity) {
   Pixel& p = pixels_[size_t(y) * width_ + x];
   const double total = opacity + p.opacity * (1 - opacity);
   if (total <= 0) return;
   const double k = opacity / total;
   p.r += (color.r - p.r) * k;
   p.g += (color.g - p.g) * k;
   p.b += (color.b - p.b) * k;
   p.opacity = total;
}

Bitmap Canvas::bitmap(Rgb invisible) const {
   Bitmap res{ width_, height_, {} };
   res.rgba.reserve(4 * pixels_.size());
   const auto add = [&](double value) { res.rgba.push_back(uint8_t(std::lround(value))); };
   for (const Pixel& p: pixels_) {
      const bool visible = p.opacity > 0;
      add(visible ? p.r : invisible.r);
      add(visible ? p.g : invisible.g);
      add(visible ? p.b : invisible.b);
      add(255 * p.opacity);
   }
   return res;
}

} // namespace Chess
