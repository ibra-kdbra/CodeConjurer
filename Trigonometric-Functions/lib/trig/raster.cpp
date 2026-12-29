#include "trig/raster.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace trig {

namespace {

/// Rounds without leaving the range of int, whatever comes in.
int whole(double value) { return static_cast<int>(std::lround(std::clamp(value, -1e8, 1e8))); }

}  // namespace

Raster::Raster(int width, int height, int top)
    : width_(std::max(width, 0)),
      height_(std::max(height, 0)),
      top_(top),
      pixels_(static_cast<std::size_t>(width_) * static_cast<std::size_t>(height_) * 4, 255),
      cover_(static_cast<std::size_t>(width_) * static_cast<std::size_t>(height_), 0),
      touched_(static_cast<std::size_t>(height_), Span{width_, 0}) {}

void Raster::fill(Colour colour) {
    for (std::size_t i = 0; i < pixels_.size(); i += 4) {
        pixels_[i] = colour.red;
        pixels_[i + 1] = colour.green;
        pixels_[i + 2] = colour.blue;
        pixels_[i + 3] = 255;
    }
}

void Raster::paint(const std::vector<Item>& items) {
    for (const Item& item : items) std::visit([this](const auto& thing) { add(thing); }, item);
}

void Raster::paint(const Drawing& drawing) {
    fill(drawing.background);
    paint(drawing.items);
}

Colour Raster::at(int x, int y) const {
    const std::size_t i = (static_cast<std::size_t>(y - top_) * static_cast<std::size_t>(width_) + static_cast<std::size_t>(x)) * 4;
    return {pixels_[i], pixels_[i + 1], pixels_[i + 2], 1};
}

void Raster::join(const Raster& left, const Raster& right, int border) {
    const auto row = static_cast<std::size_t>(width_) * 4;
    const auto part = static_cast<std::size_t>(std::clamp(border, 0, width_)) * 4;
    for (std::size_t start = 0; start < pixels_.size(); start += row) {
        if (part > 0) std::memcpy(&pixels_[start], &left.pixels_[start], part);
        if (part < row) std::memcpy(&pixels_[start + part], &right.pixels_[start + part], row - part);
    }
}

void Raster::blend(std::size_t pixel, Colour colour, double alpha) {
    const auto mix = [alpha](std::uint8_t below, std::uint8_t above) {
        return static_cast<std::uint8_t>(below + (above - below) * alpha + 0.5);
    };
    std::uint8_t* p = &pixels_[pixel * 4];
    p[0] = mix(p[0], colour.red);
    p[1] = mix(p[1], colour.green);
    p[2] = mix(p[2], colour.blue);
}

void Raster::setClip(const Rect& clip) {
    clipLeft_ = std::clamp(whole(clip.x), 0, width_);
    clipRight_ = std::clamp(whole(clip.right()), 0, width_);
    clipTop_ = std::clamp(whole(clip.y), top_, top_ + height_);
    clipBottom_ = std::clamp(whole(clip.bottom()), top_, top_ + height_);
}

void Raster::add(const Box& box) {
    setClip(box.area);
    for (int y = clipTop_; y < clipBottom_; ++y) {
        const std::size_t row = static_cast<std::size_t>(y - top_) * static_cast<std::size_t>(width_);
        for (int x = clipLeft_; x < clipRight_; ++x) blend(row + static_cast<std::size_t>(x), box.colour, box.colour.alpha);
    }
}

void Raster::add(const Label& label) {
    Stroke stroke;
    stroke.lines = linesOfText(label);
    stroke.width = thicknessOfText(label.size);
    stroke.colour = label.colour;
    stroke.clip = {0, 0, static_cast<double>(width_), 1e8};
    add(stroke);
}

void Raster::add(const Stroke& stroke) {
    setClip(stroke.clip);
    if (clipLeft_ >= clipRight_ || clipTop_ >= clipBottom_) return;
    const double radius = stroke.width / 2;
    const auto draw = [&](const Line& line) {
        if (line.size() == 1) segment(line[0], line[0], radius);
        for (std::size_t i = 1; i < line.size(); ++i) segment(line[i - 1], line[i], radius);
    };
    for (const Line& line : stroke.lines) {
        if (stroke.dash > 0) {
            for (const Line& piece : dashes(line, stroke.dash)) draw(piece);
        } else {
            draw(line);
        }
    }
    for (int y = clipTop_; y < clipBottom_; ++y) {
        Span& span = touched_[static_cast<std::size_t>(y - top_)];
        const std::size_t row = static_cast<std::size_t>(y - top_) * static_cast<std::size_t>(width_);
        for (int x = span.from; x < span.to; ++x) {
            std::uint8_t& covered = cover_[row + static_cast<std::size_t>(x)];
            if (covered == 0) continue;
            blend(row + static_cast<std::size_t>(x), stroke.colour, stroke.colour.alpha * covered / 255);
            covered = 0;
        }
        span = {width_, 0};
    }
}

/// Marks how much the pixels are covered by a straight line with round ends: fully up to half a pixel inside its edge, and not at all from
/// half a pixel outside. That gives the same width in every direction.
void Raster::segment(Point a, Point b, double radius) {
    const double reach = radius + 0.5;
    const double dx = b.x - a.x;
    const double dy = b.y - a.y;
    const double length = std::hypot(dx, dy);
    const double ux = length > 0 ? dx / length : 1;
    const double uy = length > 0 ? dy / length : 0;
    const double low = std::min(a.y, b.y) - reach - 0.5;
    const double high = std::max(a.y, b.y) + reach + 0.5;
    if (high < clipTop_ || low > clipBottom_) return;
    const int first = std::max(clipTop_, whole(std::floor(low)));
    const int last = std::min(clipBottom_ - 1, whole(std::ceil(high)));
    for (int y = first; y <= last; ++y) {
        const double py = y + 0.5 - a.y;
        double from = std::min(a.x, b.x) - reach;
        double to = std::max(a.x, b.x) + reach;
        if (std::abs(uy) > 1e-9) {
            const double middle = a.x + py * ux / uy;
            const double half = reach / std::abs(uy);
            from = std::max(from, middle - half);
            to = std::min(to, middle + half);
        }
        if (from >= clipRight_ || to <= clipLeft_) continue;
        const int begin = std::max(clipLeft_, whole(std::floor(from - 0.5)));
        const int end = std::min(clipRight_, whole(std::ceil(to + 0.5)));
        if (begin >= end) continue;
        Span& span = touched_[static_cast<std::size_t>(y - top_)];
        span.from = std::min(span.from, begin);
        span.to = std::max(span.to, end);
        std::uint8_t* covered = &cover_[static_cast<std::size_t>(y - top_) * static_cast<std::size_t>(width_)];
        for (int x = begin; x < end; ++x) {
            const double px = x + 0.5 - a.x;
            const double along = px * ux + py * uy;
            const double beyond = along < 0 ? -along : along > length ? along - length : 0;
            const double across = std::abs(px * uy - py * ux);
            const double distance = beyond > 0 ? std::hypot(beyond, across) : across;
            if (distance >= reach) continue;
            const double share = std::min(1.0, reach - distance);
            covered[x] = std::max(covered[x], static_cast<std::uint8_t>(share * 255 + 0.5));
        }
    }
}

}  // namespace trig
