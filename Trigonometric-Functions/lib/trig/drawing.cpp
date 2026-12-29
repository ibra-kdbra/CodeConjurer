#include "trig/drawing.hpp"

#include <algorithm>
#include <cmath>

#include "trig/lettering.hpp"

namespace trig {

Rect Label::room() const {
    const double space = size * 0.12;
    return Rect{x, y - size * 0.7, textWidth(text, size), size * 0.7}.grown(space);
}

double luminance(Colour colour) {
    const auto light = [](std::uint8_t channel) {
        const double c = channel / 255.0;
        return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4);
    };
    return 0.2126 * light(colour.red) + 0.7152 * light(colour.green) + 0.0722 * light(colour.blue);
}

double contrast(Colour a, Colour b) {
    const double first = luminance(a) + 0.05;
    const double second = luminance(b) + 0.05;
    return std::max(first, second) / std::min(first, second);
}

std::vector<Line> linesOfText(const Label& label) {
    const double unit = label.size / unitsPerSize;
    std::vector<Line> lines;
    double x = label.x;
    std::string_view rest = label.text;
    while (!rest.empty()) {
        const Glyph& glyph = glyphFor(nextCharacter(rest));
        for (const auto& strokes : glyph.lines) {
            Line line;
            for (const Point& p : strokes) line.push_back({x + p.x * unit, label.y - p.y * unit});
            lines.push_back(std::move(line));
        }
        x += (glyph.width + letterGap) * unit;
    }
    return lines;
}

double thicknessOfText(double size) { return std::max(1.0, size * 0.095); }

std::vector<Line> dashes(const Line& line, double length) {
    std::vector<Line> pieces;
    for (std::size_t i = 1; i < line.size(); ++i) {
        const Point a = line[i - 1];
        const Point b = line[i];
        const double whole = std::hypot(b.x - a.x, b.y - a.y);
        for (double at = 0; at < whole; at += 2 * length) {
            const double end = std::min(at + length, whole);
            const auto point = [&](double distance) { return Point{a.x + (b.x - a.x) * distance / whole, a.y + (b.y - a.y) * distance / whole}; };
            pieces.push_back({point(at), point(end)});
        }
    }
    return pieces;
}

}  // namespace trig
