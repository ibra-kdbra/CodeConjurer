// The commands that work without a display.
#pragma once

#include <istream>
#include <string>

#include "options.hpp"

namespace app {

/// Standard output with every failure noticed, also a closed pipe or a full disk.
class Output {
public:
    /// Writes and flushes. False after the first failure.
    bool print(const std::string& text);
    bool good() const { return good_; }

private:
    bool good_ = true;
};

/// One line on standard error, beginning with the name of the program.
void complain(const std::string& text);

/// Runs the command of the options and returns the exit status.
int runCommand(const Options& options, std::istream& input);

/// Tests rules, notation, geometry and search in a few seconds.
int selfTest(Output& output);

}  // namespace app
