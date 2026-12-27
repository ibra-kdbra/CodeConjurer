#include "gallows.h"

#include <algorithm>
#include <cmath>

namespace hangman {
namespace {

using Path = std::vector<Point>;

constexpr float kHeadRadius = 9;

Path arc(Point centre, float radius, float fromDegrees, float toDegrees) {
    Path path;
    const int steps = std::max(4, static_cast<int>(std::abs(toDegrees - fromDegrees) / 10));
    for (int i = 0; i <= steps; ++i) {
        const float degrees = fromDegrees + (toDegrees - fromDegrees) * static_cast<float>(i) / static_cast<float>(steps);
        const float angle = degrees * 3.14159265f / 180;
        path.push_back({centre.x + radius * std::cos(angle), centre.y + radius * std::sin(angle)});
    }
    return path;
}

// The beginning of a path, `share` of its length.
Path beginning(const Path& path, float share) {
    float length = 0;
    for (std::size_t i = 1; i < path.size(); ++i) {
        length += std::hypot(path[i].x - path[i - 1].x, path[i].y - path[i - 1].y);
    }
    float left = length * share;
    Path result{path.front()};
    for (std::size_t i = 1; i < path.size() && left > 0; ++i) {
        const float dx = path[i].x - path[i - 1].x;
        const float dy = path[i].y - path[i - 1].y;
        const float step = std::hypot(dx, dy);
        const float part = std::min(1.0f, left / step);
        result.push_back({path[i - 1].x + dx * part, path[i - 1].y + dy * part});
        left -= step;
    }
    return result;
}

std::vector<PictureStroke> emptyGallows() {
    std::vector<PictureStroke> strokes;
    const Path paths[] = {
        {{6, 115}, {94, 115}},            // ground
        {{22, 115}, {22, 8}, {68, 8}},    // post and beam
        {{22, 30}, {44, 8}},              // brace
        {{66, 8}, {66, 24}},              // rope
    };
    for (const Path& path : paths) {
        strokes.push_back({PictureStroke::Part::Gallows, path});
    }
    return strokes;
}

} // namespace

std::vector<PictureStroke> hangingPicture(int errors, int maxErrors) {
    constexpr Point kHead{66, 24 + kHeadRadius};
    const Path parts[] = {
        arc(kHead, kHeadRadius, -90, 270),
        {{66, 42}, {66, 74}},
        {{66, 50}, {55, 58}, {51, 70}},
        {{66, 50}, {77, 58}, {81, 70}},
        {{66, 74}, {58, 90}, {56, 106}},
        {{66, 74}, {74, 90}, {76, 106}},
    };
    constexpr int kParts = 6;
    std::vector<PictureStroke> strokes = emptyGallows();
    if (errors <= 0 || maxErrors <= 0) {
        return strokes;
    }
    // The parts are drawn one after the other like with a pencil. An error is worth the same share of all parts
    // whatever the limit is, so 6 errors are exactly one part each and 12 are half a part each.
    const int done = std::min(errors, maxErrors) * kParts;
    for (int i = 0; i < kParts; ++i) {
        const int share = std::min(done - i * maxErrors, maxErrors);
        if (share <= 0) {
            break;
        }
        const Path& part = parts[i];
        strokes.push_back({PictureStroke::Part::Figure,
                           share == maxErrors ? part
                                              : beginning(part, static_cast<float>(share) / static_cast<float>(maxErrors))});
    }
    if (errors >= maxErrors) {
        const Path face[] = {
            {{61, 30}, {64, 33}}, {{64, 30}, {61, 33}}, {{68, 30}, {71, 33}}, {{71, 30}, {68, 33}},
            arc({66, 41}, 3.4f, -140, -40),
        };
        for (const Path& path : face) {
            strokes.push_back({PictureStroke::Part::Face, path});
        }
    }
    return strokes;
}

std::vector<PictureStroke> freePicture() {
    std::vector<PictureStroke> strokes = emptyGallows();
    constexpr Point kHead{70, 60};
    const Path figure[] = {
        arc(kHead, kHeadRadius, -90, 270),
        {{70, 69}, {70, 94}},
        {{70, 77}, {58, 68}, {53, 53}},
        {{70, 77}, {82, 68}, {87, 53}},
        {{70, 94}, {60, 114}},
        {{70, 94}, {80, 114}},
    };
    const Path face[] = {
        {{67, 57.5f}, {67, 58.5f}},
        {{73, 57.5f}, {73, 58.5f}},
        arc(kHead, 5, 35, 145),
    };
    for (const Path& path : figure) {
        strokes.push_back({PictureStroke::Part::Figure, path});
    }
    for (const Path& path : face) {
        strokes.push_back({PictureStroke::Part::Face, path});
    }
    return strokes;
}

void drawPicture(Canvas& canvas, const Box& area, const std::vector<PictureStroke>& strokes) {
    const float scale = std::min(area.width / kPictureWidth, area.height / kPictureHeight);
    const Point origin{area.centre().x - kPictureWidth * scale / 2, area.centre().y - kPictureHeight * scale / 2};
    const auto place = [&](const Point& p) { return Point{origin.x + p.x * scale, origin.y + p.y * scale}; };
    for (const PictureStroke& stroke : strokes) {
        const bool isWood = stroke.part == PictureStroke::Part::Gallows;
        const float thickness = isWood ? 3.0f : stroke.part == PictureStroke::Part::Figure ? 1.9f : 1.2f;
        std::vector<Point> placed;
        for (const Point& p : stroke.points) {
            placed.push_back(place(p));
        }
        canvas.path(placed, std::max(1.0f, thickness * scale), isWood ? Color{110, 84, 60} : Color{20, 20, 20});
    }
}

} // namespace hangman
