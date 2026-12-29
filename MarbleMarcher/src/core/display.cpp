#include "core/display.hpp"

#include <algorithm>
#include <cmath>

namespace marble {
namespace {

constexpr Colour white{1.0f, 1.0f, 1.0f, 1.0f};
constexpr Colour gold{1.0f, 0.86f, 0.42f, 1.0f};

// An arrow that lies on the ground plane of the view and turns with the camera; it bends up or down if the flag is
// much higher or lower.
void drawArrow(Overlay& overlay, double x, double y, double size, const vec3& way) {
    const double flat = std::sqrt(way.x * way.x + way.z * way.z);
    const double turn = flat > 1e-6 ? std::atan2(way.x, way.z) : 0;
    const double rise = std::atan2(way.y, std::max(flat, 1e-6));
    // Points on the ground plane (to the right, ahead, up) and how they look from behind and above.
    const auto seen = [&](double right, double ahead, double up) {
        const double c = std::cos(turn), s = std::sin(turn);
        const double lifted = up + ahead * std::sin(rise) * 0.9;
        const double forward = ahead * std::cos(rise);
        const double rx = right * c + forward * s;
        const double rz = forward * c - right * s;
        return std::pair(x + rx * size, y - (rz * 0.55 + lifted * 0.85) * size);
    };
    std::vector<Mark> marks;
    const auto line = [&](std::pair<double, double> a, std::pair<double, double> b) {
        marks.push_back({Mark::Kind::stroke, a.first, a.second, b.first, b.second, size * 0.09, gold});
    };
    const auto tip = seen(0, 1, 0);
    line(seen(0, -0.8, 0), tip);
    line(tip, seen(0.5, 0.35, 0));
    line(tip, seen(-0.5, 0.35, 0));
    overlay.seamedStrokes(marks, size * 0.07);
}

// In the middle; smaller if the window is too narrow for it.
void drawCentred(Overlay& overlay, double width, double y, double size, const std::string& text, Colour colour) {
    const double wide = textWidth(text, size);
    overlay.text(width / 2, y, size * std::min(1.0, width * 0.92 / std::max(wide, 1e-9)), text, colour, Overlay::Align::centre);
}

}  // namespace

vec3 towardsFlag(const Scene& scene) {
    const vec3 way = scene.flagFoot + scene.flagUp * (3.5 * scene.flagUnit) - scene.marbleAt;
    const real far = length(way);
    if (!(far > 0)) return {0, 0, 1};
    // Measured on the ground, not along the inclined direction of view.
    const vec3 up = scene.viewUp;
    const vec3 ahead = scene.viewAhead;
    return vec3(dot(way, scene.viewRight), dot(way, up), dot(way, ahead)) / far;
}

void drawDisplay(Overlay& overlay, int width, int height, const DisplayFacts& facts) {
    using Align = Overlay::Align;
    const Course& course = *facts.course;
    const double unit = std::min(height / 480.0, width / 240.0);
    const double w = width, h = height;
    const double edge = 14 * unit;
    const Course::Phase phase = course.phase();
    const bool rolling = phase == Course::Phase::countdown || phase == Course::Phase::playing;

    if (course.flash() > 0) {
        const auto strength = static_cast<float>(course.flash());
        overlay.box({0, 0, w, h}, 0, {0.9f, 0.95f, 1.0f, strength * 0.55f});
        drawCentred(overlay, w, h * 0.40, 20 * unit, course.lastLossWasCrush() ? "Crushed!" : "Fallen!", {1, 1, 1, strength});
    }

    if (rolling || phase == Course::Phase::won || phase == Course::Phase::watched) {
        const double size = 20 * unit;
        // Every digit has the same width, so the clock does not tremble.
        overlay.text(w / 2 - textWidth("00:00:00", size) / 2, edge + size, size, clockText(course.clock()), white);
    }
    if (rolling) {
        drawArrow(overlay, w / 2, edge + 62 * unit, 22 * unit, towardsFlag(*facts.scene));
    }
    double left = edge + 12 * unit;
    if (facts.runSteps) {
        overlay.text(edge, left, 12 * unit, "all " + clockText(*facts.runSteps + course.clock()), white);
        left += 20 * unit;
    }
    if (course.watching()) {
        overlay.text(edge, left, 12 * unit, "replay", gold);
        left += 20 * unit;
    } else if (!course.counts()) {
        overlay.text(edge, left, 12 * unit, "not counted", gold);
        left += 20 * unit;
    }
    if (facts.pictures) {
        overlay.text(w - edge, edge + 12 * unit, 12 * unit, std::to_string(static_cast<int>(std::lround(*facts.pictures))), white, Align::right);
    }

    if (course.countdown() > 0) {
        drawCentred(overlay, w, h * 0.36, 54 * unit, std::to_string(course.countdown()), gold);
    } else if (phase == Course::Phase::playing && course.clock() < 45) {
        drawCentred(overlay, w, h * 0.36, 54 * unit, "GO", {gold.r, gold.g, gold.b, 1.0f - static_cast<float>(course.clock()) / 45.0f});
    }

    if (facts.stepsShown < 300 || phase == Course::Phase::flight) {
        const float fade = phase == Course::Phase::flight ? 1.0f : std::clamp((300 - facts.stepsShown) / 60.0f, 0.0f, 1.0f);
        const std::string number = facts.level > 0 ? std::to_string(facts.level) + "  " : "";
        const std::string title = number + course.level().name;
        drawCentred(overlay, w, h - 60 * unit, 24 * unit, title, {1, 1, 1, fade});
        if (phase == Course::Phase::flight) {
            drawCentred(overlay, w, h - 34 * unit, 12 * unit, "Space: skip", {0.85f, 0.9f, 1.0f, fade});
        }
    }

    if (phase == Course::Phase::won) {
        drawCentred(overlay, w, h * 0.30, 34 * unit, timeText(course.clock()), facts.record.value_or(false) ? Colour{0.55f, 1.0f, 0.6f, 1.0f} : white);
        const Level& level = course.level();
        std::string line;
        if (facts.record.value_or(false)) line = "new record";
        static constexpr const char* names[] = {"gold", "silver", "bronze"};
        for (std::size_t i = 0; i < 3; ++i) {
            if (course.clock() <= level.medals[i] && course.counts()) {
                line += (line.empty() ? "" : ", ") + std::string(names[i]);
                break;
            }
        }
        drawCentred(overlay, w, h * 0.30 + 28 * unit, 16 * unit, line, gold);
    }

    if (facts.tricks != nullptr && facts.tricks->any()) {
        for (const TrickInfo& info : tricks()) {
            if (!facts.tricks->on(info.trick)) continue;
            overlay.text(edge, left, 12 * unit, std::string(info.name) + ": " + facts.tricks->stateText(info.trick), white);
            left += 18 * unit;
        }
    }
    double y = h - 16 * unit;
    for (auto message = facts.messages.rbegin(); message != facts.messages.rend(); ++message) {
        const std::vector<std::string> lines = wrapText(*message, 12 * unit, w - 2 * edge);
        for (auto line = lines.rbegin(); line != lines.rend(); ++line) {
            drawCentred(overlay, w, y, 12 * unit, *line, gold);
            y -= 18 * unit;
        }
    }
}

}  // namespace marble
