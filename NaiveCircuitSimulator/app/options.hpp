#pragma once

#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

#include "nodewise/netlist.hpp"
#include "nodewise/simulate.hpp"

namespace app {

// The command line is wrong.
class UsageError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

enum class Task { run, check, help, version };
enum class Format { text, csv, json };

struct Options {
    Task task = Task::run;
    std::string input;
    std::string output;  // empty: standard output
    bool operating_point = false;
    Format format = Format::text;
    int precision = 6;
    bool quiet = false;
    nodewise::ReadLimits read_limits;
    nodewise::RunLimits run_limits;
};

// Reads the arguments after the program name. Throws UsageError.
Options parse_options(const std::vector<std::string>& arguments);

extern const char* const usage_text;

}  // namespace app
