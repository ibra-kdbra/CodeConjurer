#ifndef JSONCONVERTER_TESTS_PROCESS_HPP
#define JSONCONVERTER_TESTS_PROCESS_HPP

#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace test {

struct Result {
    int status = -1;  // the exit status, or 128 plus the number of the signal
    std::string output;
    std::string errors;
};

struct Process {
    std::vector<std::string> words;  // the program and its arguments
    std::string input;
    std::filesystem::path directory;                  // to start in; empty: the current one
    std::function<bool()> prepare;                    // runs in the new process; false: give up with status 77
    bool errors_into_output = false;                  // as a terminal would show them
};

/// Runs a program to its end.
Result run(const Process& process);

}  // namespace test

#endif
