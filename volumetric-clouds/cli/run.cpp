#include "run.hpp"

#include <fcntl.h>
#include <unistd.h>

#include <atomic>
#include <cerrno>
#include <csignal>
#include <iostream>
#include <new>
#include <thread>

#include "presets.hpp"

namespace nimbus {
namespace {

std::atomic<int> stopping{0};  // the number of the signal
static_assert(std::atomic<int>::is_always_lock_free, "a signal handler may only use such variables");
int signalPipe[2] = {-1, -1};
void wantStop(int signal) {
    const int error = errno;
    stopping = signal;
    if (signalPipe[1] >= 0) [[maybe_unused]] const ssize_t written = write(signalPipe[1], "s", 1);
    errno = error;
}

int render(const Options& options, const GraphicsCard* card) {
    std::vector<std::string> warnings;
    Settings settings = settingsFrom(options, Settings(), warnings);
    for (const std::string& w : warnings) std::cerr << "volumetric-clouds: " << w << "\n";

    std::unique_ptr<PictureRenderer> gpu;
    if (options.renderer != Renderer::Cpu) {
        std::string problem = "this program was built without Qt, it cannot use the graphics card";
        if (card) gpu = card->open(problem);
        if (!gpu && options.renderer == Renderer::Gpu) {
            std::cerr << "volumetric-clouds: " << problem << "\nTry --renderer cpu.\n";
            return 1;
        }
    }
    const int threads = processorThreads(options);
    const auto [width, height] = options.size.value_or(std::pair{1280, 720});
    Workshop workshop(threads);
    const double start = settings[Id::Time];
    for (int frame = 0; frame < options.frames; ++frame) {
        settings.set(Id::Time, start + frame * options.interval);
        const Scene scene = workshop.scene(settings);
        const auto rows = [&, w = width, h = height](int first, int last) {
            return gpu ? gpu->rows(scene, w, h, first, last) : renderRows(scene, w, h, first, last, threads);
        };
        const std::string path = options.isSeries ? numbered(options.picture, frame) : options.picture;
        if (!writePicture(path, scene, width, height, rows, [] { return !stopIsWanted(); })) {
            std::cerr << "volumetric-clouds: stopped, " << path << " was not written\n";
            return 128 + stopping;
        }
    }
    return 0;
}

int perform(int argc, char** argv, const GraphicsCard* card) {
    const Options options = readOptions(argc, argv);
    switch (options.task) {
        case Options::Task::Help: std::cout << helpText(); return 0;
        case Options::Task::Version: std::cout << "volumetric-clouds " NIMBUS_VERSION "\n"; return 0;
        case Options::Task::ListPresets: std::cout << presetTable(); return 0;
        case Options::Task::ListSettings: std::cout << settingTable(); return 0;
        case Options::Task::Info:
            if (card) return card->info();
            std::cout << "This program was built without Qt: there is no window, and --render uses the processor.\n";
            return 1;
        case Options::Task::Render: watchSignals(); return render(options, card);
        case Options::Task::Window: break;
    }
    if (card) return card->window(options, argc, argv);
    std::cerr << "volumetric-clouds: this program was built without Qt and has no window; --render FILE works\n";
    return 1;
}

}  // namespace

int processorThreads(const Options& options) { return options.threads > 0 ? options.threads : std::max(1, static_cast<int>(std::thread::hardware_concurrency())); }

void watchSignals() {
    if (signalPipe[0] < 0 && pipe2(signalPipe, O_CLOEXEC | O_NONBLOCK) != 0) signalPipe[0] = signalPipe[1] = -1;
    struct sigaction action {};
    action.sa_handler = wantStop;
    sigemptyset(&action.sa_mask);
    sigaction(SIGINT, &action, nullptr);
    sigaction(SIGTERM, &action, nullptr);
}
bool stopIsWanted() { return stopping != 0; }
int signalFile() { return signalPipe[0]; }

int runProgram(int argc, char** argv, const GraphicsCard* card) {
    // A file that may not grow any more is then reported like a full disk, and not by ending the program.
    std::signal(SIGXFSZ, SIG_IGN);
    try {
        const int status = perform(argc, argv, card);
        std::cout.flush();
        if (std::cout) return status;
        std::cerr << "volumetric-clouds: the output could not be written\n";
    } catch (const std::invalid_argument& error) {
        std::cerr << "volumetric-clouds: " << error.what() << "\nTry --help.\n";
    } catch (const std::bad_alloc&) {
        std::cerr << "volumetric-clouds: there is not enough memory\n";
        return 1;
    } catch (const std::exception& error) {
        std::cerr << "volumetric-clouds: " << error.what() << "\n";
    }
    return 2;
}

}  // namespace nimbus
