// Pictures, drawn by the software renderer of SDL.
#include <sys/resource.h>
#include <SDL.h>
#include <unistd.h>

#include <csignal>
#include <cstdlib>

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <set>
#include <stdexcept>

#include "check.hpp"
#include "painter.hpp"
#include "strokes.hpp"
#include "window.hpp"

using namespace muster;

namespace {

struct Picture {
    int width = 0;
    int height = 0;
    std::string bytes;

    std::uint32_t at(int x, int y) const {
        const std::size_t i = static_cast<std::size_t>(y * width + x) * 3;
        const auto part = [&](std::size_t k) { return static_cast<std::uint32_t>(static_cast<unsigned char>(bytes.at(i + k))); };
        return part(0) << 16 | part(1) << 8 | part(2);
    }
    // How many pixels of the rectangle have the colour.
    int count(int left, int top, int right, int bottom, std::uint32_t colour) const {
        int found = 0;
        for (int y = top; y < bottom; ++y)
            for (int x = left; x < right; ++x) found += at(x, y) == colour;
        return found;
    }
};

Picture picture(const Commander& commander, const Looks& looks = {}, double now = 1000) {
    const std::string file = (std::filesystem::temp_directory_path() / ("muster-picture-" + std::to_string(::getpid()) + ".ppm")).string();
    writePicture(file, commander, looks, now);
    std::ifstream in(file, std::ios::binary);
    Picture result;
    std::string magic;
    int most = 0;
    in >> magic >> result.width >> result.height >> most;
    CHECK_EQUAL(magic, std::string("P6"));
    CHECK_EQUAL(most, 255);
    in.get();
    result.bytes.assign(std::istreambuf_iterator<char>(in), {});
    CHECK_EQUAL(result.bytes.size(), static_cast<std::size_t>(result.width) * static_cast<std::size_t>(result.height) * 3);
    std::filesystem::remove(file);
    return result;
}

constexpr std::uint32_t white = 0xFFFFFF;
constexpr std::uint32_t red = 0xFF0000;
constexpr std::uint32_t black = 0x000000;

struct Scene {
    World world{400, 300};
    Commander commander{world, {.width = 400, .height = 300}};
};

}  // namespace

TEST(empty_world_is_white) {
    const Scene scene;
    const Picture p = picture(scene.commander);
    CHECK_EQUAL(p.width, 400);
    CHECK_EQUAL(p.height, 300);
    CHECK_EQUAL(p.count(0, 0, 400, 300, white), 400 * 300);
}

TEST(selected_unit) {
    Scene scene;
    scene.world.addUnit({100, 100});
    scene.world.addUnit({200, 100});
    scene.commander.select({1});
    const Picture p = picture(scene.commander);
    // A frame of 4 pixels, inside the unit.
    CHECK_EQUAL(p.at(100, 100), red);
    CHECK_EQUAL(p.count(75, 75, 125, 125, red), 42 * 42);
    CHECK_EQUAL(p.count(75, 75, 125, 125, black), 50 * 50 - 42 * 42);
    CHECK_EQUAL(p.at(75, 75), black);
    CHECK_EQUAL(p.at(124, 124), black);
    CHECK_EQUAL(p.at(78, 100), black);
    CHECK_EQUAL(p.at(79, 100), red);
    CHECK_EQUAL(p.at(74, 100), white);
    CHECK_EQUAL(p.at(125, 100), white);
    CHECK_EQUAL(p.count(175, 75, 225, 125, red), 50 * 50);  // not selected
    CHECK_EQUAL(p.count(0, 0, 400, 300, white), 400 * 300 - 2 * 50 * 50);
}

TEST(area_and_draft) {
    Scene scene;
    scene.commander.handle(Input::down(Button::Left, {50, 40}), 1);
    scene.commander.handle(Input::move({250, 140}), 1);
    Picture p = picture(scene.commander);
    CHECK(p.at(50, 100) != white);
    CHECK(p.at(150, 40) == p.at(50, 100));
    CHECK(p.at(249, 100) == p.at(50, 100));
    CHECK(p.at(150, 90) != white && p.at(150, 90) != p.at(50, 100));  // a light colour inside
    CHECK_EQUAL(p.at(48, 100), white);
    CHECK_EQUAL(p.at(251, 100), white);
    scene.commander.handle(Input::up(Button::Left, {250, 140}), 1);
    CHECK_EQUAL(picture(scene.commander).count(0, 0, 400, 300, white), 400 * 300);

    scene.world.addUnit({100, 200});
    scene.commander.handle(Input::press(keyOf('E')), 1);
    scene.commander.handle(Input::down(Button::Left, {200, 100}), 1);
    scene.commander.handle(Input::move({260, 200}), 1);
    p = picture(scene.commander);
    const std::uint32_t possible = p.at(230, 150);
    scene.commander.handle(Input::move({90, 250}), 1);
    p = picture(scene.commander);
    CHECK(p.at(180, 150) != possible && p.at(180, 150) != white);
    scene.commander.handle(Input::move({260, 200}), 1);
    scene.commander.handle(Input::up(Button::Left, {260, 200}), 1);
    p = picture(scene.commander);
    CHECK(p.at(230, 150) != white && p.at(230, 150) != possible);
    CHECK_EQUAL(p.count(200, 100, 260, 200, p.at(230, 150)), 60 * 100);
}

TEST(ways_and_states) {
    Scene scene;
    scene.world.addUnit({50, 150});
    scene.commander.select({1});
    scene.commander.handle(Input::down(Button::Right, {350, 150}), 999.9);
    scene.commander.handle(Input::up(Button::Right, {350, 150}), 999.9);
    for (int i = 0; i < 6; ++i) scene.world.step();
    Picture p = picture(scene.commander);
    CHECK(p.at(200, 150) != white);  // the way
    CHECK_EQUAL(p.at(200, 140), white);
    CHECK(p.count(320, 120, 380, 149, white) < 60 * 29);  // the sign at the target
    CHECK_EQUAL(picture(scene.commander, {}, 1010).count(320, 120, 380, 149, white), 60 * 29);
    // The states look different: the signs have another shape.
    std::set<int> signs;
    const auto sign = [&] {
        const Point at = scene.world.unit(1)->position;
        const int x = static_cast<int>(at.x);
        const int y = static_cast<int>(at.y);
        return picture(scene.commander).count(x - 20, y - 20, x + 20, y + 20, white);
    };
    signs.insert(sign());
    scene.world.grab(1);
    signs.insert(sign());
    scene.world.release(1);
    signs.insert(sign());
    CHECK(signs.contains(0));
    scene.world.addWall({150, 0, 160, 125});
    scene.world.addWall({150, 175, 160, 300});
    scene.world.go({1}, {350, 150});
    scene.world.step();
    scene.world.addUnit({155, 150});  // closes the opening
    CHECK(scene.world.unit(1)->state == State::Waiting);
    signs.insert(sign());
    CHECK_EQUAL(signs.size(), std::size_t{4});
}

TEST(own_look) {
    Scene scene;
    scene.world.addUnit({100, 100}, {.size = 40, .colour = 0x2050A0, .kind = 7});
    scene.world.addUnit({300, 100}, {.size = 40, .colour = 0x2050A0, .kind = 8});
    const Looks looks{{7, [](Brush& brush, const Unit& unit, Point centre, double half) { brush.disc(centre, half, unit.spec.colour); }}};
    const Picture p = picture(scene.commander, looks);
    CHECK_EQUAL(p.at(100, 100), 0x2050A0U);
    CHECK_EQUAL(p.at(82, 82), white);  // round
    CHECK_NEAR(p.count(80, 80, 120, 120, 0x2050A0), 3.14159 * 20 * 20, 40);
    CHECK_EQUAL(p.count(280, 80, 320, 120, 0x2050A0), 40 * 40);
}

TEST(zoomed_and_moved) {
    World world(1000, 1000);
    world.addUnit({500, 500});
    Commander commander(world, {.width = 400, .height = 300});
    commander.select({1});
    commander.handle(Input::wheel(-6, {200, 150}), 1);
    const Picture p = picture(commander);
    const Point centre = commander.camera().toWindow({500, 500});
    CHECK_EQUAL(p.at(static_cast<int>(centre.x), static_cast<int>(centre.y)), red);
    CHECK(p.at(1, 150) != white);  // outside of the world
}

TEST(help_uses_only_known_letters) {
    Scene scene;
    scene.commander.handle(Input::press(Key::Help), 1);
    const Picture p = picture(scene.commander);
    CHECK(p.count(0, 0, 400, 300, white) < 400 * 300);
    for (char c = 'A'; c <= 'Z'; ++c) CHECK(strokes::isKnown(c));
    for (char c = 'a'; c <= 'z'; ++c) CHECK(strokes::isKnown(c));
    for (char c = '0'; c <= '9'; ++c) CHECK(strokes::isKnown(c));
    for (const char c : std::string(" .,:-+/()'!?=_%<>")) CHECK(strokes::isKnown(c));
    CHECK(!strokes::isKnown('\x80'));
    // No two letters look the same.
    std::set<std::string> shapes;
    for (const char c : std::string("ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.,:-+/()'!?=_%<>")) {
        std::string shape;
        strokes::visit(c, [&](Point a, Point b) {
            for (const double v : {a.x, a.y, b.x, b.y}) {
                CHECK(v >= 0 && v <= 7);
                shape += std::to_string(static_cast<int>(v));
            }
        });
        CHECK(!shape.empty());
        CHECK(shapes.insert(shape).second);
    }
}

TEST(picture_cannot_be_written) {
    Scene scene;
    for (const char* file : {"/no/such/folder/a.ppm", "/dev/full"}) {
        bool thrown = false;
        try {
            writePicture(file, scene.commander, {}, 0);
        } catch (const std::runtime_error& error) {
            thrown = std::string(error.what()).find(file) != std::string::npos;
        }
        CHECK(thrown);
    }
    CHECK(std::filesystem::exists("/dev/full"));
}

TEST(full_disk_keeps_the_old_picture) {
    Scene scene;
    const std::string file = (std::filesystem::temp_directory_path() / ("muster-old-" + std::to_string(::getpid()) + ".ppm")).string();
    std::ofstream(file) << "old";
    std::signal(SIGXFSZ, SIG_IGN);
    rlimit before{};
    ::getrlimit(RLIMIT_FSIZE, &before);
    for (const rlim_t room : {rlim_t{0}, rlim_t{5}, rlim_t{1000}}) {
        const rlimit small{room, before.rlim_max};
        ::setrlimit(RLIMIT_FSIZE, &small);
        bool thrown = false;
        try {
            writePicture(file, scene.commander, {}, 0);
        } catch (const std::runtime_error&) {
            thrown = true;
        }
        ::setrlimit(RLIMIT_FSIZE, &before);
        CHECK(thrown);
        std::string now;
        std::ifstream(file) >> now;
        CHECK_EQUAL(now, std::string("old"));
    }
    std::filesystem::remove(file);
}

// Events as SDL gives them go into the real window loop, without a display.
TEST(keys_of_the_window) {
    ::setenv("SDL_VIDEODRIVER", "dummy", 1);
    const Screen screen;
    const auto key = [](SDL_Keycode code, SDL_Scancode place, bool down, int held) {
        SDL_Event event{};
        event.type = down ? SDL_KEYDOWN : SDL_KEYUP;
        event.key.keysym.sym = code;
        event.key.keysym.scancode = place;
        event.key.keysym.mod = static_cast<Uint16>(held);
        SDL_PushEvent(&event);
    };
    const auto click = [](int x, int y) {
        for (const Uint32 type : {SDL_MOUSEBUTTONDOWN, SDL_MOUSEBUTTONUP}) {
            SDL_Event event{};
            event.type = type;
            event.button.button = SDL_BUTTON_LEFT;
            event.button.x = x;
            event.button.y = y;
            SDL_PushEvent(&event);
        }
    };
    const auto selectedAfter = [](Scene& scene) {
        SDL_Event end{};
        end.type = SDL_QUIT;
        SDL_PushEvent(&end);
        const std::atomic<bool> stop{false};
        runWindow(scene.commander, {}, {"test", 400, 300, false}, nullptr, stop);
        return scene.commander.selection().size();
    };
    {
        Scene scene;
        scene.world.addUnit({100, 100});
        scene.world.addUnit({300, 200});
        key(SDLK_LSHIFT, SDL_SCANCODE_LSHIFT, true, KMOD_LSHIFT);
        key(SDLK_RSHIFT, SDL_SCANCODE_RSHIFT, true, KMOD_SHIFT);
        key(SDLK_RSHIFT, SDL_SCANCODE_RSHIFT, false, KMOD_LSHIFT);
        click(100, 100);
        click(300, 200);
        CHECK_EQUAL(selectedAfter(scene), std::size_t{2});
    }
    {
        Scene scene;
        scene.world.addUnit({100, 100});
        scene.world.addUnit({300, 200});
        key(SDLK_LCTRL, SDL_SCANCODE_LCTRL, true, KMOD_LCTRL);
        key(0x0444, SDL_SCANCODE_A, true, KMOD_LCTRL);  // a Cyrillic letter at the place of A: all units
        CHECK_EQUAL(selectedAfter(scene), std::size_t{2});
    }
}

int main(int argc, char** argv) { return check::main(argc, argv); }
