// Tests with a real window. They need a display, which can be a virtual one, and draw with whatever OpenGL there is.
// usage: window_test screenshots|game|shapes_of_window
#include <chrono>
#include <cstdio>
#include <fstream>

#if defined(__linux__)
#include <dlfcn.h>
#endif

#include "helpers.hpp"
#include "window.hpp"

using chess::Color;
using chess::Kind;
using chess::noSquare;
using chess::Square;
using play::Dialog;
using window::Window;
using window::WindowOptions;

namespace {

Square squareOf(const std::string& name) { return chess::makeSquare(name[0] - 'a', name[1] - '1'); }

/// Says why and ends, so that ctest shows the test as skipped.
void skipWithoutOpenGl(const std::string& problem) {
    if (problem.find("there is no display") == std::string::npos && problem.find("OpenGL 3.3 is not available") == std::string::npos) return;
    std::printf("SKIPPED: %s\n", problem.c_str());
    std::exit(77);
}

// ---------------------------------------------------------------- pictures in files

struct Pixels {
    int width = 0;
    int height = 0;
    std::vector<unsigned char> data;

    /// How bright a pixel looks, from 0 to 1.
    double light(int x, int y) const {
        const auto value = [&](int channel) {
            const double c = data[static_cast<std::size_t>((y * width + x) * 3 + channel)] / 255.0;
            return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4);
        };
        return 0.2126 * value(0) + 0.7152 * value(1) + 0.0722 * value(2);
    }
};

Pixels screenshot(const std::string& fen, int width, int height, window::Quality quality, play::Side side = play::Side::White) {
    const TemporaryDirectory place;
    const std::string file = (place.path() / "picture.ppm").string();
    WindowOptions options;
    options.width = width;
    options.height = height;
    options.quality = quality;
    play::Setup setup;
    setup.side = side;
    setup.game = chess::Game(fromFen(fen));
    const std::string problem = saveScreenshot(options, setup, file, false);
    skipWithoutOpenGl(problem);
    CHECK_EQUAL(problem, "");
    Pixels pixels;
    std::ifstream stream(file, std::ios::binary);
    std::string magic;
    int most = 0;
    stream >> magic >> pixels.width >> pixels.height >> most;
    stream.get();
    CHECK(magic == "P6" && pixels.width == width && pixels.height == height && most == 255);
    pixels.data.resize(static_cast<std::size_t>(width * height * 3));
    stream.read(reinterpret_cast<char*>(pixels.data.data()), static_cast<std::streamsize>(pixels.data.size()));
    CHECK_EQUAL(stream.gcount(), static_cast<std::streamsize>(pixels.data.size()));
    return pixels;
}

double contrast(double a, double b) { return (std::max(a, b) + 0.05) / (std::min(a, b) + 0.05); }

}  // namespace

TEST(screenshots, pieces_and_squares_can_be_told_apart) {
    for (const auto& [fen, side] : {std::pair{chess::Position{}.fen(), play::Side::White},
                                    {std::string("4k3/1Q1n4/2r5/3BN3/2p1P3/5q2/1P1R1b2/4K3 w - - 0 1"), play::Side::White},
                                    {std::string("4k3/1Q1n4/2r5/3BN3/2p1P3/5q2/1P1R1b2/4K3 w - - 0 1"), play::Side::Black}}) {
        for (const window::Quality quality : {window::Quality::Low, window::Quality::Normal}) {
            const chess::Position position = fromFen(fen);
            const Pixels pixels = screenshot(fen, 640, 480, quality, side);
            const scene::Layout layout = scene::layoutWindow(640, 480, 1, true);
            const scene::View view({side == play::Side::Black ? scene::pi : 0, scene::standardAngle, 1}, layout.board);
            const scene::Picker picker(window::detailOf(quality));
            // Sort the pixels by geometry: what does the ray through each one meet?
            double pieceSum[2] = {}, squareSum[2] = {};
            int pieceCount[2] = {}, squareCount[2] = {}, singlePiece[64] = {};
            double singleSum[64] = {};
            for (int y = 0; y < 480; y += 2) {
                for (int x = 0; x < static_cast<int>(layout.board.right()); x += 2) {
                    const Square seen = picker.squareAt(view, x + 0.5, y + 0.5, position);
                    if (seen == noSquare) continue;
                    const Square surface = scene::Picker::surfaceAt(view, x + 0.5, y + 0.5);
                    const chess::Piece piece = position.at(seen);
                    const double light = pixels.light(x, y);
                    if (piece && (surface != seen || picker.squareAt(view, x + 0.5, y + 0.5, position, seen) != seen)) {
                        const auto i = static_cast<std::size_t>(chess::index(piece.color));
                        pieceSum[i] += light;
                        ++pieceCount[i];
                        singleSum[seen] += light;
                        ++singlePiece[seen];
                    } else if (!piece) {
                        const auto i = static_cast<std::size_t>((chess::fileOf(seen) + chess::rankOf(seen)) % 2);
                        squareSum[i] += light;
                        ++squareCount[i];
                    }
                }
            }
            const double dark = squareSum[0] / squareCount[0], light = squareSum[1] / squareCount[1];
            CHECK(contrast(light, dark) > 1.4 && light > dark);
            for (std::size_t color = 0; color < 2; ++color) {
                const double piece = pieceSum[color] / pieceCount[color];
                for (double square : {dark, light})
                    if (contrast(piece, square) < 2)
                        check::report(__FILE__, __LINE__, "contrast of colour " + std::to_string(color) + " is only " + std::to_string(contrast(piece, square)));
            }
            // Every single piece belongs clearly to its own colour.
            for (std::size_t s = 0; s < 64; ++s) {
                if (singlePiece[s] < 10) continue;
                const bool white = position.at(static_cast<Square>(s)).color == Color::White;
                const double value = singleSum[s] / singlePiece[s];
                if (white ? value < light * 1.5 : value > dark) check::report(__FILE__, __LINE__, "piece on " + std::to_string(s) + " has brightness " + std::to_string(value));
            }
        }
    }
}

TEST(screenshots, a1_is_dark_and_h1_is_light) {
    const std::string fen = "4k3/8/8/8/8/8/8/3K4 w - - 0 1";
    for (const play::Side side : {play::Side::White, play::Side::Black}) {
        const Pixels pixels = screenshot(fen, 640, 480, window::Quality::Low, side);
        const scene::View view({side == play::Side::Black ? scene::pi : 0, scene::standardAngle, 1}, scene::layoutWindow(640, 480, 1, true).board);
        const auto light = [&](const char* name) {
            const auto place = view.project(scene::centreOf(squareOf(name)));
            return pixels.light(static_cast<int>(place->first), static_cast<int>(place->second));
        };
        CHECK(light("h1") > light("a1") * 1.3);
        CHECK(light("a8") > light("h8") * 1.3);
        CHECK(light("b1") > light("b2") * 1.3);
    }
}

TEST(screenshots, sizes_and_failures) {
    const std::string fen = chess::Position{}.fen();
    for (const auto& [width, height] : {std::pair{320, 240}, {333, 999}, {1500, 301}}) {
        const Pixels pixels = screenshot(fen, width, height, window::Quality::High);
        double low = 1, high = 0;
        for (int y = 0; y < height; y += 3)
            for (int x = 0; x < width; x += 3) {
                low = std::min(low, pixels.light(x, y));
                high = std::max(high, pixels.light(x, y));
            }
        CHECK(low < 0.05 && high > 0.6);
    }
    WindowOptions options;
    options.width = 320;
    options.height = 240;
    options.quality = window::Quality::Low;
    for (const char* file : {"/dev/full", "missing/directory/a.png"}) {
        const std::string problem = saveScreenshot(options, {}, file, true);
        if (problem.find("cannot be written") == std::string::npos) check::report(__FILE__, __LINE__, std::string(file) + ": '" + problem + "'");
    }
}

TEST(screenshots, message_of_a_wrong_shader) {
    CHECK_EQUAL(glfwInit(), GLFW_TRUE);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    GLFWwindow* handle = glfwCreateWindow(64, 64, "test", nullptr, nullptr);
    CHECK(handle != nullptr);
    if (!handle) return;
    glfwMakeContextCurrent(handle);
    {
        window::Renderer renderer(window::Quality::Low);
        std::string error, details;
        CHECK(renderer.prepare(error, details));
        CHECK(error.empty() && details.empty());
        CHECK_EQUAL(renderer.build("test", "void main() { gl_Position = nothing; }", "void main() {}", error, details), 0U);
        CHECK(!error.empty() && error.find('\n') == std::string::npos);
        CHECK(details.find("nothing") != std::string::npos);
        CHECK(details.find('\0') == std::string::npos && error.find('\0') == std::string::npos);
    }
    glfwDestroyWindow(handle);
    glfwTerminate();
}

TEST(screenshots, parts_of_a_large_picture_fit_together) {
    // The renderer draws in squares of 1024 pixels. The same view in one and in several parts has to look the same.
    const std::string fen = "4k3/8/8/8/8/8/8/3QK3 w - - 0 1";
    const Pixels large = screenshot(fen, 1700, 1100, window::Quality::Low);
    double jump = 0, usual = 0;
    int count = 0;
    for (int y = 100; y < 1000; ++y) {
        jump += std::abs(large.light(1023, y) - large.light(1024, y));
        usual += std::abs(large.light(1021, y) - large.light(1022, y)) + std::abs(large.light(1025, y) - large.light(1026, y));
        ++count;
    }
    CHECK(jump <= usual + 0.002 * count);
}

// ---------------------------------------------------------------- a game in the window

namespace {

struct Stage {
    explicit Stage(const play::Setup& setup, const WindowOptions& wanted = options())
        : window(wanted, setup, play::Storage(place.path() / "config", place.path() / "state", place.path())) {
        const std::string problem = window.open(true);
        skipWithoutOpenGl(problem);
        CHECK_EQUAL(problem, "");
        wait(0.05);
    }

    static WindowOptions options() {
        WindowOptions o;
        o.width = 640;
        o.height = 480;
        o.sizeGiven = true;
        o.levelGiven = true;
        o.quality = window::Quality::Low;
        return o;
    }

    bool step() {
        glfwPostEmptyEvent();  // so that it never sleeps
        return window.step();
    }
    void wait(double seconds) {
        const double end = glfwGetTime() + seconds;
        do {
            CHECK(step());
        } while (glfwGetTime() < end);
    }
    /// Runs until something is true, but not for ever.
    bool until(const std::function<bool()>& condition, double seconds = 30) {
        const double end = glfwGetTime() + seconds;
        while (!condition()) {
            if (glfwGetTime() > end || !step()) return false;
        }
        return true;
    }
    void key(int key, int mods = 0) {
        window.key(key, GLFW_PRESS, mods);
        window.key(key, GLFW_RELEASE, mods);
        step();
    }
    void click(double x, double y) {
        window.movePointer(x, y);
        window.button(GLFW_MOUSE_BUTTON_LEFT, GLFW_PRESS, 0);
        window.button(GLFW_MOUSE_BUTTON_LEFT, GLFW_RELEASE, 0);
        step();
    }
    /// Finds a place where the square, or the piece on it, can be seen, and clicks there.
    void click(const std::string& name) {
        const Square square = squareOf(name);
        for (double up : {0.3, 0.6, 0.0, 0.9, 1.2}) {
            for (double side : {0.0, 0.1, -0.1, 0.4, -0.4}) {
                if (up > 0 && !window.session().game().position().at(square)) continue;
                const auto spot = window.project(scene::centreOf(square) + scene::Vec3{side, up, 0});
                if (!spot) continue;
                window.movePointer(spot->first, spot->second);
                if (window.squareUnderPointer() != square) continue;
                click(spot->first, spot->second);
                return;
            }
        }
        check::report(__FILE__, __LINE__, name + " cannot be seen");
    }
    void press(scene::ButtonId id) {
        for (const scene::Button& b : window.layout().buttons)
            if (b.id == id) {
                click(b.area.x + b.area.width / 2, b.area.y + b.area.height / 2);
                return;
            }
        check::report(__FILE__, __LINE__, "button is missing");
    }
    bool calm() const { return !window.camera().moving() && !window.session().animating(); }
    int plies() const { return window.session().game().plyCount(); }

    TemporaryDirectory place;
    Window window;
};

double secondsSince(std::chrono::steady_clock::time_point start) { return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count(); }

}  // namespace

TEST(game, black_against_the_computer) {
    play::Setup setup;
    setup.level = 1;
    Stage t(setup);
    CHECK(t.until([&] { return t.calm(); }));
    t.click("e7");
    CHECK(t.window.session().person() == Color::Black);
    CHECK(t.until([&] { return t.plies() == 1 && t.calm(); }));
    // The view has turned to Black's side.
    CHECK(std::cos(t.window.camera().viewpoint().turn) < -0.999);
    t.click("e7");
    CHECK_EQUAL(t.window.session().selected(), squareOf("e7"));
    t.click("e6");
    CHECK(t.until([&] { return t.plies() == 3 && t.calm(); }));
    t.press(scene::ButtonId::Undo);
    CHECK_EQUAL(t.plies(), 1);
    t.key(GLFW_KEY_U, GLFW_MOD_SHIFT);
    CHECK_EQUAL(t.plies(), 3);
    t.key(GLFW_KEY_H);
    CHECK(t.window.session().dialog() == Dialog::Help);
    t.key(GLFW_KEY_ESCAPE);
    CHECK(t.window.session().dialog() == Dialog::None);
    t.key(GLFW_KEY_L);
    CHECK_EQUAL(t.window.layout().moves.width, 0.0);
    t.key(GLFW_KEY_R);
    CHECK_EQUAL(t.plies(), 0);
    CHECK(!t.window.session().person());
    CHECK_EQUAL(t.window.glError(), 0U);
}

TEST(game, promotion_with_the_mouse) {
    play::Setup setup;
    setup.level = 1;
    setup.side = play::Side::White;
    setup.game = chess::Game(fromFen("8/P5k1/8/8/8/6p1/8/K7 w - - 0 1"));
    Stage t(setup);
    CHECK(t.until([&] { return t.calm(); }));
    t.click("a7");
    t.click("a8");
    CHECK(t.window.session().dialog() == Dialog::Promotion);
    t.key(GLFW_KEY_ESCAPE);
    CHECK_EQUAL(t.plies(), 0);
    t.click("a7");
    t.click("a8");
    t.key(GLFW_KEY_N);
    CHECK_EQUAL(t.window.session().game().plies().at(0).san, "a8=N");
    CHECK(t.until([&] { return t.plies() == 2 && t.calm(); }));
}

TEST(game, pointer_is_the_real_one_after_a_move) {
    // The pointer moves during the animation; afterwards the program must know where it is without another event.
    play::Setup setup;
    setup.level = 1;
    setup.side = play::Side::White;
    Stage t(setup);
    CHECK(t.until([&] { return t.calm(); }));
    t.click("e2");
    t.click("e4");
    const auto spot = t.window.project(scene::centreOf(squareOf("d4")));
    t.window.movePointer(spot->first, spot->second);
    CHECK(t.until([&] { return t.plies() == 2 && t.calm(); }));
    CHECK_EQUAL(t.window.squareUnderPointer(), squareOf("d4"));
}

TEST(game, click_on_the_head_of_a_piece_and_dragging) {
    // Behind the head of the pawn on e2 one sees the square e3, which is also one of its targets.
    play::Setup setup;
    setup.twoPlayers = true;
    Stage t(setup);
    CHECK(t.until([&] { return t.calm(); }));
    const auto head = t.window.project(scene::centreOf(squareOf("e2")) + scene::Vec3{0, 0.8, 0});
    const scene::View view(t.window.camera().viewpoint(), t.window.layout().board);
    CHECK_EQUAL(scene::Picker::surfaceAt(view, head->first, head->second), squareOf("e3"));
    t.click(head->first, head->second);
    CHECK_EQUAL(t.plies(), 0);
    CHECK_EQUAL(t.window.session().selected(), squareOf("e2"));
    // A trembling hand does not move it either.
    t.window.button(GLFW_MOUSE_BUTTON_LEFT, GLFW_PRESS, 0);
    t.window.movePointer(head->first + 4, head->second);
    t.step();
    t.window.button(GLFW_MOUSE_BUTTON_LEFT, GLFW_RELEASE, 0);
    CHECK_EQUAL(t.plies(), 0);
    t.click(head->first, head->second);
    t.window.movePointer(head->first, head->second);
    t.window.button(GLFW_MOUSE_BUTTON_LEFT, GLFW_PRESS, 0);
    const auto target = t.window.project(scene::centreOf(squareOf("e4")));
    t.window.movePointer(target->first, target->second);
    t.step();
    t.window.button(GLFW_MOUSE_BUTTON_LEFT, GLFW_RELEASE, 0);
    CHECK_EQUAL(t.plies(), 1);
    if (t.plies() == 1) CHECK_EQUAL(t.window.session().game().plies()[0].san, "e4");
}

TEST(game, buttons_count_where_they_were_pressed) {
    // While a picture is drawn, a quick hand presses, moves and releases. All these events arrive together, and the pointer is already
    // somewhere else.
    play::Setup setup;
    setup.twoPlayers = true;
    Stage t(setup);
    CHECK(t.until([&] { return t.calm(); }));
    GLFWwindow* handle = t.window.handle();
    const GLFWcursorposfun moved = glfwSetCursorPosCallback(handle, nullptr);
    glfwSetCursorPosCallback(handle, moved);
    const auto place = [&](const char* name, double up) { return *t.window.project(scene::centreOf(squareOf(name)) + scene::Vec3{0, up, 0}); };
    const auto event = [&](std::pair<double, double> spot) { moved(handle, spot.first, spot.second); };
    const auto button = [&](int number, int action) { t.window.button(number, action, 0); };
    t.window.movePointer(5, 400);
    t.step();
    event(place("e2", 0.7));
    button(GLFW_MOUSE_BUTTON_LEFT, GLFW_PRESS);
    event(place("e4", 0));
    button(GLFW_MOUSE_BUTTON_LEFT, GLFW_RELEASE);
    CHECK_EQUAL(t.plies(), 1);
    for (const auto& spot : {place("e7", 0.7), place("e5", 0)}) {
        event(spot);
        button(GLFW_MOUSE_BUTTON_LEFT, GLFW_PRESS);
        button(GLFW_MOUSE_BUTTON_LEFT, GLFW_RELEASE);
    }
    event({5, 400});
    CHECK_EQUAL(t.plies(), 2);
    CHECK(t.until([&] { return t.calm(); }));

    // The view turns as far as the pointer went, even if nothing was drawn in between, and only its own button ends that.
    const double before = t.window.camera().viewpoint().turn;
    event({200, 200});
    button(GLFW_MOUSE_BUTTON_RIGHT, GLFW_PRESS);
    event({240, 200});
    button(GLFW_MOUSE_BUTTON_MIDDLE, GLFW_RELEASE);
    event({260, 200});
    button(GLFW_MOUSE_BUTTON_RIGHT, GLFW_RELEASE);
    const double turned = t.window.camera().viewpoint().turn;
    CHECK(std::abs(turned - before) > 0.1);
    event({300, 200});
    button(GLFW_MOUSE_BUTTON_LEFT, GLFW_RELEASE);
    CHECK_EQUAL(t.window.camera().viewpoint().turn, turned);
    CHECK_EQUAL(t.plies(), 2);
}

TEST(game, view_with_mouse_and_wheel) {
    play::Setup setup;
    setup.twoPlayers = true;
    Stage t(setup);
    CHECK(t.until([&] { return t.calm(); }));
    const double before = t.window.camera().viewpoint().turn;
    t.window.movePointer(200, 200);
    t.window.button(GLFW_MOUSE_BUTTON_MIDDLE, GLFW_PRESS, 0);
    t.window.movePointer(260, 200);
    t.step();
    t.window.button(GLFW_MOUSE_BUTTON_MIDDLE, GLFW_RELEASE, 0);
    const double turned = t.window.camera().viewpoint().turn;
    CHECK(std::abs(turned - before) > 0.1);
    t.window.movePointer(300, 220);
    t.step();
    CHECK_EQUAL(t.window.camera().viewpoint().turn, turned);
    for (int i = 0; i < 30; ++i) t.window.scroll(-1);
    CHECK_EQUAL(t.window.camera().viewpoint().zoom, scene::farthestZoom);
    // From the largest distance back to the usual view.
    t.key(GLFW_KEY_C);
    CHECK(t.until([&] { return t.calm(); }, 5));
    CHECK(std::abs(t.window.camera().viewpoint().zoom - 1) < 1e-9);
    t.key(GLFW_KEY_V);
    CHECK(t.until([&] { return t.calm(); }, 5));
    CHECK(std::cos(t.window.camera().viewpoint().turn) < -0.999);
}

TEST(game, draws_only_when_something_changes) {
    play::Setup setup;
    setup.twoPlayers = true;
    Stage t(setup);
    CHECK(t.until([&] { return t.calm(); }));
    t.wait(0.2);
    const int before = t.window.framesDrawn();
    for (int i = 0; i < 100; ++i) t.step();
    CHECK(t.window.framesDrawn() - before <= 1);
}

TEST(game, ends_at_once_during_a_search) {
    for (const bool byKey : {true, false}) {
        play::Setup setup;
        setup.level = 10;
        setup.seconds = 600;
        setup.side = play::Side::Black;
        auto t = std::make_unique<Stage>(setup);
        t->wait(0.3);
        CHECK(t->window.session().thinking());
        const auto start = std::chrono::steady_clock::now();
        if (byKey) {
            t->window.key(GLFW_KEY_ESCAPE, GLFW_PRESS, 0);
            t->window.key(GLFW_KEY_Y, GLFW_PRESS, 0);
        } else {
            glfwSetWindowShouldClose(t->window.handle(), GLFW_TRUE);
        }
        CHECK(!t->step());
        t->window.close();
        t.reset();
        // Five times the promised 0.2 seconds, for busy machines.
        CHECK(secondsSince(start) < 1.0);
    }
}

TEST(game, settings_and_game_survive) {
    const TemporaryDirectory place;
    const auto storage = [&] { return play::Storage(place.path() / "config", place.path() / "state", place.path()); };
    play::Setup setup;
    setup.side = play::Side::White;
    setup.level = 1;
    WindowOptions options = Stage::options();
    options.sizeGiven = options.levelGiven = false;
    std::string fen;
    {
        Window first(options, setup, storage());
        skipWithoutOpenGl(first.open(true));
        CHECK_EQUAL(first.session().level(), 5);
        glfwSetWindowSize(first.handle(), 700, 500);
        first.key(GLFW_KEY_RIGHT_BRACKET, GLFW_PRESS, 0);
        for (int k : {GLFW_KEY_UP, GLFW_KEY_ENTER, GLFW_KEY_UP, GLFW_KEY_ENTER}) first.key(k, GLFW_PRESS, 0);
        for (int i = 0; i < 5; ++i) {
            glfwPostEmptyEvent();
            first.step();
        }
        CHECK(first.session().game().plyCount() >= 1);
        fen = first.session().game().position().fen();
        first.close();
    }
    Window second(options, setup, storage());
    CHECK_EQUAL(second.open(true), "");
    CHECK_EQUAL(second.session().level(), 6);
    int width = 0, height = 0;
    glfwGetWindowSize(second.handle(), &width, &height);
    CHECK(width == 700 && height == 500);
    CHECK(second.session().dialog() == Dialog::Continue);
    second.key(GLFW_KEY_Y, GLFW_PRESS, 0);
    CHECK_EQUAL(second.session().game().position().fen(), fen);
}

TEST(shapes_of_window, squares_are_found_in_every_shape) {
    play::Setup setup;
    setup.twoPlayers = true;
    WindowOptions options = Stage::options();
    options.animate = false;
    Stage t(setup, options);
    for (const auto& [width, height] : {std::pair{640, 480}, {900, 300}, {320, 700}, {1200, 700}, {320, 240}}) {
        glfwSetWindowSize(t.window.handle(), width, height);
        t.wait(0.1);
        int w = 0, h = 0;
        glfwGetFramebufferSize(t.window.handle(), &w, &h);
        CHECK(h == height && w == width);
        for (Square s = 16; s < 48; ++s) {
            const auto spot = t.window.project(scene::centreOf(s));
            CHECK(spot.has_value());
            t.window.movePointer(spot->first, spot->second);
            CHECK_EQUAL(t.window.squareUnderPointer(), s);
        }
    }
    CHECK_EQUAL(t.window.glError(), 0U);
}

TEST(shapes_of_window, full_screen_and_back) {
    play::Setup setup;
    setup.twoPlayers = true;
    Stage t(setup);
    CHECK(t.until([&] { return t.calm(); }));
    int x = 0, y = 0;
    glfwSetWindowPos(t.window.handle(), 50, 40);
    t.wait(0.1);
    glfwGetWindowPos(t.window.handle(), &x, &y);
    const GLFWvidmode before = *glfwGetVideoMode(glfwGetPrimaryMonitor());
    t.click("e2");
    t.key(GLFW_KEY_F);
    t.wait(0.2);
    CHECK(t.window.fullscreen());
    int width = 0, height = 0;
    glfwGetFramebufferSize(t.window.handle(), &width, &height);
    CHECK(width == before.width && height == before.height);
    const GLFWvidmode now = *glfwGetVideoMode(glfwGetPrimaryMonitor());
    CHECK(now.width == before.width && now.height == before.height && now.refreshRate == before.refreshRate);
    // The uppermost and the lowest row of pixels are not a square.
    for (int px = 0; px < width; px += 50)
        for (int py : {0, height - 1}) {
            t.window.movePointer(px, py);
            CHECK_EQUAL(t.window.squareUnderPointer(), noSquare);
        }
    t.click("e4");  // in the middle of a move back to the small window
    t.key(GLFW_KEY_F);
    t.wait(0.2);
    CHECK(!t.window.fullscreen());
    glfwGetFramebufferSize(t.window.handle(), &width, &height);
    CHECK(width == 640 && height == 480);
    int backX = 0, backY = 0;
    glfwGetWindowPos(t.window.handle(), &backX, &backY);
    CHECK(backX == x && backY == y);
    CHECK(t.until([&] { return t.calm(); }));
    CHECK_EQUAL(t.plies(), 1);
    CHECK_EQUAL(t.window.glError(), 0U);
}

TEST(shapes_of_window, minimised) {
    play::Setup setup;
    setup.twoPlayers = true;
    Stage t(setup);
    glfwIconifyWindow(t.window.handle());
    for (int i = 0; i < 20; ++i) t.step();
    glfwRestoreWindow(t.window.handle());
    t.wait(0.1);
    CHECK_EQUAL(t.window.glError(), 0U);
}

int main(int argc, char** argv) {
#if defined(__linux__)
    // The leak checker looks at the end of the program, when the driver is unloaded and its parts have no names any more. So keep it.
    for (const char* name : {"libGL.so.1", "libGLX.so.0", "libGLX_mesa.so.0"}) dlopen(name, RTLD_LAZY | RTLD_NODELETE);
#endif
    return check::main(argc, argv);
}
