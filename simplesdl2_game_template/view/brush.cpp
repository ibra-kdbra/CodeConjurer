#include <SDL.h>

#include <algorithm>
#include <cmath>

#include "look.hpp"
#include "strokes.hpp"

namespace muster {
namespace {

int pixel(double v) { return static_cast<int>(std::floor(std::clamp(v, -1e6, 1e6) + 0.5)); }

SDL_Rect pixels(const Rect& r) {
    return {pixel(r.left), pixel(r.top), pixel(r.right) - pixel(r.left), pixel(r.bottom) - pixel(r.top)};
}

}  // namespace

void Brush::use(std::uint32_t colour, double strength) {
    SDL_SetRenderDrawBlendMode(renderer_, strength < 1 ? SDL_BLENDMODE_BLEND : SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(renderer_, static_cast<Uint8>(colour >> 16), static_cast<Uint8>(colour >> 8), static_cast<Uint8>(colour),
                           static_cast<Uint8>(std::clamp(strength, 0.0, 1.0) * 255 + 0.5));
}

void Brush::fill(const Rect& area, std::uint32_t colour, double strength) {
    const SDL_Rect r = pixels(area);
    if (r.w <= 0 || r.h <= 0) return;
    use(colour, strength);
    SDL_RenderFillRect(renderer_, &r);
}

void Brush::frame(const Rect& area, double thickness, std::uint32_t colour) {
    const double t = std::min({std::max(1.0, thickness), area.width() / 2, area.height() / 2});
    fill({area.left, area.top, area.right, area.top + t}, colour);
    fill({area.left, area.bottom - t, area.right, area.bottom}, colour);
    fill({area.left, area.top, area.left + t, area.bottom}, colour);
    fill({area.right - t, area.top, area.right, area.bottom}, colour);
}

void Brush::line(Point a, Point b, std::uint32_t colour, double strength) {
    use(colour, strength);
    const bool steep = std::abs(b.y - a.y) > std::abs(b.x - a.x);
    for (int side = 0; side < 2; ++side) {
        const int dx = steep ? side : 0;
        const int dy = steep ? 0 : side;
        SDL_RenderDrawLine(renderer_, pixel(a.x) + dx, pixel(a.y) + dy, pixel(b.x) + dx, pixel(b.y) + dy);
    }
}

void Brush::disc(Point centre, double radius, std::uint32_t colour) {
    std::vector<Point> corners;
    const int count = std::clamp(static_cast<int>(radius * 2), 12, 120);
    for (int i = 0; i < count; ++i) {
        const double angle = 2 * 3.14159265358979 * i / count;
        corners.push_back({centre.x + radius * std::cos(angle), centre.y + radius * std::sin(angle)});
    }
    convex(corners, colour);
}

// One strip for each line of pixels, from the leftmost to the rightmost border.
void Brush::convex(const std::vector<Point>& corners, std::uint32_t colour) {
    if (corners.size() < 3) return;
    use(colour, 1);
    const auto [top, bottom] = std::minmax_element(corners.begin(), corners.end(), [](Point a, Point b) { return a.y < b.y; });
    std::vector<SDL_Rect> strips;
    for (int y = pixel(top->y); y < pixel(bottom->y); ++y) {
        const double middle = y + 0.5;
        double left = 1e9;
        double right = -1e9;
        for (std::size_t i = 0; i < corners.size(); ++i) {
            const Point a = corners[i];
            const Point b = corners[(i + 1) % corners.size()];
            if ((a.y <= middle) == (b.y <= middle)) continue;
            const double x = a.x + (b.x - a.x) * (middle - a.y) / (b.y - a.y);
            left = std::min(left, x);
            right = std::max(right, x);
        }
        if (pixel(right) > pixel(left)) strips.push_back({pixel(left), y, pixel(right) - pixel(left), 1});
    }
    if (!strips.empty()) SDL_RenderFillRects(renderer_, strips.data(), static_cast<int>(strips.size()));
}

double Brush::textWidth(const std::string& text) const { return static_cast<double>(text.size()) * strokes::advance * unitOfText_; }
double Brush::lineHeight() const { return strokes::lineHeight * unitOfText_; }

void Brush::text(Point place, const std::string& text, std::uint32_t colour) {
    use(colour, 1);
    const int pen = std::max(1, pixel(unitOfText_ * 0.8));
    std::vector<SDL_Rect> dots;
    double x = place.x;
    for (const char c : text) {
        strokes::visit(c, [&](Point a, Point b) {
            const Point from{x + a.x * unitOfText_, place.y + a.y * unitOfText_};
            const Point to{x + b.x * unitOfText_, place.y + b.y * unitOfText_};
            const int count = std::max(1, pixel(std::max(std::abs(to.x - from.x), std::abs(to.y - from.y))));
            for (int i = 0; i <= count; ++i) {
                const double t = static_cast<double>(i) / count;
                dots.push_back({pixel(from.x + (to.x - from.x) * t), pixel(from.y + (to.y - from.y) * t), pen, pen});
            }
        });
        x += strokes::advance * unitOfText_;
    }
    if (!dots.empty()) SDL_RenderFillRects(renderer_, dots.data(), static_cast<int>(dots.size()));
}

}  // namespace muster
