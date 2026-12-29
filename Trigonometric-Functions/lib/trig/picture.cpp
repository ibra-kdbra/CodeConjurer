#include "trig/picture.hpp"

#include <algorithm>
#include <cmath>

#include "trig/lettering.hpp"
#include "trig/text.hpp"

namespace trig {

namespace {

constexpr double numberText = 13;
constexpr double readingText = 14;
constexpr double curveWidth = 2.5;
constexpr double capital = 0.7;  // height of a capital letter for the size 1

Rect wholePixels(double x, double y, double width, double height) {
    return {std::round(x), std::round(y), std::max(1.0, std::round(width)), std::max(1.0, std::round(height))};
}

/// The four sides of a rectangle.
void addOutline(std::vector<Item>& items, const Rect& r, double thickness, Colour colour) {
    const double t = std::max(1.0, std::round(thickness));
    const Rect p = wholePixels(r.x, r.y, r.width, r.height);
    items.push_back(Box{{p.x, p.y, p.width, t}, colour});
    items.push_back(Box{{p.x, p.bottom() - t, p.width, t}, colour});
    items.push_back(Box{{p.x, p.y + t, t, p.height - 2 * t}, colour});
    items.push_back(Box{{p.right() - t, p.y + t, t, p.height - 2 * t}, colour});
}

std::string namesOf(FunctionSet functions, bool inverse) {
    std::string names;
    for (Function f : allFunctions)
        if (functions.has(f) && isInverse(f) == inverse) names += (names.empty() ? "" : ", ") + std::string(shortName(f));
    return names;
}

/// Where a curve is, in cells of a few pixels, to find a free place for a text.
class Map {
public:
    Map(const Rect& plot, double cell)
        : plot_(plot), cell_(cell), columns_(static_cast<int>(plot.width / cell) + 1), rows_(static_cast<int>(plot.height / cell) + 1),
          used_(static_cast<std::size_t>(columns_) * static_cast<std::size_t>(rows_), 0) {}

    void add(const std::vector<Line>& lines) {
        for (const Line& line : lines) {
            for (std::size_t i = 1; i < line.size(); ++i) {
                const Point a = line[i - 1];
                const Point b = line[i];
                const int steps = 1 + static_cast<int>(std::hypot(b.x - a.x, b.y - a.y) / cell_ * 2);
                for (int k = 0; k <= steps; ++k) {
                    const double part = static_cast<double>(k) / steps;
                    const int column = static_cast<int>(std::floor((a.x + (b.x - a.x) * part - plot_.x) / cell_));
                    const int row = static_cast<int>(std::floor((a.y + (b.y - a.y) * part - plot_.y) / cell_));
                    if (column >= 0 && column < columns_ && row >= 0 && row < rows_) used_[at(column, row)] = 1;
                }
            }
        }
    }

    bool free(const Rect& r) const {
        const int left = static_cast<int>((r.x - plot_.x) / cell_), right = static_cast<int>((r.right() - plot_.x) / cell_);
        const int top = static_cast<int>((r.y - plot_.y) / cell_), bottom = static_cast<int>((r.bottom() - plot_.y) / cell_);
        for (int row = std::max(top, 0); row <= std::min(bottom, rows_ - 1); ++row)
            for (int column = std::max(left, 0); column <= std::min(right, columns_ - 1); ++column)
                if (used_[at(column, row)]) return false;
        return true;
    }

private:
    std::size_t at(int column, int row) const { return static_cast<std::size_t>(row) * static_cast<std::size_t>(columns_) + static_cast<std::size_t>(column); }

    Rect plot_;
    double cell_;
    int columns_;
    int rows_;
    std::vector<char> used_;
};

/// The marks of one axis. The numbers along the x axis need room for their width.
Spacing spacingAcross(Meaning meaning, const Frame& frame, double scale) {
    const auto room = [&](const std::string& text) { return (textWidth(text, numberText) * 1.5 + 8) * scale; };
    return chooseSpacing(meaning, frame.left, frame.right(), frame.scaleX, 60 * scale, room, 7 * scale);
}

Spacing spacingUpwards(Meaning meaning, const Frame& frame, double scale) {
    return chooseSpacing(meaning, frame.bottom(), frame.top, frame.scaleY, 60 * scale, [](const std::string&) { return 0.0; }, 7 * scale);
}

double rounded(double value, int decimals) {
    const double factor = std::pow(10.0, decimals);
    return std::nearbyint(value * factor) / factor;
}

/// Digits after the point that show a difference of one pixel.
int decimalsFor(double step) { return std::clamp(static_cast<int>(std::ceil(-std::log10(step))), 0, 12); }

std::string withUnit(const std::string& number, Meaning meaning) { return meaning == Meaning::Degrees ? number + "\xc2\xb0" : number; }

}  // namespace

const Palette& paletteOf(Theme theme) {
    static const Palette dark = {{22, 25, 31},    {31, 35, 43},    {45, 51, 62},
                                 {196, 202, 212}, {238, 241, 245}, {146, 155, 170},
                                 {{255, 95, 87}, {62, 207, 94}, {98, 146, 255}, {255, 217, 59}, {242, 115, 242}, {63, 223, 240}}};
    static const Palette light = {{255, 255, 255}, {240, 242, 246}, {222, 226, 232},
                                  {60, 67, 78},    {20, 23, 28},    {94, 102, 116},
                                  {{211, 35, 29}, {16, 130, 45}, {31, 85, 224}, {150, 112, 0}, {190, 30, 190}, {0, 124, 144}}};
    return theme == Theme::Dark ? dark : light;
}

Meaning meaningOfX(const Settings& settings) {
    if (settings.functions.anyInverse() && !settings.functions.anyDirect()) return Meaning::Number;
    if (settings.unit == Unit::Degrees) return Meaning::Degrees;
    return settings.decimalX ? Meaning::Number : Meaning::Radians;
}

Meaning meaningOfY(const Settings& settings) {
    if (!settings.functions.anyInverse() || settings.functions.anyDirect()) return Meaning::Number;
    if (settings.unit == Unit::Degrees) return Meaning::Degrees;
    return settings.decimalY ? Meaning::Number : Meaning::Radians;
}

bool hasSecondScale(const Settings& settings) {
    return settings.unit == Unit::Degrees && settings.functions.anyDirect() && settings.functions.anyInverse();
}

Spacing marksOfX(const Settings& settings, const Frame& frame, double scale) { return spacingAcross(meaningOfX(settings), frame, scale); }
Spacing marksOfY(const Settings& settings, const Frame& frame, double scale) { return spacingUpwards(meaningOfY(settings), frame, scale); }

double periodOf(Animation animation) { return animation == Animation::Circle ? 10 : 5; }

// ---------------------------------------------------------------- reading values

std::vector<ReadingLine> readingAt(const Settings& settings, const Frame& frame, const Cursor& cursor) {
    std::vector<ReadingLine> lines;
    const auto group = [&](bool inverse, Meaning meaningX, Meaning meaningY, bool all) {
        Amount x;
        std::string text = "x = ";
        if (cursor.mark && cursor.mark->meaning == meaningX) {
            x = cursor.mark->value;
            text += cursor.mark->text;
            if (x.ofPi && x.value != 0) text += " = " + withMinusSign(formatNumber(x.plain(), 6));
        } else {
            const int decimals = decimalsFor(fromPlane(meaningX, 1 / frame.scaleX));
            x.value = rounded(fromPlane(meaningX, cursor.place), decimals);
            text += withUnit(withMinusSign(formatFixed(x.value, decimals)), meaningX);
        }
        if (cursor.row) {
            const int decimals = decimalsFor(fromPlane(meaningY, 1 / frame.scaleY));
            text += ", y = " + withUnit(withMinusSign(formatFixed(fromPlane(meaningY, frame.planeY(*cursor.row)), decimals)), meaningY);
        }
        lines.push_back({text, std::nullopt});
        for (Function f : allFunctions) {
            if (!settings.functions.has(f) || (!all && isInverse(f) != inverse)) continue;
            const auto value = evaluate(f, x, settings.unit);
            const Meaning meaning = isInverse(f) && settings.unit == Unit::Degrees ? Meaning::Degrees : Meaning::Number;
            const std::string name = shortName(f);
            lines.push_back({value ? name + " x = " + withUnit(withMinusSign(formatNumber(*value, 6)), meaning) : name + " x is not defined", f});
        }
    };
    const bool second = hasSecondScale(settings);
    group(false, meaningOfX(settings), meaningOfY(settings), !second);
    if (second) group(true, Meaning::Number, Meaning::Degrees, false);
    return lines;
}

// ---------------------------------------------------------------- the scene

Scene::Scene(const Settings& settings, int width, int height, double scale)
    : settings_(settings),
      width_(width),
      height_(height),
      layout_(layOut(width, height, scale, settings.animation == Animation::Circle)),
      frame_(layView(settings.view, layout_.plot)),
      palette_(paletteOf(settings.theme)) {
    for (Function f : allFunctions)
        if (settings_.functions.has(f)) curves_[index(f)] = curveLines(f, frame_);
    if (!layout_.plot.empty()) {
        addAxes();
        addCurveLabels();
    }
    addCircle();
    addLegend();
}

bool Scene::claim(const Rect& room) {
    if (!layout_.plot.holds(room)) return false;
    for (const Rect& other : taken_)
        if (other.meets(room)) return false;
    taken_.push_back(room);
    return true;
}

void Scene::addAxes() {
    const Rect plot = layout_.plot;
    const double size = units(numberText);
    const double gap = units(9);       // from the axis to the numbers
    const double line = units(17);     // from one row of texts to the next
    const double thick = std::max(1.0, std::round(units(1.5)));
    const double thin = std::max(1.0, std::round(units(1)));
    const FunctionSet functions = settings_.functions;
    const bool second = hasSecondScale(settings_);

    struct Scale {
        Meaning meaning;
        Spacing spacing;
        std::vector<Mark> marks;
        std::vector<std::string> texts;  // of the large marks, in the same order
        double widest = 0;
        std::string caption;
    };
    const auto scaleOf = [&](Meaning meaning, bool horizontal, std::string caption) {
        Scale scale;
        scale.meaning = meaning;
        scale.caption = std::move(caption);
        const double low = horizontal ? frame_.left : frame_.bottom();
        const double high = horizontal ? frame_.right() : frame_.top;
        scale.spacing = horizontal ? spacingAcross(meaning, frame_, layout_.scale) : spacingUpwards(meaning, frame_, layout_.scale);
        scale.marks = marksBetween(scale.spacing, meaning, low, high);
        for (const Mark& mark : scale.marks) {
            if (!mark.large) continue;
            scale.texts.push_back(mark.number == 0 ? "0" : markText(scale.spacing, meaning, mark.number));
            scale.widest = std::max(scale.widest, textWidth(scale.texts.back(), size));
        }
        return scale;
    };
    const auto caption = [&](const char* axis, Meaning meaning, bool inverse) {
        return std::string(axis) + (meaning == Meaning::Degrees ? " in degrees: " : " as a number: ") + namesOf(functions, inverse);
    };
    const Meaning meaningX = meaningOfX(settings_);
    const Meaning meaningY = meaningOfY(settings_);
    std::vector<Scale> across = {scaleOf(meaningX, true, second ? caption("x", meaningX, false) : "")};
    std::vector<Scale> upwards = {scaleOf(meaningY, false, second ? caption("y", meaningY, false) : "")};
    if (second) {
        across.push_back(scaleOf(Meaning::Number, true, caption("x", Meaning::Number, true)));
        upwards.push_back(scaleOf(Meaning::Degrees, false, caption("y", Meaning::Degrees, true)));
    }

    // An axis outside the visible part leaves its numbers at the edge.
    const double axisX = frame_.pixelX(0);
    const double axisY = frame_.pixelY(0);
    const bool showsAxisX = axisX >= plot.x && axisX <= plot.right();   // the vertical line x = 0
    const bool showsAxisY = axisY >= plot.y && axisY <= plot.bottom();  // the horizontal line y = 0
    const double atX = std::round(std::clamp(axisX, plot.x, plot.right()));
    const double atY = std::round(std::clamp(axisY, plot.y, plot.bottom()));

    if (settings_.grid) {
        for (const Mark& mark : across[0].marks)
            if (mark.large && mark.number != 0) below_.push_back(Box{wholePixels(frame_.pixelX(mark.place) - thin / 2, plot.y, thin, plot.height), palette_.grid});
        for (const Mark& mark : upwards[0].marks)
            if (mark.large && mark.number != 0) below_.push_back(Box{wholePixels(plot.x, frame_.pixelY(mark.place) - thin / 2, plot.width, thin), palette_.grid});
        addAsymptotes();
    }

    // Lines with an arrow at the end in the positive direction.
    Stroke arrows;
    arrows.width = units(1.6);
    arrows.colour = palette_.axis;
    arrows.clip = plot;
    const double arrow = units(9), half = units(4.5);
    if (showsAxisY) {
        below_.push_back(Box{wholePixels(plot.x, atY - std::floor(thick / 2), plot.width, thick), palette_.axis});
        const double y = atY - std::floor(thick / 2) + thick / 2;
        const double tip = plot.right() - units(1);
        arrows.lines.push_back({{tip - arrow, y - half}, {tip, y}, {tip - arrow, y + half}});
    }
    if (showsAxisX) {
        below_.push_back(Box{wholePixels(atX - std::floor(thick / 2), plot.y, thick, plot.height), palette_.axis});
        const double x = atX - std::floor(thick / 2) + thick / 2;
        const double tip = plot.y + units(1);
        arrows.lines.push_back({{x - half, tip + arrow}, {x, tip}, {x + half, tip + arrow}});
    }
    if (!arrows.lines.empty()) below_.push_back(arrows);

    // Texts get a background, so that the grid does not run through them. The curves lie between the two: they have no gaps, and numbers can
    // be read even where a curve fills everything.
    const auto write = [&](const Label& label) {
        below_.push_back(Box{label.room(), palette_.background.faded(0.8)});
        above_.push_back(label);
    };

    // Rows of numbers below the horizontal axis or above it, wherever there is room.
    int rowsBelow = 0;
    int rowsAbove = 0;
    const auto nextRow = [&](bool preferBelow) {
        const double under = atY + gap + size * capital + rowsBelow * line;
        const double over = atY - gap - rowsAbove * line;
        const bool fitsUnder = under + units(3) <= plot.bottom();
        const bool fitsOver = over - size * capital - units(3) >= plot.y;
        const bool useUnder = preferBelow ? fitsUnder || !fitsOver : fitsUnder && !fitsOver;
        useUnder ? ++rowsBelow : ++rowsAbove;
        return useUnder ? under : over;
    };
    for (std::size_t i = 0; i < across.size(); ++i) {
        const Scale& scale = across[i];
        // Ticks go to the side of their numbers if there are two scales.
        const bool down = !second || i == 0;
        const bool up = !second || i == 1;
        for (const Mark& mark : scale.marks) {
            const double length = std::round(units(mark.large ? 6 : 3));
            const double from = up ? atY - length : atY;
            const double to = down ? atY + length : atY;
            below_.push_back(Box{wholePixels(frame_.pixelX(mark.place) - thin / 2, from, thin, to - from), palette_.axis});
        }
        const double row = nextRow(i == 0);
        std::size_t n = 0;
        for (const Mark& mark : scale.marks) {
            if (!mark.large) continue;
            const std::string& text = scale.texts[n++];
            const double width = textWidth(text, size);
            double x = frame_.pixelX(mark.place) - width / 2;
            if (mark.number == 0) {
                if (i > 0) continue;  // the origin has one label, beside the vertical axis
                // To the right: sine, tangent and their inverse functions pass on the left below the origin.
                x = atX + gap;
                if (x + width > plot.right() - units(2)) x = atX - gap - width;
            }
            x = std::clamp(x, plot.x + units(2), std::max(plot.x + units(2), plot.right() - width - units(2)));
            const Label label{x, row, size, text, palette_.text};
            if (claim(label.room())) write(label);
        }
        if (!scale.caption.empty()) {
            const std::string text = fitText(scale.caption, size, plot.width * 0.5);
            const Label label{plot.right() - units(4) - textWidth(text, size), nextRow(i == 0), size, text, palette_.softText};
            if (claim(label.room())) write(label);
        }
    }

    // Columns of numbers left of the vertical axis or right of it.
    double usedLeft = gap;
    double usedRight = gap;
    const auto nextColumn = [&](bool preferLeft, double width) {
        const bool fitsLeft = atX - usedLeft - width - units(2) >= plot.x;
        const bool fitsRight = atX + usedRight + width + units(2) <= plot.right();
        const bool useLeft = preferLeft ? fitsLeft || !fitsRight : fitsLeft && !fitsRight;
        double& used = useLeft ? usedLeft : usedRight;
        const double left = useLeft ? atX - used - width : atX + used;
        used += width + units(8);
        return std::pair{left, useLeft};
    };
    for (std::size_t i = 0; i < upwards.size(); ++i) {
        const Scale& scale = upwards[i];
        const bool leftSide = !second || i == 0;
        const bool rightSide = !second || i == 1;
        for (const Mark& mark : scale.marks) {
            const double length = std::round(units(mark.large ? 6 : 3));
            const double from = leftSide ? atX - length : atX;
            const double to = rightSide ? atX + length : atX;
            below_.push_back(Box{wholePixels(from, frame_.pixelY(mark.place) - thin / 2, to - from, thin), palette_.axis});
        }
        const auto [column, onLeft] = nextColumn(i == 0, scale.widest);
        std::size_t n = 0;
        for (const Mark& mark : scale.marks) {
            if (!mark.large) continue;
            const std::string& text = scale.texts[n++];
            if (mark.number == 0 && (showsAxisX || i > 0)) continue;
            const double x = onLeft ? column + scale.widest - textWidth(text, size) : column;
            const double low = plot.y + size * capital + units(3);
            const double wanted = std::clamp(frame_.pixelY(mark.place) + size * capital / 2, low, std::max(low, plot.bottom() - units(3)));
            // Near the numbers of the other axis a number may have to step aside a little.
            for (double shift : {0.0, -4.0, 4.0, -8.0, 8.0, -12.0, 12.0, -16.0, 16.0}) {
                const Label label{x, wanted + units(shift), size, text, palette_.text};
                if (!claim(label.room())) continue;
                write(label);
                break;
            }
        }
        if (!scale.caption.empty()) {
            const double space = onLeft ? atX - usedLeft - plot.x - units(4) : plot.right() - atX - usedRight - units(4);
            const std::string text = fitText(scale.caption, size, space);
            const double width = textWidth(text, size);
            const Label label{onLeft ? atX - usedLeft - width : atX + usedRight, plot.y + size * capital + units(5), size, text, palette_.softText};
            if (!text.empty() && claim(label.room())) write(label);
        }
    }
}

void Scene::addAsymptotes() {
    const Rect plot = layout_.plot;
    const auto add = [&](Function f, std::vector<Line> lines) {
        if (lines.empty()) return;
        Stroke stroke;
        stroke.lines = std::move(lines);
        stroke.width = units(1.2);
        stroke.colour = curveColour(f).faded(0.5);
        stroke.dash = units(5);
        stroke.clip = plot;
        below_.push_back(std::move(stroke));
    };
    if (settings_.functions.has(Function::Tan) && pi * frame_.scaleX >= units(12)) {
        std::vector<Line> lines;
        for (double k = std::ceil(frame_.left / pi - 0.5); (k + 0.5) * pi <= frame_.right(); ++k) {
            const double x = frame_.pixelOfPi(k + 0.5);
            lines.push_back({{x, plot.y}, {x, plot.bottom()}});
        }
        add(Function::Tan, std::move(lines));
    }
    if (settings_.functions.has(Function::Atan)) {
        std::vector<Line> lines;
        for (double y : {pi / 2, -pi / 2}) {
            const double row = frame_.pixelY(y);
            if (row > plot.y && row < plot.bottom()) lines.push_back({{plot.x, row}, {plot.right(), row}});
        }
        add(Function::Atan, std::move(lines));
    }
}

/// Every curve gets its name at a free place near its right end, because not everybody can tell the colours apart.
void Scene::addCurveLabels() {
    const Rect plot = layout_.plot;
    const Rect inner = plot.grown(-units(4));
    const double size = units(numberText + 1);
    Map map(plot, units(3));
    for (const auto& lines : curves_) map.add(lines);
    const double axisX = frame_.pixelX(0);
    const double axisY = frame_.pixelY(0);
    if (axisX > plot.x && axisX < plot.right()) map.add({{{axisX, plot.y}, {axisX, plot.bottom()}}});
    if (axisY > plot.y && axisY < plot.bottom()) map.add({{{plot.x, axisY}, {plot.right(), axisY}}});
    for (Function f : allFunctions) {
        const auto& lines = curves_[index(f)];
        const std::string text = shortName(f);
        const double width = textWidth(text, size);
        const double height = size * capital;
        const double off = units(7);
        // Points of the curve from right to left, not too close to each other.
        std::vector<Point> places;
        for (const Line& line : lines)
            for (const Point& p : line)
                if (inner.contains(p.x, p.y)) places.push_back(p);
        std::stable_sort(places.begin(), places.end(), [](Point a, Point b) { return a.x > b.x; });
        Point last{1e9, 1e9};
        int tries = 0;
        for (const Point& p : places) {
            if (std::hypot(p.x - last.x, p.y - last.y) < units(8)) continue;
            last = p;
            if (++tries > 400) break;
            bool placed = false;
            for (const Point& corner : {Point{p.x - width - off, p.y - off}, Point{p.x - width - off, p.y + off + height}, Point{p.x + off, p.y - off},
                                        Point{p.x + off, p.y + off + height}, Point{p.x - width / 2, p.y - off}, Point{p.x - width / 2, p.y + off + height}}) {
                const Label label{corner.x, corner.y, size, text, curveColour(f)};
                if (!map.free(label.room()) || !claim(label.room())) continue;
                below_.push_back(Box{label.room(), palette_.background.faded(0.8)});
                below_.push_back(label);
                placed = true;
                break;
            }
            if (placed) break;
        }
    }
}

void Scene::addLegend() {
    if (layout_.legend.empty()) return;
    above_.push_back(Box{layout_.legend, palette_.panel});
    for (const Layout::Entry& entry : layout_.entries) {
        const Function f = entry.function;
        const bool on = settings_.functions.has(f);
        const Rect area = entry.area;
        const double middle = area.y + area.height / 2;
        const double side = units(13);
        const Rect box = wholePixels(area.x, middle - side / 2, side, side);
        if (on) {
            above_.push_back(Box{box, curveColour(f)});
            Stroke tick;
            tick.width = units(2);
            tick.colour = palette_.background;
            tick.clip = layout_.legend;
            tick.lines = {{{box.x + side * 0.22, box.y + side * 0.52}, {box.x + side * 0.42, box.y + side * 0.74}, {box.x + side * 0.8, box.y + side * 0.26}}};
            above_.push_back(std::move(tick));
        } else {
            addOutline(above_, box, units(1.6), curveColour(f));
        }
        const double size = units(15);
        const std::string name = layout_.longNames ? longName(f) : shortName(f);
        const double x = area.x + side + units(7);
        above_.push_back(Label{x, middle + size * capital / 2, size, name, on ? palette_.text : palette_.softText});
        const std::string key(1, static_cast<char>(keyOf(f) - 'a' + 'A'));
        const double keySize = units(12);
        const Rect cap = wholePixels(x + textWidth(name, size) + units(8), middle - units(9), units(18), units(18));
        addOutline(above_, cap, units(1), palette_.softText.faded(0.7));
        above_.push_back(Label{cap.x + (cap.width - textWidth(key, keySize)) / 2, middle + keySize * capital / 2, keySize, key, palette_.softText});
    }
}

// ---------------------------------------------------------------- the unit circle

namespace {

constexpr double farOutside = 20;  // times the radius; the circle fills a third of the smaller side of its area

struct CircleFrame {
    Point middle;
    double radius;

    Point at(double x, double y) const { return {middle.x + x * radius, middle.y - y * radius}; }
    Point onCircle(double angle) const { return at(std::cos(angle), std::sin(angle)); }
};

CircleFrame circleFrame(const Rect& area, double scale) {
    const double side = std::min(area.width, area.height);
    // More room at the right, where the tangent is, and below for the text.
    return {{area.x + area.width / 2 - side * 0.04, area.y + area.height / 2 - 8 * scale}, side * 0.36};
}

}  // namespace

void Scene::addCircle() {
    const Rect area = layout_.circle;
    if (area.empty()) return;
    const CircleFrame c = circleFrame(area, layout_.scale);
    Stroke lines;
    lines.width = units(1);
    lines.colour = palette_.axis.faded(0.5);
    lines.clip = area;
    lines.lines = {{c.at(-1.2, 0), c.at(1.3, 0)}, {c.at(0, -1.2), c.at(0, 1.2)}, {{c.at(1, 0).x, area.y}, {c.at(1, 0).x, area.bottom()}}};
    above_.push_back(lines);
    Stroke circle;
    circle.width = units(1.6);
    circle.colour = palette_.axis;
    circle.clip = area;
    Line ring;
    for (int i = 0; i <= 180; ++i) ring.push_back(c.onCircle(i * pi / 90));
    circle.lines = {ring};
    above_.push_back(circle);
    above_.push_back(Box{wholePixels(layout_.plot.y > area.y ? area.x : area.right() - units(1), layout_.plot.y > area.y ? area.bottom() - units(1) : area.y,
                                     layout_.plot.y > area.y ? area.width : units(1), layout_.plot.y > area.y ? units(1) : area.height),
                         palette_.grid});
}

/// The angle that belongs to x, with its sine, cosine and tangent. If only inverse functions are visible, x is the length, and the picture
/// shows the angle that the function gives for it.
void Scene::addAngle(std::vector<Item>& items, double place) const {
    const Rect area = layout_.circle;
    if (area.empty()) return;
    const CircleFrame c = circleFrame(area, layout_.scale);
    const auto add = [&](std::vector<Line> lines, double width, Colour colour, double dash = 0) {
        Stroke stroke;
        stroke.lines = std::move(lines);
        stroke.width = units(width);
        stroke.colour = colour;
        stroke.dash = dash;
        stroke.clip = area;
        items.push_back(std::move(stroke));
    };
    const auto arc = [&](double angle, double radius, Colour colour) {
        // Whole turns are not drawn one over the other.
        const double turn = std::fmod(angle, 2 * pi);
        Line line;
        const int steps = 2 + static_cast<int>(std::abs(turn) / 0.05);
        for (int i = 0; i <= steps; ++i) {
            const double t = turn * i / steps;
            line.push_back(c.at(radius * std::cos(t), radius * std::sin(t)));
        }
        add({line}, 2, colour);
    };
    std::string text;
    const auto angleText = [](double angle) {
        return withMinusSign(formatFixed(angle, 2)) + " = " + withMinusSign(formatFixed(angle * 180 / pi, 1)) + "\xc2\xb0";
    };
    if (settings_.functions.anyInverse() && !settings_.functions.anyDirect()) {
        double radius = 0.3;
        for (Function f : allFunctions) {
            if (!settings_.functions.has(f)) continue;
            const auto angle = evaluate(f, {place, false}, Unit::Radians);
            if (!angle) continue;
            const Point end = c.onCircle(*angle);
            if (f == Function::Asin) add({{c.at(0, place), end}}, 1.5, curveColour(f), units(4));
            if (f == Function::Acos) add({{c.at(place, 0), end}}, 1.5, curveColour(f), units(4));
            if (f == Function::Atan) add({{end, c.at(1, place)}, {c.at(1, 0), c.at(1, place)}}, 1.5, curveColour(f), units(4));
            add({{c.at(0, 0), end}}, 2.5, curveColour(f));
            arc(*angle, radius, curveColour(f));
            add({{end}}, 8, curveColour(f));
            radius += 0.14;
        }
        text = "x = " + withMinusSign(formatFixed(place, 2));
    } else {
        const double sine = std::sin(place);
        const double cosine = std::cos(place);
        const Point end = c.at(cosine, sine);
        const double tangent = std::clamp(std::tan(place), -farOutside, farOutside);
        // The angle's line goes on to the tangent, backwards in the left half of the circle. It ends far outside the picture at the latest.
        const double reach = std::min(1 / std::abs(cosine), farOutside) * (cosine < 0 ? -1 : 1);
        const Point onTangent = c.at(cosine * reach, sine * reach);
        add({{cosine < 0 ? c.at(0, 0) : end, onTangent}}, 1, palette_.softText, units(4));
        add({{c.at(1, 0), c.at(1, tangent)}}, 3, curveColour(Function::Tan));
        add({{c.at(0, 0), c.at(cosine, 0)}}, 3, curveColour(Function::Cos));
        add({{c.at(cosine, 0), end}}, 3, curveColour(Function::Sin));
        add({{c.at(0, 0), end}}, 2, palette_.text);
        arc(place, 0.25, palette_.text);
        add({{end}}, 8, palette_.text);
        text = "angle " + angleText(place);
    }
    const double size = units(readingText);
    const std::string shown = fitText(text, size, area.width - units(8));
    items.push_back(Label{area.x + (area.width - textWidth(shown, size)) / 2, area.bottom() - units(8), size, shown, palette_.text});
}

// ---------------------------------------------------------------- everything that moves

double Scene::placeAt(double time) const {
    const double period = periodOf(settings_.animation);
    return frame_.left + std::fmod(std::max(time, 0.0), period) / period * (frame_.right() - frame_.left);
}

int Scene::border(double time) const {
    if (settings_.animation != Animation::Trace) return width_;
    return static_cast<int>(std::lround(std::clamp(frame_.pixelX(placeAt(time)), layout_.plot.x, layout_.plot.right())));
}

void Scene::addPoints(std::vector<Item>& items, const Cursor& cursor) const {
    const double x = frame_.pixelX(cursor.place);
    if (x < layout_.plot.x || x >= layout_.plot.right()) return;
    items.push_back(Box{wholePixels(x - units(1) / 2, layout_.plot.y, units(1), layout_.plot.height), palette_.softText.faded(0.6)});
    if (cursor.row) items.push_back(Box{wholePixels(layout_.plot.x, *cursor.row - units(1) / 2, layout_.plot.width, units(1)), palette_.softText.faded(0.6)});
    Amount amount{cursor.place, false};
    if (cursor.mark && cursor.mark->value.ofPi) amount = cursor.mark->value;
    for (Function f : allFunctions) {
        if (!settings_.functions.has(f)) continue;
        const auto value = evaluate(f, amount, Unit::Radians);
        if (!value) continue;
        const double y = frame_.pixelY(*value);
        if (y < layout_.plot.y || y > layout_.plot.bottom()) continue;
        for (const auto& [width, colour] : {std::pair{12.0, palette_.background}, {8.0, curveColour(f)}}) {
            Stroke disc;
            disc.lines = {{{x, y}}};
            disc.width = units(width);
            disc.colour = colour;
            disc.clip = layout_.plot;
            items.push_back(std::move(disc));
        }
    }
}

/// A small table of the values, in the upper left corner of the plot or beside a point.
void Scene::addReading(std::vector<Item>& items, const Cursor& cursor, std::optional<Point> beside) const {
    const std::vector<ReadingLine> lines = readingAt(settings_, frame_, cursor);
    const Rect plot = layout_.plot;
    double size = units(readingText);
    double widest = 0;
    for (const ReadingLine& line : lines) widest = std::max(widest, textWidth(line.text, size));
    const double border = units(8);
    double row = units(19);
    double width = widest + 2 * border;
    double height = static_cast<double>(lines.size()) * row + border;
    // A very small picture gets a small table, or none if it could not be read anyway.
    const double shrink = std::min({1.0, plot.width / width, plot.height / height});
    if (shrink < 0.6) return;
    size *= shrink;
    row *= shrink;
    width *= shrink;
    height *= shrink;
    double x = plot.x + units(6);
    double y = plot.y + units(6);
    if (beside) {
        x = beside->x + units(14);
        if (x + width > plot.right()) x = beside->x - units(14) - width;
        y = beside->y + units(14);
        if (y + height > plot.bottom()) y = beside->y - units(14) - height;
    }
    x = std::max(plot.x, std::min(x, plot.right() - width));
    y = std::max(plot.y, std::min(y, plot.bottom() - height));
    const Rect box = wholePixels(x, y, width, height);
    items.push_back(Box{box, palette_.panel.faded(0.93)});
    addOutline(items, box, units(1), palette_.softText.faded(0.6));
    double base = y + border * shrink + size * 0.8;
    for (const ReadingLine& line : lines) {
        items.push_back(Label{x + border * shrink, base, size, line.text, line.function ? curveColour(*line.function) : palette_.text});
        base += row;
    }
}

std::vector<Item> Scene::moving(double time) const {
    std::vector<Item> items;
    if (settings_.animation == Animation::None || layout_.plot.empty()) return items;
    Cursor cursor;
    cursor.place = placeAt(time);
    addPoints(items, cursor);
    if (settings_.animation == Animation::Circle) addAngle(items, cursor.place);
    addReading(items, cursor, std::nullopt);
    return items;
}

void Scene::addHelp(std::vector<Item>& items) const {
    const auto& lines = helpLines();
    const double w = width_, h = height_;
    double keys = 0, texts = 0;
    for (const HelpLine& line : lines) {
        keys = std::max(keys, textWidth(line.keys, 1));
        texts = std::max(texts, textWidth(line.text, 1));
    }
    // One size for which everything fits: 1.55 per line, 1.5 between the columns, 1.2 around.
    const double count = static_cast<double>(lines.size());
    const double size = std::min({units(16), h * 0.98 / (count * 1.55 + 2.4), w * 0.98 / (keys + texts + 1.5 + 2.4)});
    const double width = (keys + texts + 1.5 + 2.4) * size;
    const double height = (count * 1.55 + 2.4) * size;
    const Rect box = wholePixels((w - width) / 2, (h - height) / 2, width, height);
    items.push_back(Box{{0, 0, w, h}, palette_.background.faded(0.6)});
    items.push_back(Box{box, palette_.panel});
    addOutline(items, box, units(1.5), palette_.softText);
    double base = box.y + size * (1.2 + 1.1);
    for (const HelpLine& line : lines) {
        items.push_back(Label{box.x + 1.2 * size, base, size, line.keys, palette_.curves[3]});
        items.push_back(Label{box.x + (1.2 + keys + 1.5) * size, base, size, line.text, palette_.text});
        base += 1.55 * size;
    }
}

std::vector<Item> Scene::extras(const Extras& extras) const {
    std::vector<Item> items;
    const Rect plot = layout_.plot;
    if (extras.cursor && !plot.empty()) {
        const double x = frame_.pixelX(extras.cursor->place);
        if (x >= plot.x && x < plot.right()) {
            addPoints(items, *extras.cursor);
            addReading(items, *extras.cursor, Point{x, extras.cursor->row ? *extras.cursor->row : plot.y + plot.height * 0.62});
        }
    }
    if (!extras.message.empty()) {
        const double size = units(readingText);
        const std::string text = fitText(extras.message, size, width_ - units(28));
        const double width = textWidth(text, size) + units(16);
        const double height = units(24);
        const Rect box = wholePixels(units(6), height_ - units(6) - height, width, height);
        if (!text.empty() && box.y > layout_.legend.bottom()) {
            items.push_back(Box{box, palette_.panel.faded(0.95)});
            addOutline(items, box, units(1), palette_.softText);
            items.push_back(Label{box.x + units(8), box.y + (height + size * capital) / 2, size, text, palette_.text});
        }
    }
    if (extras.help) addHelp(items);
    return items;
}

// ---------------------------------------------------------------- putting it together

void Scene::addCurves(std::vector<Item>& items, Look look, const Rect& clip) const {
    if (clip.empty()) return;
    for (Function f : allFunctions) {
        const auto& lines = curves_[index(f)];
        if (lines.empty()) continue;
        Stroke stroke;
        stroke.lines = lines;
        stroke.width = std::max(1.5, units(curveWidth));
        stroke.colour = look == Look::Bright ? curveColour(f) : curveColour(f).faded(0.3);
        stroke.clip = clip;
        items.push_back(std::move(stroke));
    }
}

Drawing Scene::still(Look look) const {
    Drawing drawing;
    drawing.width = width_;
    drawing.height = height_;
    drawing.background = palette_.background;
    drawing.items = below_;
    addCurves(drawing.items, look, layout_.plot);
    drawing.items.insert(drawing.items.end(), above_.begin(), above_.end());
    return drawing;
}

Drawing Scene::picture(double time) const {
    if (settings_.animation != Animation::Trace) {
        Drawing drawing = still(Look::Bright);
        const std::vector<Item> more = moving(time);
        drawing.items.insert(drawing.items.end(), more.begin(), more.end());
        return drawing;
    }
    Drawing drawing;
    drawing.width = width_;
    drawing.height = height_;
    drawing.background = palette_.background;
    drawing.items = below_;
    const Rect plot = layout_.plot;
    const double middle = border(time);
    addCurves(drawing.items, Look::Bright, {plot.x, plot.y, middle - plot.x, plot.height});
    addCurves(drawing.items, Look::Faint, {middle, plot.y, plot.right() - middle, plot.height});
    drawing.items.insert(drawing.items.end(), above_.begin(), above_.end());
    const std::vector<Item> more = moving(time);
    drawing.items.insert(drawing.items.end(), more.begin(), more.end());
    return drawing;
}

}  // namespace trig
