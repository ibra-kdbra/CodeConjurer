#include "program.hpp"

#include <atomic>
#include <csignal>
#include <iostream>
#include <random>

#include "options.hpp"
#include "script.hpp"
#ifdef GAME_HAS_WINDOW
#include "painter.hpp"
#include "window.hpp"
#endif

namespace muster {
namespace {

std::atomic<bool> stopIsWanted{false};
static_assert(std::atomic<bool>::is_always_lock_free, "a signal handler may only use such variables");

void wantStop(int) { stopIsWanted = true; }

void watchSignals() {
    struct sigaction action {};
    action.sa_handler = wantStop;
    sigemptyset(&action.sa_mask);
    sigaction(SIGINT, &action, nullptr);
    sigaction(SIGTERM, &action, nullptr);
}

// The same numbers on every computer: the distributions of the standard library may differ, the generator does not.
void addRandomUnits(World& world, int count, unsigned seed) {
    std::mt19937 random(seed);
    const auto upTo = [&](double limit) { return static_cast<double>(random()) / 4294967296.0 * limit; };
    for (int i = 0; i < count; ++i) {
        const double x = upTo(world.width());
        const double y = upTo(world.height());
        Refusal why = Refusal::None;
        if (!world.addUnitNear({x, y}, {}, &why))
            throw std::invalid_argument("only " + std::to_string(i) + " of " + std::to_string(count) + " units could be placed: " + explain(why));
    }
}

int run(const Options& options, const Extras& extras) {
    std::optional<Script> script;
    if (options.script) script = Script::readFile(*options.script);
#ifndef GAME_HAS_WINDOW
    if (script && script->wantsPictures()) throw std::invalid_argument("this program was built without SDL2, it cannot make pictures");
#endif
    World world = options.map ? readMapFile(*options.map, options.world) : World(options.world.width, options.world.height);
    addRandomUnits(world, options.units, options.seed);

    Commander::Settings settings;
    settings.width = options.width;
    settings.height = options.height;
    settings.dragUnits = options.dragUnits;
    if (options.map) settings.mapFile = *options.map;
    watchSignals();

    if (options.headless) {
        Commander commander(world, settings);
        if (extras.prepare) extras.prepare(commander);
        const auto picture = [&](const std::string& file, [[maybe_unused]] double now) {
#ifdef GAME_HAS_WINDOW
            writePicture(file, commander, extras.looks, now);
#else
            (void)file;
#endif
        };
        return runScript(*script, commander, {std::cout, std::cerr, picture}, [] { return !stopIsWanted; });
    }
#ifdef GAME_HAS_WINDOW
    std::unique_ptr<Screen> screen;
    try {
        screen = std::make_unique<Screen>();
        const WindowSettings window = fitToScreen({"game", options.width, options.height, !options.sizeIsGiven});
        settings.width = window.width;
        settings.height = window.height;
        Commander commander(world, settings);
        if (extras.prepare) extras.prepare(commander);
        return runWindow(commander, extras.looks, window, script ? &*script : nullptr, stopIsWanted);
    } catch (const FileError&) {
        throw;
    } catch (const std::runtime_error& error) {
        std::cerr << "game: " << error.what() << "\n";
        return 1;
    }
#else
    std::cerr << "game: this program was built without SDL2 and has no window; --headless --script FILE works\n";
    return 1;
#endif
}

}  // namespace

int runProgram(int argc, char** argv, const Extras& extras) {
    try {
        const Options options = readOptions(argc, argv);
        int status = 0;
        if (options.help) {
            std::cout << helpText("game");
        } else if (options.version) {
            std::cout << "game " GAME_VERSION "\n";
        } else {
            status = run(options, extras);
        }
        std::cout.flush();
        if (std::cout) return status;
        std::cerr << "game: the output could not be written\n";
    } catch (const std::invalid_argument& error) {
        std::cerr << "game: " << error.what() << "\nTry --help.\n";
    } catch (const std::exception& error) {
        std::cerr << "game: " << error.what() << "\n";
    }
    return 2;
}

}  // namespace muster
