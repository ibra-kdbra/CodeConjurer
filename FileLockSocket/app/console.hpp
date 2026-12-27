// Everything the program says goes to standard error through this class; only info, help and version use standard
// output.
#pragma once

#include "filelock/stream.hpp"

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>

namespace filelock::app {

class Console {
public:
    Console();
    void setQuiet(bool quiet) { quiet_ = quiet; }

    void info(const std::string& text);    // left out with --quiet
    void notice(const std::string& text);  // always shown
    void warning(const std::string& text);
    void error(const std::string& text);

    /// A progress display on one line; does nothing if standard error is not a terminal. Valid as long as the
    /// console.
    Progress progress(const char* verb, std::optional<std::uint64_t> total);

private:
    void print(const std::string& line);

    bool quiet_ = false;
    bool terminal_;
    bool progressShown_ = false;
    std::chrono::steady_clock::time_point nextProgress_{};
};

} // namespace filelock::app
