// The command line, the state of the window, and complete pictures.
#include <algorithm>

#include "helpers.hpp"
#include "options.hpp"
#include "trig/raster.hpp"
#include "trig/session.hpp"

using namespace trig;
using app::Options;
using app::parseOptions;

namespace {

std::vector<std::string> split(const std::string& line) {
    std::istringstream stream(line);
    return {std::istream_iterator<std::string>(stream), {}};
}

Options good(const std::string& line) {
    std::string error;
    const auto options = parseOptions(split(line), error);
    CHECK_EQUAL(error, "");
    CHECK(options.has_value());
    return options.value_or(Options{});
}

/// The message must have one line and contain all of these texts.
void refusedWords(const std::vector<std::string>& arguments, const std::vector<std::string>& texts) {
    std::string error;
    CHECK(!parseOptions(arguments, error));
    CHECK(!error.empty() && error.find('\n') == std::string::npos);
    for (const std::string& text : texts)
        if (error.find(text) == std::string::npos) CHECK_EQUAL(error, "a message with " + text);
}

void refused(const std::string& line, const std::vector<std::string>& texts) { refusedWords(split(line), texts); }

}  // namespace

TEST(options, defaults) {
    const Options options = good("");
    CHECK(options.task == Options::Task::Window);
    CHECK(options.settings.functions == setOf({Function::Sin}));
    CHECK(options.settings.unit == Unit::Radians && options.settings.theme == Theme::Dark && options.settings.animation == Animation::None);
    CHECK(near(options.settings.view.width, 4 * pi, 1e-12));
    CHECK(!options.width && !options.settings.view.height);
}

TEST(options, values) {
    Options options = good("--functions tan,asin --x=-pi:pi --y -2:4 --unit radians --size 800x600 --theme light --animation circle --time 2.5");
    CHECK(options.settings.functions == setOf({Function::Tan, Function::Asin}));
    CHECK(near(options.settings.view.width, 2 * pi, 1e-12) && near(options.settings.view.x, 0, 1e-12));
    CHECK(near(*options.settings.view.height, 6, 1e-12) && near(options.settings.view.y, 1, 1e-12));
    CHECK(*options.width == 800 && *options.height == 600);
    CHECK(options.settings.theme == Theme::Light && options.settings.animation == Animation::Circle);
    CHECK_EQUAL(options.time, 2.5);
    CHECK(!options.settings.decimalX && options.settings.decimalY);

    options = good("--functions all --unit degrees --x -360:360 --y -2:2");
    CHECK(near(options.settings.view.width, 4 * pi, 1e-12));
    CHECK(near(*options.settings.view.height, 4, 1e-12));  // y is a number for sin
    options = good("--functions acos --unit degrees --x -1.5:1.5 --y 0:180");
    CHECK(near(options.settings.view.width, 3, 1e-12));  // and x is one for acos
    CHECK(near(*options.settings.view.height, pi, 1e-12));
    CHECK(good("--functions none").settings.functions.empty());
    CHECK(good("--functions sin,sin").columns.size() == 1);
    CHECK(good("--x 0:1 --x 0:2").settings.view.width == 2);
    CHECK(good("--").task == Options::Task::Window);
    CHECK(good("--x 0:1e6").settings.view.width == 1e6);
    CHECK(good("--x 0:1e-6").settings.view.width == 1e-6);
    CHECK(*good("--size 64x64").width == 64);
    CHECK(*good("--size 16384x16384").height == 16384);
    CHECK_EQUAL(good("--time 0").time, 0.0);
}

TEST(options, pictures_and_tables) {
    Options options = good("--render a.b/c.SVG");
    CHECK(options.task == Options::Task::Render && options.pictureFormat == PictureFormat::Svg);
    CHECK_EQUAL(options.file, "a.b/c.SVG");
    CHECK(good("--render=x --format ppm").pictureFormat == PictureFormat::Ppm);
    CHECK(good("--render - --format png").file == "-");
    CHECK(good("--render x.svg --format png").pictureFormat == PictureFormat::Png);
    options = good("--table --functions acos,sin --x 0:2 --step 0.5 --format csv");
    CHECK(options.columns == (std::vector<Function>{Function::Acos, Function::Sin}));
    CHECK(options.tableFormat == TableFormat::Csv);
    CHECK_EQUAL(options.steps->count(), 5);
    CHECK_EQUAL(good("--table --step pi/2").steps->count(), 9);
    CHECK_EQUAL(good("--table --step 0.5").steps->count(), 25);
    CHECK_EQUAL(good("--table --unit degrees --step 90").steps->count(), 9);
    CHECK_EQUAL(good("--table").steps->count(), 161);  // a tenth of pi/4
    CHECK_EQUAL(good("--table --x -4:4").steps->count(), 161);
    CHECK_EQUAL(good("--table --functions asin --unit degrees --x 0:1 --step 0.5").steps->count(), 3);
    CHECK(good("--help --nonsense").task == Options::Task::Help);
    CHECK(good("--version").task == Options::Task::Version);
}

TEST(options, refusals) {
    refused("--functions sin,sinus", {"--functions", "'sin,sinus'", "asin"});
    refused("--functions sin,", {"--functions"});
    refused("--functions ,", {"--functions"});
    refused("--functions all,sin", {"--functions"});
    refused("--functions SIN", {"--functions"});
    refused("--x 1", {"--x", "'1'", "MIN:MAX"});
    refused("--x 1:2:3", {"--x"});
    refused("--x :", {"--x"});
    refused("--x 2:1", {"--x", "'2:1'", "smaller"});
    refused("--x 1:1", {"--x", "smaller"});
    refused("--x 0:nan", {"--x"});
    refused("--x 0:inf", {"--x"});
    refused("--x 0:1e999", {"--x"});
    refused("--x -1e308:1e308", {"--x"});
    refused("--x 0:1/0", {"--x"});
    refused("--x 0:1000001", {"--x", "1e-06 and 1e+06"});
    refused("--x 0:9e-7", {"--x", "1e-06 and 1e+06"});
    refused("--x 2000000:2000001", {"--x", "middle"});
    refused("--y 5:4", {"--y", "smaller"});
    refused("--y 0:1e7", {"--y"});
    refused("--unit degrees --x 0:pi", {"--x", "'0:pi'", "pi cannot be used"});
    refused("--unit grad", {"--unit", "'grad'", "radians or degrees"});
    for (const char* size : {"63x64", "64x63", "16385x100", "100x16385", "100", "x", "100x", "x100", "1e3x100", "-100x100", "100x100x100", "99999999999x100"})
        refusedWords({"--size", size}, {"--size", size, "64x64 to 16384x16384"});
    refused("--theme blue", {"--theme", "dark or light"});
    refused("--animation fast", {"--animation", "none, trace or circle"});
    for (const char* time : {"-1", "x", "nan", "1e10"}) refusedWords({"--time", time}, {"--time", time});
    refused("--render a.gif", {"--render", "a.gif", ".png"});
    refused("--render a", {"--render"});
    refused("--render png", {"--render"});
    refused("--render dir.png/file", {"--render"});
    refused("--render -", {"--render", "--format"});
    refused("--render a.png --format csv", {"--format", "png, svg or ppm"});
    refused("--render a.png --table", {"--render", "--table"});
    refused("--table --format png", {"--format", "text or csv"});
    refused("--format png", {"--format", "--render"});
    refused("--step 1", {"--step", "--table"});
    for (const char* step : {"0", "-1", "x", "1e-9"}) refusedWords({"--table", "--step", step}, {"--step", step});
    refused("--table --unit degrees --step pi", {"--step", "decimal"});
    refused("--table --x 0:1e9 --step 1", {"--step", "10000000 rows"});
    refused("picture.png", {"picture.png", "--render"});
    refused("--render a.png b.png", {"b.png"});
    refused("-- a", {"'a'"});
    refused("-", {"'-'"});
    refused("--table=1", {"--table", "no value"});
    refused("--nonsense", {"--nonsense", "--help"});
    refused("-x", {"-x"});
    for (const char* option : {"--render", "--functions", "--x", "--y", "--unit", "--size", "--theme", "--animation", "--time", "--step", "--format"}) {
        refusedWords(std::vector<std::string>{option}, {option, "needs a value"});
        refusedWords({option, "--table"}, {option, "needs a value"});
        refusedWords({option, ""}, {option, "empty"});
        refusedWords({std::string(option) + "="}, {option, "empty"});
        refusedWords({option, std::string(100000, '7')}, {option});
        refusedWords({option, "\x1b[31m\n"}, {option});
    }
}

TEST(options, random_words_never_crash) {
    Dice dice(6);
    const char* words[] = {"--x", "--y", "--table", "--render", "a.png", "0:1", "pi:2pi", "--step", "0.1", "-", "--", "--unit", "degrees", "--functions", "all",
                           "none", "--size", "100x100", "--format", "csv", "png", "=", "--x=1:2", "--time=3", ""};
    for (int i = 0; i < 20000; ++i) {
        std::vector<std::string> arguments;
        for (int n = dice.below(7); n > 0; --n) arguments.emplace_back(words[dice.below(static_cast<int>(std::size(words)))]);
        std::string error;
        const auto options = parseOptions(arguments, error);
        CHECK(options.has_value() == error.empty());
    }
}

// ---------------------------------------------------------------- the state of the window

namespace {

using Special = KeyPress::Special;

struct Player {
    Session session;
    double now = 0;

    explicit Player(const Settings& settings = {}, int width = 1000, int height = 700) : session(settings, 0, 0) { session.resize(width, height, 1); }

    void key(char c, bool repeated = false) { session.key({Special::None, static_cast<char32_t>(c), false, repeated}, now); }
    void key(Special special, bool shift = false, bool repeated = false) { session.key({special, 0, shift, repeated}, now); }
    Layout layout() const { return layOut(1000, 700, 1, session.settings().animation == Animation::Circle); }
    Frame frame() const { return layView(session.settings().view, layout().plot); }
    std::string reading() const {
        const auto cursor = session.extras().cursor;
        return cursor ? readingAt(session.settings(), frame(), *cursor)[0].text : "";
    }
};

}  // namespace

TEST(session, functions_in_every_combination) {
    Player p;
    p.key('s');
    CHECK(p.session.settings().functions.empty());
    for (int wanted = 0; wanted < 64; ++wanted) {
        for (Function f : allFunctions) {
            const bool on = (wanted >> index(f)) & 1;
            if (p.session.settings().functions.has(f) != on) p.key(keyOf(f));
        }
        for (Function f : allFunctions) CHECK_EQUAL(p.session.settings().functions.has(f), ((wanted >> index(f)) & 1) != 0);
    }
    p.key('n');
    CHECK(p.session.settings().functions.empty());
    p.key('I');  // capital letters do the same
    CHECK(p.session.settings().functions == setOf({Function::Asin}));
    p.key(Special::Delete);
    CHECK(p.session.settings().functions.empty());
    // A key that is held switches once.
    p.key('o');
    for (int i = 0; i < 9; ++i) p.key('o', true);
    CHECK(p.session.settings().functions == setOf({Function::Acos}));
}

TEST(session, legend_with_the_mouse) {
    Player p;
    for (const Layout::Entry& entry : p.layout().entries) {
        const bool before = p.session.settings().functions.has(entry.function);
        p.session.press(entry.area.x + 5, entry.area.y + 5, p.now);
        p.session.release();
        CHECK_EQUAL(p.session.settings().functions.has(entry.function), !before);
        // Twice in a short time is two clicks and not a double click.
        p.session.press(entry.area.x + 5, entry.area.y + 5, p.now + 0.1);
        p.session.release();
        CHECK_EQUAL(p.session.settings().functions.has(entry.function), before);
    }
}

TEST(session, switches) {
    Player p;
    p.key('u');
    CHECK(p.session.settings().unit == Unit::Degrees);
    p.key('u');
    CHECK(p.session.settings().unit == Unit::Radians);
    p.key('g');
    CHECK(!p.session.settings().grid);
    p.key('h');
    CHECK(p.session.extras().help);
    p.key(Special::F1);
    CHECK(!p.session.extras().help);
    CHECK(!p.session.takePictureWish());
    p.key(Special::F12);
    CHECK(p.session.takePictureWish());
    CHECK(!p.session.takePictureWish());
    CHECK(!p.session.finished());
    p.key('q');
    CHECK(p.session.finished());
    Player other;
    other.key(Special::Escape);
    CHECK(other.session.finished());
}

TEST(session, pause) {
    Settings settings;
    settings.animation = Animation::Trace;
    Player p(settings);
    CHECK(p.session.animated());
    p.now = 1.5;
    p.key('p');
    CHECK(!p.session.animated());
    CHECK(p.session.settings().functions == setOf({Function::Sin}));  // pausing does not switch anything off
    CHECK(near(p.session.time(1e6), 1.5, 1e-9));
    p.now = 1e6;
    p.key(' ');
    CHECK(p.session.animated());
    CHECK(near(p.session.time(1e6 + 0.25), 1.75, 1e-9));
    // The next animation starts at its beginning, and the last one leads back to a still picture.
    p.key('m');
    CHECK(p.session.settings().animation == Animation::Circle);
    CHECK(near(p.session.time(1e6), 0, 1e-9));
    p.key('m');
    CHECK(p.session.settings().animation == Animation::None && !p.session.animated());
    p.key('p');
    CHECK(!p.session.animated());
    p.key('m');
    CHECK(p.session.settings().animation == Animation::Trace && p.session.animated());
}

TEST(session, time_does_not_depend_on_the_number_of_pictures) {
    for (int pictures : {30, 144, 1000}) {
        AnimationClock clock;
        clock.start(10);
        double last = 0;
        for (int i = 1; i <= 3 * pictures; ++i) last = clock.at(10 + static_cast<double>(i) / pictures);
        CHECK(near(last, 3, 1e-9));
    }
    AnimationClock clock;
    clock.start(5);
    clock.start(6);  // already running
    CHECK_EQUAL(clock.at(7), 2.0);
    CHECK_EQUAL(clock.at(4), 0.0);  // a clock that goes back does no harm
    clock.stop(7);
    clock.stop(9);
    CHECK_EQUAL(clock.at(100), 2.0);
}

TEST(session, marks_and_pixels_with_the_keyboard) {
    Player p;
    CHECK_EQUAL(p.reading(), "");
    p.key(Special::Tab);
    CHECK_EQUAL(p.reading(), "x = 0");
    p.key(Special::Tab);
    CHECK_EQUAL(p.reading(), "x = \xcf\x80/12 = 0.261799");
    p.key(Special::Tab, false, true);
    CHECK_EQUAL(p.reading(), "x = \xcf\x80/6 = 0.523599");
    for (int i = 0; i < 3; ++i) p.key(Special::Tab, true);
    CHECK_EQUAL(p.reading(), "x = \xe2\x88\x92\xcf\x80/12 = \xe2\x88\x92" "0.261799");
    // After the last mark comes the first one.
    for (int i = 0; i < 25; ++i) p.key(Special::Tab);
    CHECK_EQUAL(p.reading(), "x = 2\xcf\x80 = 6.28319");
    p.key(Special::Tab);
    CHECK_EQUAL(p.reading(), "x = \xe2\x88\x92" "2\xcf\x80 = \xe2\x88\x92" "6.28319");
    p.key(Special::Tab, true);
    CHECK_EQUAL(p.reading(), "x = 2\xcf\x80 = 6.28319");

    // One pixel at a time.
    for (int i = 0; i < 3; ++i) p.key(',');
    const double first = p.session.extras().cursor->place;
    p.key(',');
    CHECK(near(first - p.session.extras().cursor->place, 1 / p.frame().scaleX, 1e-9));
    p.key('.');
    p.key('.');
    CHECK(near(p.session.extras().cursor->place - first, 1 / p.frame().scaleX, 1e-9));
    for (int i = 0; i < 1500; ++i) p.key('.', true);
    CHECK(p.session.extras().cursor.has_value());
    for (int i = 0; i < 1500; ++i) p.key(',', true);
    CHECK(near(p.frame().pixelX(p.session.extras().cursor->place), 0.5, 1e-6));
}

TEST(session, exact_value_survives_the_other_unit) {
    Player p(settingsFor({Function::Tan}));
    p.key(Special::Tab);
    for (int i = 0; i < 6; ++i) p.key(Special::Tab);
    CHECK_EQUAL(p.reading(), "x = \xcf\x80/2 = 1.5708");
    p.key('u');
    CHECK_EQUAL(p.reading(), "x = 90\xc2\xb0");
    CHECK_EQUAL(readingAt(p.session.settings(), p.frame(), *p.session.extras().cursor)[1].text, "tan x is not defined");
    p.key('u');
    CHECK_EQUAL(p.reading(), "x = \xcf\x80/2 = 1.5708");
    CHECK_EQUAL(readingAt(p.session.settings(), p.frame(), *p.session.extras().cursor)[1].text, "tan x is not defined");
}

TEST(session, mouse) {
    Player p;
    const View start = p.session.settings().view;
    const double x = p.frame().pixelX(1), y = p.frame().pixelY(0.5);
    p.session.movePointer(x, y, 0);
    CHECK_EQUAL(p.reading(), "x = 1.00, y = 0.50");
    // Zoom at the pointer, in both directions or in one.
    p.session.wheel(3, false, false);
    CHECK(near(p.frame().pixelX(1), x, 1e-6) && near(p.frame().pixelY(0.5), y, 1e-6));
    CHECK(near(p.session.settings().view.width, start.width / 1.728, 1e-9));
    CHECK(near(p.frame().scaleX, p.frame().scaleY, 1e-9));
    p.session.wheel(1, true, false);
    CHECK(near(p.frame().scaleX / p.frame().scaleY, 1.2, 1e-9));
    p.session.wheel(1, false, true);
    CHECK(near(p.frame().scaleX / p.frame().scaleY, 1, 1e-9));
    // The plane follows the mouse while the button is down.
    p.session.press(x, y, 1);
    p.session.movePointer(x + 100, y - 50, 1.1);
    CHECK(near(p.frame().pixelX(1), x + 100, 1e-6) && near(p.frame().pixelY(0.5), y - 50, 1e-6));
    CHECK(!p.session.extras().cursor);
    p.session.release();
    p.session.movePointer(x, y, 1.2);
    CHECK(near(p.frame().pixelX(1), x + 100, 1e-6));
    // Two clicks at one place in a short time.
    p.session.press(x, y, 5);
    p.session.release();
    p.session.press(x, y, 5.2);
    p.session.release();
    CHECK(p.session.settings().view.width == start.width && p.session.settings().view.x == start.x && p.session.settings().view.stretch == start.stretch);
    // Two slow clicks do nothing, nor do clicks at different places.
    p.session.wheel(1, false, false);
    const double width = p.session.settings().view.width;
    for (double at : {10.0, 11.0}) {
        p.session.press(x, y, at);
        p.session.release();
    }
    p.session.press(x + 50, y, 11.1);
    p.session.release();
    CHECK_EQUAL(p.session.settings().view.width, width);
    p.session.leave();
    CHECK(!p.session.extras().cursor);
}

TEST(session, moving_and_zooming_with_keys) {
    Settings settings;
    settings.view.x = 2;
    settings.view.width = 5;
    Player p(settings);
    p.key(Special::Right);
    CHECK(near(p.session.settings().view.x, 2.5, 1e-9));
    p.key(Special::Left, false, true);
    p.key(Special::Left);
    CHECK(near(p.session.settings().view.x, 1.5, 1e-9));
    const double y = p.session.settings().view.y;
    p.key(Special::Up);
    CHECK(p.session.settings().view.y > y);
    p.key(Special::Down);
    CHECK(near(p.session.settings().view.y, y, 1e-9));
    p.key('+');
    CHECK(near(p.session.settings().view.width, 4, 1e-9));
    p.key('-');
    p.key('-');
    CHECK(near(p.session.settings().view.width, 6.25, 1e-9));
    p.key(Special::Home);
    CHECK(p.session.settings().view.x == 2 && p.session.settings().view.width == 5);
    p.key('=');
    p.key('0');
    CHECK(p.session.settings().view.width == 5);
}

TEST(session, changes_are_noticed) {
    Player p;
    CHECK(p.session.takeChange());
    CHECK(!p.session.takeChange());
    p.session.movePointer(500, 300, 0);
    const long long version = p.session.version();
    CHECK(p.session.takeChange());
    p.session.movePointer(500, 300, 0);  // not moved
    CHECK(!p.session.takeChange());
    p.session.movePointer(510, 300, 0);
    CHECK_EQUAL(p.session.version(), version);  // the curves stay as they are
    p.key('c');
    CHECK(p.session.version() != version);
    CHECK(p.session.takeChange());
    p.session.resize(1000, 700, 1);  // the same size
    CHECK(!p.session.takeChange());
    p.session.resize(900, 700, 1);
    CHECK(p.session.takeChange());
}

TEST(session, random_events) {
    Dice dice(7);
    Player p;
    const char keys[] = "sctioanupmgh0+-=,. xyz";
    for (int i = 0; i < 20000; ++i) {
        p.now += dice.between(0, 0.3);
        switch (dice.below(7)) {
            case 0: p.key(keys[dice.below(static_cast<int>(sizeof keys) - 1)], dice.below(3) == 0); break;
            case 1: p.key(static_cast<Special>(1 + dice.below(7)), dice.below(2) == 0, dice.below(3) == 0); break;
            case 2: p.session.movePointer(dice.between(-50, 1100), dice.between(-50, 800), p.now); break;
            case 3: p.session.press(dice.between(-50, 1100), dice.between(-50, 800), p.now); break;
            case 4: p.session.release(); break;
            case 5: p.session.wheel(dice.between(-8, 8), dice.below(2) == 0, dice.below(2) == 0); break;
            default: p.session.resize(dice.below(2000), dice.below(1500), dice.below(2) ? 1 : 2); break;
        }
        const View& view = p.session.settings().view;
        CHECK(view.width >= smallestWidth * 0.999 && view.width <= largestWidth * 1.001);
        CHECK(std::isfinite(view.x) && std::isfinite(view.y) && view.stretch > 0);
        if (i % 40 == 0) {
            const Scene scene(p.session.settings(), 1 + dice.below(400), 1 + dice.below(300), 1);
            Raster raster(400, 300);
            raster.paint(scene.picture(p.session.time(p.now)));
            raster.paint(scene.extras(p.session.extras()));
        }
    }
    CHECK(!p.session.finished());
}

// ---------------------------------------------------------------- pictures

TEST(render, the_curve_has_its_colour_at_its_exact_place) {
    for (Theme theme : {Theme::Dark, Theme::Light}) {
        for (Unit unit : {Unit::Radians, Unit::Degrees}) {
            for (Function f : allFunctions) {
                Settings settings = settingsFor({f});
                settings.theme = theme;
                settings.unit = unit;
                const Scene scene(settings, 800, 600, 1);
                Raster raster(800, 600);
                // Without the numbers of the axes, which are written over the curves.
                Drawing drawing = scene.picture(0);
                const auto isText = [](const Item& item) { return std::holds_alternative<Label>(item); };
                drawing.items.erase(std::remove_if(drawing.items.begin(), drawing.items.end(), isText), drawing.items.end());
                raster.paint(drawing);
                const Frame& frame = scene.frame();
                int seen = 0;
                for (int i = 0; i < 4000; ++i) {
                    const double px = i * 0.2 + 0.1;
                    const auto y = evaluate(f, {frame.planeX(px), false}, Unit::Radians);
                    if (!y) continue;
                    const double py = frame.pixelY(*y);
                    if (py < frame.plot.y + 1 || py > frame.plot.bottom() - 1) continue;
                    CHECK(difference(raster.at(static_cast<int>(px), static_cast<int>(py)), paletteOf(theme).curves[index(f)]) <= 3);
                    ++seen;
                }
                CHECK(seen >= 50);
            }
        }
    }
}

TEST(render, nothing_connects_the_branches_of_the_tangent) {
    Settings settings = settingsFor({Function::Tan});
    settings.grid = false;
    settings.view.y = 0.7;
    const Scene scene(settings, 1000, 700, 1);
    Raster raster(1000, 700);
    raster.paint(scene.picture(0));
    for (double pole : {-1.5 * pi, -0.5 * pi, 0.5 * pi, 1.5 * pi}) {
        const int x = static_cast<int>(scene.frame().pixelX(pole));
        for (int y = 330; y < 370; ++y) CHECK_EQUAL(difference(raster.at(x, y), paletteOf(Theme::Dark).background), 0);
    }
}

TEST(render, all_combinations) {
    for (int functions = 0; functions < 64; ++functions) {
        for (int kind = 0; kind < 4; ++kind) {
            for (const auto& [width, height] : {std::pair{64, 64}, {300, 200}, {1000, 64}}) {
                Settings settings;
                for (Function f : allFunctions) settings.functions.set(f, (functions >> index(f)) & 1);
                settings.theme = kind & 1 ? Theme::Light : Theme::Dark;
                settings.unit = kind & 2 ? Unit::Degrees : Unit::Radians;
                settings.animation = static_cast<Animation>((functions + kind) % 3);
                const Drawing drawing = Scene(settings, width, height, 1).picture(functions * 0.1);
                CHECK(drawing.width == width && drawing.height == height);
                Raster raster(width, height);
                raster.paint(drawing);
                // Every visible function leaves its colour somewhere in the picture.
                if (width == 300 && settings.animation == Animation::None)
                    for (Function f : allFunctions) {
                        if (!settings.functions.has(f)) continue;
                        bool found = false;
                        const int top = static_cast<int>(Scene(settings, width, height, 1).layout().plot.y);
                        for (int y = top; y < height && !found; ++y)
                            for (int x = 0; x < width && !found; ++x) found = difference(raster.at(x, y), paletteOf(settings.theme).curves[index(f)]) < 8;
                        CHECK(found);
                    }
            }
        }
    }
}

TEST(render, a_dense_curve_is_a_filled_band) {
    Settings settings = settingsFor({Function::Sin});
    settings.view.width = 2000;
    settings.view.height = 4;
    const Scene scene(settings, 700, 500, 1);
    Raster raster(700, 500);
    raster.paint(scene.picture(0));
    const Rect plot = scene.layout().plot;
    const int middle = static_cast<int>(plot.y + plot.height / 2);
    for (int x = 0; x < 700; ++x)
        for (int y : {middle - 60, middle - 7, middle + 30, middle + 90}) CHECK(difference(raster.at(x, y), paletteOf(Theme::Dark).curves[0]) <= 40);
}
