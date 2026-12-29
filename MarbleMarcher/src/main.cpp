#include <csignal>
#include <iostream>

#include "core/commands.hpp"
#include "core/lines.hpp"
#include "core/version.hpp"
#ifdef MARBLE_WITH_WINDOW
#include "window/game.hpp"
#endif

namespace {

extern "C" void stopSoon(int) { marble::stopRequested = true; }

int start(const marble::Options& options) {
    using namespace marble;
    const Streams streams{std::cout, std::cerr};
    if (options.help) {
        std::cout << helpText();
        return 0;
    }
    if (options.version) {
        std::cout << "MarbleMarcher " << programVersion << "\n";
        return 0;
    }
    if (options.listLevels) {
        Store store(options.data.empty() ? usualDataFolder() : options.data, Store::Access::readOnly);
        for (const std::string& message : store.takeMessages()) std::cerr << "MarbleMarcher: " << message << "\n";
        return listLevels(store, streams);
    }
    if (options.check) return checkLevels(options, streams);
    if (!options.render.empty()) return renderPicture(options, streams);
    if (options.headless) return calculateReplay(options, streams);
#ifdef MARBLE_WITH_WINDOW
    try {
        return Game(options).run();
    } catch (const WindowError& problem) {
        std::cerr << "MarbleMarcher: " << problem.what() << "\n";
        return 1;
    }
#else
    std::cerr << "MarbleMarcher: this program was built without SDL2, so there is no window; see --help for the rest\n";
    return 1;
#endif
}

}  // namespace

int main(int count, char** words) {
    std::signal(SIGINT, stopSoon);
    std::signal(SIGTERM, stopSoon);
    std::signal(SIGXFSZ, SIG_IGN);  // a limit on file sizes is reported like a full disk
    try {
        const int status = start(marble::readOptions(count, words));
        std::cout.flush();
        if (!std::cout) {
            std::cerr << "MarbleMarcher: cannot write to standard output\n";
            return 2;
        }
        return status;
    } catch (const marble::UsageError& problem) {
        std::cerr << "MarbleMarcher: " << problem.what() << "\nTry 'MarbleMarcher --help'.\n";
    } catch (const std::exception& problem) {
        std::cerr << "MarbleMarcher: " << problem.what() << "\n";
    }
    return 2;
}
