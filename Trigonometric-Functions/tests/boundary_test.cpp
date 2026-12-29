// Limits: far from the origin, very close views, beside zeros and poles, and unusual files.
#include <algorithm>
#include <set>
#include <sstream>

#include "helpers.hpp"
#include "options.hpp"
#include "trig/files.hpp"
#include "trig/session.hpp"
#include "trig/table.hpp"

namespace fs = std::filesystem;
using namespace trig;

namespace {

std::vector<std::string> linesOf(const std::string& text) {
    std::istringstream stream(text);
    std::vector<std::string> lines;
    for (std::string line; std::getline(stream, line);) lines.push_back(line);
    return lines;
}

/// The rows of a table without the heading, as the program would write them.
std::vector<std::string> rowsOf(const std::vector<std::string>& arguments) {
    std::string error;
    std::vector<std::string> all = {"--table"};
    all.insert(all.end(), arguments.begin(), arguments.end());
    const auto options = app::parseOptions(all, error);
    CHECK(options.has_value());
    if (!options) return {};
    const TemporaryDirectory directory;
    {
        OutputFile file(directory.path() / "table");
        writeTable(options->columns, options->settings.unit, *options->steps, options->tableFormat, file);
        CHECK(file.commit(error));
    }
    auto lines = linesOf(contentOf(directory.path() / "table"));
    if (!lines.empty()) lines.erase(lines.begin());
    return lines;
}

bool isUtf8(const std::string& text) {
    for (std::size_t i = 0; i < text.size();) {
        const auto first = static_cast<unsigned char>(text[i]);
        const std::size_t length = first < 0x80 ? 1 : first >> 5 == 6 ? 2 : first >> 4 == 14 ? 3 : first >> 3 == 30 ? 4 : 0;
        if (!length || i + length > text.size()) return false;
        for (std::size_t k = 1; k < length; ++k)
            if ((static_cast<unsigned char>(text[i + k]) & 0xc0) != 0x80) return false;
        i += length;
    }
    return true;
}

}  // namespace

TEST(options, the_smallest_width_is_accepted_everywhere) {
    for (const char* limits : {"0:0.000001", "999999:999999.000001", "999999.999999:1000000", "-777777.000001:-777777"}) {
        std::string error;
        CHECK(app::parseOptions({"--x", limits}, error).has_value());
    }
}

TEST(options, a_shortened_value_keeps_whole_characters) {
    for (int before = 0; before < 4; ++before) {
        std::string value(static_cast<std::size_t>(before), 'a');
        for (int i = 0; i < 40; ++i) value += "\xc3\xa9";
        std::string error;
        CHECK(!app::parseOptions({"--functions", value}, error));
        CHECK(isUtf8(error));
    }
}

TEST(functions, all_digits_beside_a_zero) {
    const auto close = [](std::optional<double> value, double expected) {
        return value && std::abs(*value - expected) <= 1e-13 * std::abs(expected);
    };
    const double degrees = 180.0000001, rest = (degrees - 180) * (pi / 180);
    CHECK(close(evaluate(Function::Sin, {degrees}, Unit::Degrees), -std::sin(rest)));
    CHECK(close(evaluate(Function::Tan, {degrees}, Unit::Degrees), std::tan(rest)));
    CHECK(close(evaluate(Function::Cos, {degrees - 90}, Unit::Degrees), -std::sin(rest)));
    const double turns = 1.0000000001;
    CHECK(close(evaluate(Function::Sin, {turns, true}, Unit::Radians), -std::sin((turns - 1) * pi)));
}

TEST(table, rows_far_from_zero) {
    const auto rows = rowsOf({"--x", "1000000:1000000.00001", "--step", "0.000001", "--format", "csv"});
    CHECK_EQUAL(rows.size(), 11U);
    std::set<std::string> first;
    for (const auto& row : rows) first.insert(row.substr(0, row.find(',')));
    CHECK_EQUAL(first.size(), rows.size());
}

TEST(table, the_last_row_is_not_past_the_end) {
    CHECK_EQUAL(rowsOf({"--x", "0:0.9999999999999", "--step", "0.1"}).size(), 10U);
    CHECK_EQUAL(rowsOf({"--x", "0:1", "--step", "0.1"}).size(), 11U);
}

TEST(table, a_very_small_range_has_rows) {
    CHECK(rowsOf({"--x", "0:1e-12"}).size() >= 100);
}

TEST(table, wide_fields_stay_apart) {
    for (const auto& row : rowsOf({"--functions", "sin,cos", "--x", "-1000000.0000015:-1000000.0000005", "--step", "0.0000005"})) {
        std::istringstream stream(row);
        int fields = 0;
        for (std::string field; stream >> field;) ++fields;
        CHECK_EQUAL(fields, 3);
    }
}

TEST(view, enough_numbers_for_the_pixels_far_from_the_origin) {
    const Rect plot{0, 0, 1000, 700};
    View view;
    view.y = 1e6;
    for (int i = 0; i < 100; ++i) view = zoomed(view, plot, {500, 350}, 0.5, 0.5);
    const Frame frame = layView(view, plot);
    // Neighbouring pixels have different places in the plane.
    for (int y = 0; y < 700; ++y) CHECK(frame.planeY(y) != frame.planeY(y + 1));
}

TEST(marks, a_short_axis_shows_two_numbers) {
    const auto room = [](const std::string& text) { return 8.0 * static_cast<double>(text.size()); };
    // The marks at 0 and 1 are a little closer than wanted, and the only alternative shows 0 alone.
    const Spacing spacing = chooseSpacing(Meaning::Number, -0.05, 1.85, 100 / 1.9, 60, room, 7);
    int large = 0;
    for (const Mark& mark : marksBetween(spacing, Meaning::Number, -0.05, 1.85)) large += mark.large;
    CHECK_EQUAL(large, 2);
}

TEST(curves, tangent_beside_its_pole_far_from_the_origin) {
    const long double longPi = 3.14159265358979323846264338327950288L;
    for (double k : {0.0, 1000.0, 318308.0, -318309.0}) {
        // Beside the pole, where the curve is nearly vertical and neighbouring x are far apart in pixels.
        const double middle = 1e6;
        View view;
        view.x = static_cast<double>((k + 0.5L) * longPi - 1 / static_cast<long double>(middle));
        view.y = middle;
        view.width = smallestWidth * 2;
        view.height = 1;
        const Frame frame = layView(view, {0, 0, 8000, 700});
        const double pole = static_cast<double>(((k + 0.5L) * longPi - frame.left) * frame.scaleX);
        int points = 0;
        for (const Line& line : curveLines(Function::Tan, frame))
            for (const Point& p : line) {
                const double value = frame.planeY(p.y);
                if (value < 1) continue;
                const double slope = value * value * frame.scaleY / frame.scaleX;
                CHECK(std::abs(p.x - (pole - std::atan(1 / value) * frame.scaleX)) * slope / std::hypot(1, slope) < 0.2);
                ++points;
            }
        CHECK(points > 1);
    }
}

TEST(layout, curves_are_drawn_below_the_numbers) {
    const Drawing drawing = Scene(settingsFor({Function::Sin}), 800, 600, 1).picture(0);
    std::size_t number = 0, curve = 0;
    for (std::size_t i = 0; i < drawing.items.size(); ++i) {
        if (const auto* label = std::get_if<Label>(&drawing.items[i]))
            if (label->text == "1") number = i;
        if (const auto* stroke = std::get_if<Stroke>(&drawing.items[i]))
            for (const Line& line : stroke->lines)
                if (line.size() > 20) curve = i;
    }
    CHECK(curve > 0 && number > curve);
}

TEST(animation, the_circle_stays_near_the_picture) {
    Settings settings = settingsFor({Function::Tan});
    settings.animation = Animation::Circle;
    const Scene scene(settings, 800, 600, 1);
    const Frame& frame = scene.frame();
    for (double angle : {-1.5 * pi, -0.5 * pi, 0.5 * pi, 1.5 * pi}) {
        const double time = (angle - frame.left) / (frame.right() - frame.left) * periodOf(Animation::Circle);
        for (const Item& item : scene.picture(time).items)
            if (const auto* stroke = std::get_if<Stroke>(&item))
                for (const Line& line : stroke->lines)
                    for (const Point& p : line) CHECK(std::abs(p.x) < 20000 && std::abs(p.y) < 20000);
    }
}

TEST(session, dragging_goes_on_outside_the_window) {
    Session session(settingsFor({Function::Sin}), 0, 0);
    session.resize(800, 600, 1);
    const double before = session.settings().view.x;
    session.press(400, 300, 1);
    session.movePointer(500, 300, 1.1);
    const double once = session.settings().view.x;
    session.leave();
    session.movePointer(600, 300, 1.2);
    CHECK(near(session.settings().view.x - before, 2 * (once - before), 1e-9));
    CHECK(once < before);
}

#if !defined(_WIN32)
TEST(files, a_link_to_a_file_that_is_not_there_stays_a_link) {
    const TemporaryDirectory directory;
    fs::create_symlink("target", directory.path() / "link");
    std::string error;
    OutputFile file(directory.path() / "link");
    file.write("new");
    CHECK(file.commit(error));
    CHECK(fs::is_symlink(directory.path() / "link"));
    CHECK_EQUAL(contentOf(directory.path() / "target"), std::string("new"));
}

TEST(files, permissions_are_kept) {
    const TemporaryDirectory directory;
    const fs::path path = directory.path() / "private";
    std::ofstream(path) << "old";
    const auto mine = fs::perms::owner_read | fs::perms::owner_write;
    fs::permissions(path, mine);
    std::string error;
    OutputFile file(path);
    file.write("new");
    CHECK(file.commit(error));
    CHECK(fs::status(path).permissions() == mine);
}

TEST(files, the_longest_name) {
    const TemporaryDirectory directory;
    const fs::path path = directory.path() / std::string(255, 'n');
    std::string error;
    OutputFile file(path);
    file.write("new");
    CHECK(file.commit(error));
    CHECK_EQUAL(contentOf(path), std::string("new"));
}

TEST(files, links_in_a_circle_are_refused) {
    const TemporaryDirectory directory;
    fs::create_symlink("b", directory.path() / "a");
    fs::create_symlink("a", directory.path() / "b");
    std::string error;
    OutputFile file(directory.path() / "a");
    file.write("new");
    CHECK(!file.commit(error));
    CHECK(fs::is_symlink(directory.path() / "a"));
}
#endif
