#pragma once

#include "runtime/runtime.h"

#include <stdexcept>
#include <string>
#include <vector>

namespace jsteps {

class UsageError : public std::runtime_error {
public:
    explicit UsageError(const std::string& text, std::string about = {})
        : std::runtime_error(text), command(std::move(about)) {}

    std::string command;  // whose help may be useful
};

struct CommandLine {
    std::string command;
    std::vector<std::string> files;  // file names, or the topic of `help`
    bool hasText = false;            // -e
    std::string text;
    std::string out;                 // -o
    bool json = false;
    bool binary = false;
    bool node = false;
    unsigned rounds = 5;
    RunOptions run;
};

// Throws UsageError.
CommandLine parseCommandLine(const std::vector<std::string>& arguments);

std::string generalHelp();
// Throws UsageError for an unknown command.
std::string helpFor(const std::string& command);

}  // namespace jsteps
