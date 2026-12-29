#include <algorithm>
#include <cmath>

#include "trig/lettering.hpp"
#include "trig/picture.hpp"

namespace trig {

namespace {

constexpr double legendText = 15;
constexpr double rowHeight = 27;
constexpr double entryExtras = 13 + 7 + 8 + 18 + 16;  // check box, key and the gaps between and after them

double widestName(bool longNames) {
    double widest = 0;
    for (Function f : allFunctions) widest = std::max(widest, textWidth(longNames ? longName(f) : shortName(f), legendText));
    return widest;
}

}  // namespace

Layout layOut(int width, int height, double scale, bool withCircle) {
    Layout layout;
    layout.scale = scale;
    const double w = width;
    const double h = height;
    const double border = 8 * scale;

    // The first arrangement that fits: long names in one row, then short ones in more and more rows.
    struct Arrangement {
        int columns;
        bool longNames;
    };
    double legendHeight = 0;
    for (const Arrangement& a : {Arrangement{6, true}, {6, false}, {3, true}, {3, false}, {2, false}, {1, false}}) {
        const double entryWidth = (widestName(a.longNames) + entryExtras) * scale;
        const int rows = 6 / a.columns;
        const double needed = std::ceil((rows * rowHeight + 6) * scale);
        if (entryWidth * a.columns + 2 * border - 16 * scale > w || needed > 0.6 * h) continue;
        // Entries that have much room do not drift apart.
        const double step = std::min((w - 2 * border) / a.columns, entryWidth * 1.35);
        layout.longNames = a.longNames;
        legendHeight = needed;
        for (int i = 0; i < 6; ++i) {
            const int column = i % a.columns;
            const int row = i / a.columns;
            layout.entries.push_back({allFunctions[static_cast<std::size_t>(i)],
                                      Rect{border + column * step, (3 + row * rowHeight) * scale, std::min(step, entryWidth - 8 * scale), rowHeight * scale}});
        }
        break;
    }
    layout.legend = {0, 0, w, legendHeight};
    layout.plot = {0, legendHeight, w, h - legendHeight};
    if (!withCircle) return layout;

    // The circle stands beside the graph, or above it in a high and narrow picture.
    const Rect rest = layout.plot;
    if (rest.width >= rest.height) {
        const double side = std::floor(std::min(rest.height, rest.width * 0.38));
        if (side < 110 * scale) return layout;
        layout.circle = {0, rest.y, side, rest.height};
        layout.plot = {side, rest.y, rest.width - side, rest.height};
    } else {
        const double side = std::floor(std::min(rest.width, rest.height * 0.42));
        if (side < 110 * scale) return layout;
        layout.circle = {0, rest.y, rest.width, side};
        layout.plot = {0, rest.y + side, rest.width, rest.height - side};
    }
    return layout;
}

const std::vector<HelpLine>& helpLines() {
    static const std::vector<HelpLine> lines = {
        {"S C T", "sine, cosine, tangent on or off"},
        {"I O A", "arc sine, arc cosine, arc tangent on or off"},
        {"N, Delete", "all functions off"},
        {"M", "next animation: point, unit circle, none"},
        {"P, Space", "pause the animation and go on"},
        {"U", "radians or degrees"},
        {"G", "grid and asymptotes on or off"},
        {"Arrows, drag", "move the visible part"},
        {"+  -, wheel", "zoom; wheel with Shift only x, with Ctrl only y"},
        {"Home, 0, double click", "back to the first view"},
        {"Tab, Shift+Tab", "read values at the next or previous mark"},
        {", and .", "read values one pixel to the left or right"},
        {"F12", "write the picture as a PNG file"},
        {"H, F1", "open and close this page"},
        {"Q, Escape", "end"},
    };
    return lines;
}

}  // namespace trig
