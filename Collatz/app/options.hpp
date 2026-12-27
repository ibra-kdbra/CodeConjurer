#pragma once

#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "hailstone/scan.hpp"
#include "hailstone/trajectory.hpp"

namespace app {

// The command line is wrong; the program ends with exit code 2.
class UsageError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

enum class Command { sequence, info, scan, random, help, version };
enum class Format { text, csv, json, jsonl };

struct Options {
    Command command = Command::help;
    std::vector<std::string> operands;

    Format format = Format::text;
    std::string output;  // empty: standard output
    hailstone::Limits limits;
    hailstone::Rule rule = hailstone::Rule::standard;
    bool quiet = false;

    bool summary_only = false;
    std::optional<std::uint64_t> head;
    std::optional<std::uint64_t> tail;

    bool from_stdin = false;

    bool steps_records = true;
    bool peak_records = true;
    std::uint64_t top = 0;
    std::uint64_t threads = 0;
    std::uint64_t table_mib = 64;
    bool progress = false;

    std::optional<std::uint64_t> seed;
};

// Reads the arguments after the program name. Throws UsageError or hailstone::Error.
Options parse_options(const std::vector<std::string>& arguments);

extern const char* const usage_text;

}  // namespace app
