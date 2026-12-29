// Starts other programs directly, without a shell.
#pragma once

#include <optional>
#include <string>
#include <vector>

namespace cgen {

struct ProcessResult {
    int status = 0;           // exit status, or 128 + number of the signal that ended the program
    std::string output;       // standard output
    std::string error_output;
};

// The absolute path of a program in PATH, if it is there. Relative entries of PATH are ignored.
std::optional<std::string> find_program(const std::string& name);

// Runs a program in a directory and waits for its end. Its input is empty, and it belongs to
// a session of its own, so that it cannot ask questions on the terminal. If a signal arrives, the program is ended
// and Interrupted is thrown. Throws Failure if it cannot be started.
ProcessResult run_process(const std::string& program, const std::vector<std::string>& arguments,
                          int directory, const std::vector<std::string>& environment);

}  // namespace cgen
