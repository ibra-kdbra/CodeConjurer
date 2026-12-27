#include "console.hpp"

#include <unistd.h>

#include <algorithm>
#include <cstdio>

namespace filelock::app {

Console::Console() : terminal_(::isatty(STDERR_FILENO) == 1) {}

void Console::print(const std::string& line)
{
    if (progressShown_)
        std::fputs("\r\033[K", stderr);
    progressShown_ = false;
    std::fprintf(stderr, "filelock: %s\n", line.c_str());
}

void Console::info(const std::string& text)
{
    if (!quiet_)
        print(text);
}

void Console::notice(const std::string& text) { print(text); }
void Console::warning(const std::string& text) { print("warning: " + text); }
void Console::error(const std::string& text) { print(text); }

Progress Console::progress(const char* verb, std::optional<std::uint64_t> total)
{
    if (quiet_ || !terminal_)
        return {};
    using namespace std::chrono_literals;
    nextProgress_ = std::chrono::steady_clock::now() + 500ms; // a short job needs no display
    return [this, verb, total](std::uint64_t done) {
        const auto now = std::chrono::steady_clock::now();
        if (now < nextProgress_)
            return;
        nextProgress_ = now + 200ms;
        progressShown_ = true;
        const double mib = static_cast<double>(done) / (1 << 20);
        if (total && *total != 0)
            std::fprintf(stderr, "\r\033[K%s %.0f MiB, %d %%", verb, mib,
                         static_cast<int>(100.0 * static_cast<double>(std::min(done, *total)) /
                                          static_cast<double>(*total)));
        else
            std::fprintf(stderr, "\r\033[K%s %.0f MiB", verb, mib);
    };
}

} // namespace filelock::app
