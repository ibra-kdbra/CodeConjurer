#include <csignal>
#include <exception>
#include <iostream>

#include "chess3d/base/files.hpp"
#include "commands.hpp"
#include "options.hpp"

#if defined(CHESS3D_WINDOW)
#include <random>

#include "window.hpp"
#endif

namespace {

#if defined(CHESS3D_WINDOW)

int runWindow(const app::Options& options, const play::Setup& prepared) {
    window::WindowOptions wanted;
    if (options.size) {
        wanted.width = options.size->first;
        wanted.height = options.size->second;
        wanted.sizeGiven = true;
    }
    wanted.levelGiven = options.level.has_value();
    wanted.fullscreen = options.fullscreen;
    wanted.quality = static_cast<window::Quality>(options.quality);
    wanted.animate = options.animate;
    wanted.verbose = options.verbose;

    play::Setup setup = prepared;
    setup.seed = options.seed ? *options.seed : std::random_device{}();
    if (options.mode == app::Mode::Screenshot) {
        const std::string problem = window::saveScreenshot(wanted, setup, options.screenshot, options.screenshotPng);
        if (problem.empty()) return 0;
        app::complain(problem);
        return 1;
    }
    window::Window window(wanted, setup, play::Storage::forUser());
    const std::string problem = window.open(!options.position && !options.open);
    if (!problem.empty()) {
        app::complain(problem);
        return 1;
    }
    window.run();
    window.close();
    return 0;
}

#else

int runWindow(const app::Options&, const play::Setup&) {
    app::complain("this program was built without a window; the --headless commands work, see --help");
    return 1;
}

#endif

int run(const std::vector<std::string>& arguments) {
    app::Options options;
    std::string error;
    if (!app::parseOptions(arguments, options, error)) {
        app::complain(error);
        return 2;
    }
    if (options.mode == app::Mode::Help || options.mode == app::Mode::Version) {
        app::Output output;
        if (output.print(options.mode == app::Mode::Help ? app::helpText() : app::versionText())) return 0;
        app::complain("standard output cannot be written");
        return 1;
    }
    if (options.mode == app::Mode::Headless) return app::runCommand(options, std::cin);

    play::Setup setup;
    setup.side = options.side;
    setup.twoPlayers = options.twoPlayers;
    setup.level = options.level.value_or(chess::usualLevel);
    setup.seconds = options.seconds;
    if (options.position) setup.game = chess::Game(*options.position);
    if (options.open) {
        auto game = play::Storage::openGame(base::fs::u8path(*options.open), error);
        if (!game) {
            app::complain("option --open: " + *options.open + ": " + error);
            return 1;
        }
        setup.game = std::move(*game);
    }
    return runWindow(options, setup);
}

}  // namespace

int main(int argc, char** argv) {
#if defined(SIGPIPE)
    std::signal(SIGPIPE, SIG_IGN);  // a closed pipe is reported by the failed write
#endif
    try {
        return run(std::vector<std::string>(argv + (argc > 0 ? 1 : 0), argv + argc));
    } catch (const std::exception& problem) {
        app::complain(std::string("unexpected problem: ") + problem.what());
        return 1;
    }
}
