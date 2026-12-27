#pragma once

#include <functional>
#include <string>
#include <vector>

// Runs a program the way a shell would and collects everything it does.
struct Outcome {
    int code = -1;     // exit code, or -1 when a signal ended the program
    int signal = 0;    // the signal, if any
    std::string out;
    std::string err;
};

struct RunSetup {
    std::string input;              // content of standard input
    std::string input_path;         // or a path to open as standard input
    std::string output_path;        // write standard output here instead of collecting it
    bool close_output = false;      // start with standard output closed
    bool close_errors = false;      // start with standard error closed
    int read_lines = -1;            // read that many lines through a pipe, then close it
    long largest_file = -1;         // the program may not write files with more bytes
    std::string interrupt_on;       // send SIGINT once this text has appeared on standard error
};

Outcome run_program(const std::vector<std::string>& arguments, const RunSetup& setup = {});
