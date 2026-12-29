// View, curves, pixels, files and the arrangement of the picture.
#include <algorithm>

#ifdef TRIG_TEST_PNG
#include <png.h>
#endif

#include "helpers.hpp"
#include "trig/curve.hpp"
#include "trig/export.hpp"
#include "trig/lettering.hpp"
#include "trig/raster.hpp"

using namespace trig;

namespace {

double plain(Function f, double x) { return evaluate(f, {x, false}, Unit::Radians).value_or(NAN); }

double distance(Point p, Point a, Point b) {
    const double dx = b.x - a.x, dy = b.y - a.y;
    const double square = dx * dx + dy * dy;
    const double t = square > 0 ? std::clamp(((p.x - a.x) * dx + (p.y - a.y) * dy) / square, 0.0, 1.0) : 0;
    return std::hypot(p.x - a.x - dx * t, p.y - a.y - dy * t);
}

double distance(Point p, const std::vector<Line>& lines) {
    double best = 1e300;
    for (const Line& line : lines)
        for (std::size_t i = 1; i < line.size(); ++i) best = std::min(best, distance(p, line[i - 1], line[i]));
    return best;
}

/// An upper limit for the distance of a pixel from the exact curve: straight up or down to it, or to the left or right.
double distanceToCurve(Function f, const Frame& frame, Point p) {
    const double x = frame.planeX(p.x), y = frame.planeY(p.y);
    const double here = plain(f, x);
    double best = std::isnan(here) ? 1e300 : std::abs(here - y) * frame.scaleY;
    // All places with this value; a value outside the range is moved into it first.
    const auto reach = [&](double value, double place) { best = std::min(best, std::hypot((place - x) * frame.scaleX, (value - y) * frame.scaleY)); };
    const auto nearest = [&](double place, double period) { return place + std::nearbyint((x - place) / period) * period; };
    const double inside = std::clamp(y, -1.0, 1.0);
    switch (f) {
        case Function::Sin:
            reach(inside, nearest(std::asin(inside), 2 * pi));
            reach(inside, nearest(pi - std::asin(inside), 2 * pi));
            break;
        case Function::Cos:
            reach(inside, nearest(std::acos(inside), 2 * pi));
            reach(inside, nearest(-std::acos(inside), 2 * pi));
            break;
        case Function::Tan: reach(y, nearest(std::atan(y), pi)); break;
        case Function::Asin: reach(std::clamp(y, -pi / 2, pi / 2), std::sin(std::clamp(y, -pi / 2, pi / 2))); break;
        case Function::Acos: reach(std::clamp(y, 0.0, pi), std::cos(std::clamp(y, 0.0, pi))); break;
        case Function::Atan:
            if (std::abs(y) < pi / 2) reach(y, std::tan(y));
            break;
    }
    return best;
}

View randomView(Dice& dice) {
    View view;
    view.width = std::pow(10, dice.between(-6, 6));
    view.x = dice.below(3) == 0 ? 0 : dice.between(-1, 1) * std::pow(10, dice.between(-3, 3));
    view.y = dice.below(2) == 0 ? 0 : dice.between(-2, 2);
    view.stretch = dice.below(2) == 0 ? 1 : std::pow(10, dice.between(-1, 1));
    if (dice.below(4) == 0) view.height = std::pow(10, dice.between(-3, 2));
    return view;
}

bool dense(const Frame& frame) { return pi * frame.scaleX < 1; }

}  // namespace

// ---------------------------------------------------------------- the visible part

TEST(view, pixels_and_plane) {
    View view;
    const Frame frame = layView(view, {0, 40, 1280, 680});
    CHECK(near(frame.left, -2 * pi, 1e-12) && near(frame.right(), 2 * pi, 1e-12));
    CHECK(frame.top > 3.3 && frame.top < 3.4);  // room for all of acos
    CHECK(near(frame.scaleX, frame.scaleY, 1e-12));
    CHECK(near(frame.pixelY(0), 380, 1e-9));
    CHECK(near(frame.planeX(frame.pixelX(1.25)), 1.25, 1e-12));
    CHECK(near(frame.planeY(frame.pixelY(-0.5)), -0.5, 1e-12));
    // A given height stays, whatever the shape of the window.
    view.height = 2;
    for (double height : {100.0, 700.0}) {
        const Frame other = layView(view, {0, 0, 1280, height});
        CHECK(near(other.top, 1, 1e-12) && near(other.bottom(), -1, 1e-12));
    }
}

TEST(view, zoom_keeps_the_place_under_the_mouse) {
    Dice dice(1);
    const Rect plot{10, 50, 700, 400};
    for (int i = 0; i < 500; ++i) {
        View view = randomView(dice);
        view.x = std::clamp(view.x, -100.0, 100.0);
        const Point pixel{dice.between(plot.x, plot.right()), dice.between(plot.y, plot.bottom())};
        const Frame before = layView(view, plot);
        const double x = before.planeX(pixel.x), y = before.planeY(pixel.y);
        const double factorX = dice.between(0.5, 2), factorY = dice.below(2) ? factorX : dice.between(0.5, 2);
        const Frame after = layView(zoomed(view, plot, pixel, factorX, factorY), plot);
        CHECK(near(after.pixelX(x), pixel.x, 0.01));
        CHECK(near(after.pixelY(y), pixel.y, 0.01) || std::abs(y) > 1e5);
    }
}

TEST(view, zoom_stops_at_the_limits) {
    const Rect plot{0, 0, 800, 600};
    View view;
    for (int i = 0; i < 300; ++i) {
        const double before = view.width;
        view = zoomed(view, plot, {200, 300}, 0.8, 0.8);
        CHECK(view.width <= before && view.width >= smallestWidth);
        CHECK(near(view.stretch, 1, 1e-9));
    }
    CHECK(near(view.width, smallestWidth, 1e-15));
    // At the limit nothing moves any more.
    const View same = zoomed(view, plot, {200, 300}, 0.8, 0.8);
    CHECK(same.x == view.x && same.y == view.y && same.width == view.width);
    for (int i = 0; i < 300; ++i) view = zoomed(view, plot, {400, 300}, 1.3, 1.3);
    CHECK(near(view.width, largestWidth, 1e-3));
    for (int i = 0; i < 500; ++i) view = moved(view, plot, 800, -600);
    CHECK(view.x == farthestMiddle && view.y == farthestMiddle);
}

TEST(view, only_one_direction) {
    const Rect plot{0, 0, 800, 600};
    const View view;
    const Frame before = layView(view, plot);
    const Frame wide = layView(zoomed(view, plot, {400, 300}, 0.5, 1), plot);
    CHECK(near(wide.scaleX, before.scaleX * 2, 1e-9) && near(wide.scaleY, before.scaleY, 1e-9));
    const Frame high = layView(zoomed(view, plot, {400, 300}, 1, 0.5), plot);
    CHECK(near(high.scaleX, before.scaleX, 1e-9) && near(high.scaleY, before.scaleY * 2, 1e-9));
}

// ---------------------------------------------------------------- curves

TEST(curves, lie_on_the_function) {
    Dice dice(2);
    int measured = 0;
    for (int i = 0; i < 200; ++i) {
        const Frame frame = layView(randomView(dice), {0, 30, 400.0 + dice.below(400), 200.0 + dice.below(400)});
        for (Function f : allFunctions) {
            if (!isInverse(f) && dense(frame)) continue;
            const auto lines = curveLines(f, frame);
            for (int k = 0; k < 40 && !lines.empty(); ++k) {
                const Line& line = lines[static_cast<std::size_t>(dice.below(static_cast<int>(lines.size())))];
                CHECK(line.size() >= 2);
                const auto n = static_cast<std::size_t>(1 + dice.below(static_cast<int>(line.size()) - 1));
                const double part = dice.between(0, 1);
                const Point p{line[n - 1].x + (line[n].x - line[n - 1].x) * part, line[n - 1].y + (line[n].y - line[n - 1].y) * part};
                const double off = distanceToCurve(f, frame, p);
                CHECK(off < 0.5);
                ++measured;
            }
        }
    }
    CHECK(measured > 10000);
}

TEST(curves, are_complete) {
    Dice dice(3);
    int measured = 0;
    for (int i = 0; i < 200; ++i) {
        const Frame frame = layView(randomView(dice), {0, 30, 400.0 + dice.below(400), 200.0 + dice.below(400)});
        for (Function f : allFunctions) {
            const auto lines = curveLines(f, frame);
            for (int k = 0; k < 60; ++k) {
                const double px = dice.between(0, frame.plot.width);
                const double y = plain(f, frame.planeX(px));
                if (std::isnan(y)) continue;
                const double py = frame.pixelY(y);
                if (py < frame.plot.y || py > frame.plot.bottom()) continue;
                CHECK(distance({px, py}, lines) < 0.55);
                ++measured;
            }
        }
    }
    CHECK(measured > 10000);
}

TEST(curves, tangent_never_crosses_a_pole) {
    Dice dice(4);
    for (int i = 0; i < 200; ++i) {
        const Frame frame = layView(randomView(dice), {0, 0, 500, 300});
        if (dense(frame)) continue;
        for (const Line& line : curveLines(Function::Tan, frame)) {
            const auto [left, right] = std::minmax_element(line.begin(), line.end(), [](Point a, Point b) { return a.x < b.x; });
            const double from = frame.planeX(left->x) / pi - 0.5, to = frame.planeX(right->x) / pi - 0.5;
            const double tolerance = 1e-9 * (1 + std::abs(from)) + 1e-9 / frame.scaleX;
            CHECK(std::floor(to - tolerance) < std::ceil(from + tolerance) || std::ceil(from + tolerance) > to - tolerance);
        }
    }
    // The usual view: four poles, so five branches, and each one leaves at the upper and the lower edge.
    const Frame frame = layView(View{}, {0, 0, 1280, 700});
    const auto lines = curveLines(Function::Tan, frame);
    CHECK_EQUAL(lines.size(), 5U);
    for (std::size_t i = 1; i + 1 < lines.size(); ++i) {
        CHECK(lines[i].front().y >= 700);
        CHECK(lines[i].back().y <= 0);
    }
}

TEST(curves, inverse_functions_reach_their_ends) {
    const Frame frame = layView(View{}, {0, 0, 1280, 700});
    const auto has = [&](Function f, double x, double y) {
        for (const Line& line : curveLines(f, frame))
            for (Point p : line)
                if (near(p.x, frame.pixelX(x), 1e-6) && near(p.y, frame.pixelY(y), 1e-6)) return true;
        return false;
    };
    CHECK(has(Function::Acos, -1, pi));
    CHECK(has(Function::Acos, 1, 0));
    CHECK(has(Function::Asin, -1, -pi / 2));
    CHECK(has(Function::Asin, 1, pi / 2));
    CHECK_EQUAL(curveLines(Function::Acos, frame).size(), 1U);
    CHECK_EQUAL(curveLines(Function::Atan, frame).size(), 1U);
    CHECK_EQUAL(curveLines(Function::Sin, frame).size(), 1U);
    for (const Line& line : curveLines(Function::Asin, frame))
        for (Point p : line) CHECK(p.x >= frame.pixelX(-1) - 1e-9 && p.x <= frame.pixelX(1) + 1e-9);
}

TEST(curves, extreme_views) {
    View view;
    view.width = 0.002;
    CHECK_EQUAL(curveLines(Function::Sin, layView(view, {0, 0, 800, 600})).size(), 1U);
    view.width = 2000;
    const auto band = curveLines(Function::Sin, layView(view, {0, 0, 600, 400}));
    CHECK_EQUAL(band.size(), 1U);
    CHECK(band.front().size() >= 1200);
    // Nothing visible, nothing drawn; and strange sizes do no harm.
    view = View{};
    view.y = 100;
    for (Function f : {Function::Sin, Function::Asin, Function::Atan}) CHECK(curveLines(f, layView(view, {0, 0, 800, 600})).empty());
    for (Function f : allFunctions) {
        CHECK(curveLines(f, layView(View{}, {0, 0, 0, 0})).empty());
        curveLines(f, layView(View{}, {0, 0, 1, 1}));
        view = {1e6, 1e6, 1e-6, 1, {}};
        curveLines(f, layView(view, {0, 0, 16384, 16384}));
        view = {-1e6, 0, 1e6, 1, 1e-6};
        curveLines(f, layView(view, {0, 0, 1000, 64}));
    }
}

// ---------------------------------------------------------------- pixels

TEST(raster, lines_have_the_same_width_in_every_direction) {
    for (int degrees = 0; degrees < 180; degrees += 7) {
        Raster raster(100, 100);
        raster.fill({0, 0, 0});
        const double c = std::cos(degrees * pi / 180), s = std::sin(degrees * pi / 180);
        Stroke stroke;
        stroke.lines = {{{50.3 - 30 * c, 50.6 - 30 * s}, {50.3 + 30 * c, 50.6 + 30 * s}}};
        stroke.width = 2.5;
        stroke.colour = {255, 255, 255};
        stroke.clip = {0, 0, 100, 100};
        raster.paint({stroke});
        double sum = 0;
        for (int y = 0; y < 100; ++y)
            for (int x = 0; x < 100; ++x) sum += raster.at(x, y).red / 255.0;
        CHECK(near(sum, 60 * 2.5 + pi * 1.25 * 1.25, 3));  // with round ends
        CHECK_EQUAL(static_cast<int>(raster.at(50, 50).red), 255);
    }
}

TEST(raster, overlapping_lines_of_one_stroke_do_not_add_up) {
    Raster raster(20, 20);
    raster.fill({0, 0, 0});
    Stroke stroke;
    stroke.lines = {{{2, 10}, {18, 10}}, {{2, 10}, {18, 10}}, {{10, 2}, {10, 18}}};
    stroke.width = 4;
    stroke.colour = Colour{200, 200, 200}.faded(0.5);
    stroke.clip = {0, 0, 12, 20};
    raster.paint({stroke});
    CHECK_EQUAL(static_cast<int>(raster.at(5, 10).red), 100);
    CHECK_EQUAL(static_cast<int>(raster.at(10, 10).red), 100);
    CHECK_EQUAL(static_cast<int>(raster.at(15, 10).red), 0);  // outside the clip
}

TEST(raster, parts_are_the_same_as_the_whole) {
    Settings settings = settingsFor({allFunctions.begin(), allFunctions.end()});
    settings.animation = Animation::Trace;
    const Drawing drawing = Scene(settings, 500, 333, 1).picture(2);
    Raster whole(500, 333);
    whole.paint(drawing);
    for (int top = 0; top < 333; top += 50) {
        const int height = std::min(50, 333 - top);
        Raster part(500, height, top);
        part.paint(drawing);
        const auto start = whole.pixels().begin() + static_cast<std::ptrdiff_t>(top) * 500 * 4;
        CHECK(std::equal(part.pixels().begin(), part.pixels().end(), start));
    }
}

TEST(raster, strange_input) {
    Raster raster(10, 10);
    Stroke stroke;
    stroke.lines = {{}, {{1e300, 1e300}, {-1e300, 5}}, {{5, 5}}, {{3, 3}, {3, 3}}};
    stroke.clip = {-1e300, -1e300, 2e300, 2e300};
    raster.paint({stroke, Box{{-1e300, 2, 2e300, 1e300}, {1, 2, 3}}, Label{-1e9, 5, 15, "x", {}}, Label{0, 5, 0, "x", {}}});
    Raster nothing(0, 0);
    nothing.paint({stroke});
    CHECK(nothing.pixels().empty());
}

// ---------------------------------------------------------------- letters

TEST(letters, every_used_character_has_a_shape) {
    const Glyph& box = glyphFor(0x1f600);
    const auto known = [&](std::string_view text) {
        while (!text.empty()) CHECK(&glyphFor(nextCharacter(text)) != &box);
    };
    for (char c = ' '; c < 127; ++c) known(std::string(1, c));
    known("\xcf\x80\xc2\xb0\xe2\x88\x92");
    for (const HelpLine& line : helpLines()) {
        known(line.keys);
        known(line.text);
    }
}

TEST(letters, stay_inside_their_width) {
    for (char32_t c = U'!'; c < 127; ++c) {
        const Glyph& glyph = glyphFor(c);
        for (const auto& line : glyph.lines)
            for (Point p : line) {
                CHECK(p.x >= -0.25 && p.x <= glyph.width + 0.25);
                CHECK(p.y >= -2.5 && p.y <= 8.5);
            }
    }
}

TEST(letters, damaged_text) {
    for (const char* text : {"\xff", "\xe2\x88", "\xcf", "a\xc0\x80z", "\xf5\x80\x80\x80"}) {
        std::string_view rest = text;
        while (!rest.empty()) nextCharacter(rest);
        textWidth(text, 10);
    }
    CHECK_EQUAL(fitText("a long text", 10, 30), "a lo...");
    CHECK_EQUAL(fitText("a long text", 10, 1), "");
    CHECK_EQUAL(fitText("short", 10, 100), "short");
}

// ---------------------------------------------------------------- the arrangement

TEST(layout, legend_fits_every_width) {
    for (int width = 480; width <= 4000; width += 13) {
        for (int height : {320, 700}) {
            const Settings settings;
            const Scene scene(settings, width, height, 1);
            const Layout& layout = scene.layout();
            CHECK_EQUAL(layout.entries.size(), 6U);
            CHECK(layout.plot.height >= height * 0.7);
            std::vector<Rect> rooms;
            for (const Label& label : labelsOf(scene.still(Scene::Look::Bright).items)) rooms.push_back(label.room());
            for (std::size_t i = 0; i < rooms.size(); ++i) {
                CHECK((Rect{0, 0, static_cast<double>(width), static_cast<double>(height)}.holds(rooms[i])));
                for (std::size_t j = 0; j < i; ++j) CHECK(!rooms[i].meets(rooms[j]));
            }
            for (std::size_t i = 0; i < 6; ++i)
                for (std::size_t j = 0; j < i; ++j) CHECK(!layout.entries[i].area.meets(layout.entries[j].area));
        }
    }
}

TEST(layout, no_text_covers_another_one) {
    Dice dice(5);
    for (int i = 0; i < 400; ++i) {
        Settings settings;
        settings.functions.clear();
        for (Function f : allFunctions) settings.functions.set(f, dice.below(2) == 0);
        settings.unit = dice.below(2) ? Unit::Degrees : Unit::Radians;
        settings.animation = dice.below(3) == 0 ? Animation::Circle : Animation::None;
        settings.decimalX = dice.below(3) == 0;
        settings.view = dice.below(3) == 0 ? View{} : randomView(dice);
        const double scale = dice.below(3) == 0 ? 2 : 1;
        const int width = static_cast<int>(scale * (480 + dice.below(1000))), height = static_cast<int>(scale * (320 + dice.below(700)));
        const Scene scene(settings, width, height, scale);
        const Rect whole{0, 0, static_cast<double>(width), static_cast<double>(height)};
        std::vector<Label> labels = labelsOf(scene.still(Scene::Look::Bright).items);
        for (std::size_t a = 0; a < labels.size(); ++a) {
            CHECK(whole.holds(labels[a].room()));
            for (std::size_t b = 0; b < a; ++b) CHECK(!labels[a].room().meets(labels[b].room()));
        }
        CHECK_EQUAL(scene.layout().entries.size(), 6U);
    }
}

TEST(layout, all_large_marks_have_their_number) {
    for (const auto& [width, height] : {std::pair{480, 320}, {800, 600}, {1280, 720}, {1920, 1080}, {600, 900}}) {
        for (Unit unit : {Unit::Radians, Unit::Degrees}) {
            for (const std::vector<Function>& functions : {std::vector<Function>{Function::Sin}, {Function::Acos}, {Function::Tan, Function::Atan}}) {
                Settings settings = settingsFor(functions);
                settings.unit = unit;
                const Scene scene(settings, width, height, 1);
                const auto items = scene.still(Scene::Look::Bright).items;
                const Frame& frame = scene.frame();
                const Spacing x = marksOfX(settings, frame, 1), y = marksOfY(settings, frame, 1);
                for (const Mark& mark : marksBetween(x, meaningOfX(settings), frame.left, frame.right()))
                    if (mark.large) CHECK(hasLabel(items, mark.number == 0 ? "0" : markText(x, meaningOfX(settings), mark.number)));
                for (const Mark& mark : marksBetween(y, meaningOfY(settings), frame.bottom(), frame.top))
                    if (mark.large && mark.number != 0) CHECK(hasLabel(items, markText(y, meaningOfY(settings), mark.number)));
                int origins = 0;
                for (const Label& label : labelsOf(items)) origins += label.text == "0";
                CHECK_EQUAL(origins, 1);
            }
        }
    }
}

TEST(layout, two_scales_in_degrees_for_both_kinds) {
    Settings settings = settingsFor({Function::Sin, Function::Asin});
    CHECK(!hasSecondScale(settings));
    settings.unit = Unit::Degrees;
    CHECK(hasSecondScale(settings));
    const auto items = Scene(settings, 1000, 700, 1).still(Scene::Look::Bright).items;
    for (const char* text : {"x in degrees: sin", "x as a number: asin", "y as a number: sin", "y in degrees: asin", "90\xc2\xb0", "2"}) CHECK(hasLabel(items, text));
    settings.functions = setOf({Function::Asin});
    CHECK(meaningOfX(settings) == Meaning::Number && meaningOfY(settings) == Meaning::Degrees);
    settings.functions = setOf({Function::Sin});
    CHECK(meaningOfX(settings) == Meaning::Degrees && meaningOfY(settings) == Meaning::Number);
}

TEST(layout, curves_have_names) {
    const std::vector<Function> all(allFunctions.begin(), allFunctions.end());
    // The legend has long names at this size, so the short ones are those of the curves.
    const auto items = Scene(settingsFor(all), 1280, 720, 1).still(Scene::Look::Bright).items;
    for (Function f : all) CHECK(hasLabel(items, shortName(f)));
}

TEST(layout, numbers_at_the_edge_when_the_axis_is_outside) {
    Settings settings;
    settings.decimalX = true;
    settings.view.x = 20;
    settings.view.y = 5;
    settings.view.width = 8;
    const Scene scene(settings, 800, 600, 1);
    const auto items = scene.still(Scene::Look::Bright).items;
    for (const char* text : {"17", "20", "23", "3", "5", "7"}) CHECK(hasLabel(items, text));
}

TEST(layout, colours_have_contrast) {
    for (Theme theme : {Theme::Dark, Theme::Light}) {
        const Palette& palette = paletteOf(theme);
        for (Colour curve : palette.curves) CHECK(contrast(curve, palette.background) >= 3);
        CHECK(contrast(palette.text, palette.background) >= 7);
        CHECK(contrast(palette.softText, palette.panel) >= 4.5);
        CHECK(contrast(palette.axis, palette.background) >= 4.5);
    }
}

TEST(layout, circle_beside_or_above) {
    Layout layout = layOut(1000, 700, 1, true);
    CHECK(!layout.circle.empty() && layout.circle.right() <= layout.plot.x);
    layout = layOut(500, 900, 1, true);
    CHECK(!layout.circle.empty() && layout.circle.bottom() <= layout.plot.y);
    CHECK(layOut(200, 100, 1, true).circle.empty());
    CHECK(layOut(1000, 700, 1, false).circle.empty());
    for (int width = 1; width < 700; width += 23)
        for (int height = 1; height < 700; height += 23) {
            const Layout any = layOut(width, height, 1, true);
            CHECK(any.plot.width >= 0 && any.plot.height >= 0);
            CHECK((Rect{0, 0, static_cast<double>(width), static_cast<double>(height)}.holds(any.plot)));
        }
}

TEST(layout, help_fits) {
    for (const auto& [width, height] : {std::pair{480, 320}, {1280, 720}, {320, 900}, {64, 64}}) {
        const Scene scene(Settings{}, width, height, 1);
        Extras extras;
        extras.help = true;
        const auto labels = labelsOf(scene.extras(extras));
        CHECK_EQUAL(labels.size(), 2 * helpLines().size());
        for (std::size_t i = 0; i < labels.size(); ++i) {
            CHECK((Rect{0, 0, static_cast<double>(width), static_cast<double>(height)}.holds(labels[i].room())));
            for (std::size_t j = 0; j < i; ++j) CHECK(!labels[i].room().meets(labels[j].room()));
        }
        if (width >= 480) CHECK(labels[0].size >= 12);
    }
}

// ---------------------------------------------------------------- the animation

TEST(animation, place_depends_on_the_time_only) {
    Settings settings;
    settings.animation = Animation::Trace;
    const Scene scene(settings, 800, 600, 1);
    CHECK(near(scene.placeAt(0), -2 * pi, 1e-9));
    CHECK(near(scene.placeAt(2.5), 0, 1e-9));
    CHECK(near(scene.placeAt(7.5), 0, 1e-9));
    CHECK(near(scene.placeAt(1e9 + 2.5), 0, 1e-3));
    CHECK_EQUAL(scene.border(2.5), 400);
}

TEST(animation, point_is_on_the_curve_and_the_circle_has_the_same_angle) {
    Settings settings = settingsFor({Function::Sin});
    settings.animation = Animation::Circle;
    const Scene scene(settings, 1000, 600, 1);
    for (double time : {0.0, 1.0, 3.3, 9.9}) {
        const double x = scene.placeAt(time);
        const auto items = scene.moving(time);
        const Frame& frame = scene.frame();
        const Rect circle = scene.layout().circle;
        bool onCurve = false;
        std::optional<Point> end;
        for (const Item& item : items) {
            const auto* stroke = std::get_if<Stroke>(&item);
            if (!stroke || stroke->lines.size() != 1 || stroke->lines[0].size() != 1) continue;
            const Point p = stroke->lines[0][0];
            if (circle.contains(p.x, p.y))
                end = p;
            else
                onCurve = onCurve || (near(p.x, frame.pixelX(x), 1e-6) && near(p.y, frame.pixelY(std::sin(x)), 1e-6));
        }
        CHECK(onCurve);
        CHECK(end.has_value());
        // Compare with the point of the angle 0, which the middle of the circle gives.
        const double side = std::min(circle.width, circle.height);
        const Point middle{circle.x + circle.width / 2 - side * 0.04, circle.y + circle.height / 2 - 8};
        CHECK(near(std::cos(x), (end->x - middle.x) / (side * 0.36), 1e-9));
        CHECK(near(std::sin(x), (middle.y - end->y) / (side * 0.36), 1e-9));
    }
}

TEST(animation, parts_give_the_complete_picture) {
    for (Animation animation : {Animation::None, Animation::Trace, Animation::Circle}) {
        Settings settings = settingsFor({Function::Sin, Function::Tan, Function::Acos});
        settings.animation = animation;
        const Scene scene(settings, 640, 480, 1);
        Raster bright(640, 480), faint(640, 480), joined(640, 480), whole(640, 480);
        bright.paint(scene.still(Scene::Look::Bright));
        faint.paint(scene.still(Scene::Look::Faint));
        for (double time : {0.0, 1.7, 4.999}) {
            joined.join(bright, faint, scene.border(time));
            joined.paint(scene.moving(time));
            whole.paint(scene.picture(time));
            CHECK(joined.pixels() == whole.pixels());
        }
    }
}

// ---------------------------------------------------------------- reading values

TEST(reading, rounded_numbers_and_their_values) {
    Settings settings = settingsFor({Function::Sin, Function::Asin});
    const Scene scene(settings, 1280, 720, 1);
    Cursor cursor;
    cursor.place = 1.2345678;
    cursor.row = scene.frame().pixelY(0.5);
    auto lines = readingAt(settings, scene.frame(), cursor);
    CHECK_EQUAL(lines.size(), 3U);
    CHECK_EQUAL(lines[0].text, "x = 1.235, y = 0.500");
    CHECK_EQUAL(lines[1].text, "sin x = 0.944148");  // of 1.235
    CHECK_EQUAL(lines[2].text, "asin x is not defined");
    settings.unit = Unit::Degrees;
    lines = readingAt(settings, scene.frame(), cursor);
    CHECK_EQUAL(lines.size(), 4U);
    CHECK_EQUAL(lines[0].text, "x = 70.7\xc2\xb0, y = 0.500");
    CHECK_EQUAL(lines[1].text, "sin x = 0.943801");
    CHECK_EQUAL(lines[2].text, "x = 1.235, y = 28.6\xc2\xb0");
    cursor.place = 0.5;
    lines = readingAt(settings, scene.frame(), cursor);
    CHECK_EQUAL(lines[3].text, "asin x = 30\xc2\xb0");
}

TEST(reading, exact_values_at_marks) {
    Settings settings = settingsFor({Function::Sin, Function::Tan});
    const Scene scene(settings, 1280, 720, 1);
    Cursor cursor;
    cursor.place = pi / 2;
    cursor.mark = Cursor::OnMark{{0.5, true}, Meaning::Radians, "\xcf\x80/2"};
    const auto lines = readingAt(settings, scene.frame(), cursor);
    CHECK_EQUAL(lines[0].text, "x = \xcf\x80/2 = 1.5708");
    CHECK_EQUAL(lines[1].text, "sin x = 1");
    CHECK_EQUAL(lines[2].text, "tan x is not defined");
}

// ---------------------------------------------------------------- files

namespace {

/// Reads a P6 file.
Raster readPpm(const std::string& content) {
    std::istringstream stream(content);
    std::string magic;
    int width = 0, height = 0, largest = 0;
    stream >> magic >> width >> height >> largest;
    CHECK_EQUAL(magic, "P6");
    CHECK_EQUAL(largest, 255);
    stream.get();
    Raster raster(width, height);
    std::vector<Item> pixels;
    CHECK_EQUAL(content.size() - static_cast<std::size_t>(stream.tellg()), static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 3);
    return raster;
}

}  // namespace

TEST(files, ppm_has_the_right_size_and_pixels) {
    const TemporaryDirectory place;
    const Drawing drawing = Scene(Settings{}, 321, 700, 1).picture(0);
    std::string error;
    OutputFile file(place.path() / "a.ppm");
    CHECK(writePicture(drawing, PictureFormat::Ppm, file, error) && file.commit(error));
    const std::string content = contentOf(place.path() / "a.ppm");
    readPpm(content);
    Raster raster(321, 700);
    raster.paint(drawing);
    const std::size_t start = content.size() - 321U * 700U * 3U;
    bool same = true;
    for (std::size_t i = 0; i < 321U * 700U; ++i)
        for (std::size_t c = 0; c < 3; ++c) same = same && static_cast<std::uint8_t>(content[start + i * 3 + c]) == raster.pixels()[i * 4 + c];
    CHECK(same);
}

#ifdef TRIG_TEST_PNG
TEST(files, png_has_the_same_pixels) {
    const TemporaryDirectory place;
    for (const auto& [width, height] : {std::pair{64, 64}, {321, 700}, {1000, 90}}) {
        Settings settings = settingsFor({Function::Tan, Function::Acos});
        settings.theme = width == 64 ? Theme::Light : Theme::Dark;
        const Drawing drawing = Scene(settings, width, height, 1).picture(0);
        const auto path = place.path() / "a.png";
        std::string error;
        OutputFile file(path);
        CHECK(writePicture(drawing, PictureFormat::Png, file, error) && file.commit(error));
        png_image image{};
        image.version = PNG_IMAGE_VERSION;
        CHECK(png_image_begin_read_from_file(&image, path.string().c_str()) != 0);
        CHECK(static_cast<int>(image.width) == width && static_cast<int>(image.height) == height);
        image.format = PNG_FORMAT_RGBA;
        std::vector<std::uint8_t> pixels(PNG_IMAGE_SIZE(image));
        CHECK(png_image_finish_read(&image, nullptr, pixels.data(), 0, nullptr) != 0);
        Raster raster(width, height);
        raster.paint(drawing);
        CHECK(pixels == raster.pixels());
    }
}
#endif

TEST(files, complete_or_not_there) {
    const TemporaryDirectory place;
    const auto path = place.path() / "file";
    std::ofstream(path) << "old";
    std::string error;
    {
        OutputFile file(path);
        file.write("new");
        CHECK_EQUAL(contentOf(path), "old");
    }
    CHECK_EQUAL(contentOf(path), "old");
    CHECK_EQUAL(std::distance(std::filesystem::directory_iterator(place.path()), {}), 1);
    OutputFile file(path);
    file.write("new");
    CHECK(file.commit(error));
    CHECK_EQUAL(contentOf(path), "new");
    OutputFile missing(place.path() / "missing" / "file");
    CHECK(!missing.good() && !missing.commit(error) && !error.empty());
    OutputFile directory(place.path());
    CHECK(!directory.commit(error));
#if !defined(_WIN32)
    if (std::filesystem::exists("/dev/full")) {
        OutputFile full("/dev/full");
        full.write("x");
        CHECK(!full.commit(error));
    }
    std::filesystem::create_symlink("file", place.path() / "link");
    OutputFile link(place.path() / "link");
    link.write("through the link");
    CHECK(link.commit(error));
    CHECK(std::filesystem::is_symlink(place.path() / "link"));
    CHECK_EQUAL(contentOf(path), "through the link");
#endif
}

TEST(files, names_are_reserved) {
    const TemporaryDirectory place;
    const std::string stem = (place.path() / "picture-").string();
    std::string error;
    const auto first = OutputFile::reserveName(stem, ".png", error);
    const auto second = OutputFile::reserveName(stem, ".png", error);
    CHECK_EQUAL(first.filename().string(), "picture-1.png");
    CHECK_EQUAL(second.filename().string(), "picture-2.png");
    CHECK(OutputFile::reserveName((place.path() / "missing" / "x").string(), ".png", error).empty());
    CHECK(!error.empty());
}

TEST(files, svg_has_paths_and_texts) {
    const Drawing drawing = Scene(settingsFor({Function::Sin, Function::Acos}), 800, 600, 1).picture(0);
    const std::string svg = toSvg(drawing);
    CHECK(svg.rfind("<?xml", 0) == 0);
    CHECK(svg.find("width=\"800\" height=\"600\"") != std::string::npos);
    CHECK(svg.find("<image") == std::string::npos);
    CHECK(svg.find(">arc cosine</text>") != std::string::npos || svg.find(">acos</text>") != std::string::npos);
    CHECK(svg.find("\xcf\x80/2</text>") != std::string::npos);
    CHECK(svg.find("stroke=\"#ff5f57\"") != std::string::npos);
    CHECK(svg.find("nan") == std::string::npos && svg.find("inf") == std::string::npos);
    Drawing strange;
    strange.width = strange.height = 10;
    strange.items = {Label{1, 1, 5, "a<b & c>d", {}}};
    CHECK(toSvg(strange).find("a&lt;b &amp; c&gt;d") != std::string::npos);
}
