#include "options.h"
#include "simulation.h"
#include "window.h"

#include <cerrno>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <exception>
#include <iostream>
#include <random>

namespace {

using namespace pong;

std::uint64_t freshSeed() {
    // The clock is mixed in because a system without random numbers of its own may throw or repeat itself.
    auto seed = static_cast<std::uint64_t>(std::chrono::system_clock::now().time_since_epoch().count());
    try {
        std::random_device device;
        seed ^= static_cast<std::uint64_t>(device()) << 32;
        seed ^= device();
    } catch (const std::exception&) {
        return seed;
    }
    return seed;
}

int simulateFile(const Options& options) {
    const bool isStandardInput = options.simulation == "-";
    const std::string name = isStandardInput ? "standard input" : printable(options.simulation, std::string::npos);
    // The functions of C are used because the streams of C++ take a failure to read, for example from a directory,
    // for the end of the file.
    std::FILE* const file = isStandardInput ? stdin : std::fopen(options.simulation.c_str(), "rb");
    std::string text(kLongestScript + 1, '\0');
    text.resize(file != nullptr ? std::fread(text.data(), 1, text.size(), file) : 0);
    if (file == nullptr || std::ferror(file) != 0) {
        std::cerr << "pong: " << name << ": " << std::strerror(errno) << '\n';
        return 1;
    }
    return simulate(text, name, options.game, std::cout, std::cerr);
}

int start(const Options& options) {
    switch (options.task) {
    case Task::Help:
        std::cout << usage();
        return 0;
    case Task::Version:
        std::cout << "pong " << PONG_VERSION << '\n';
        return 0;
    case Task::ListControllers:
        return listControllers();
    case Task::Simulate:
        return simulateFile(options);
    case Task::Play:
        break;
    }
    return playInWindow(options);
}

} // namespace

int main(int argc, char** argv) {
    ParsedOptions parsed = parseOptions(std::vector<std::string>(argv + (argc > 0 ? 1 : 0), argv + argc));
    if (!parsed.error.empty()) {
        std::cerr << "pong: " << parsed.error << "\n\n" << usage();
        return 2;
    }
    if (!parsed.options.hasSeed) {
        parsed.options.game.seed = freshSeed();
    }
    const int status = start(parsed.options);
    std::cout.flush();
    if (!std::cout && status == 0) {
        std::cerr << "pong: the output cannot be written\n";
        return 1;
    }
    return status;
}
