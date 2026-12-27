// The command line of the program.
#pragma once

#include <optional>
#include <string>
#include <vector>

#include "model/arrangement.hpp"

namespace app {

enum class Output { automatic, text, json };

struct Options {
    double interval = 1;
    bool interval_given = false;
    model::Order order;
    std::string user;
    std::string filter;
    std::optional<std::size_t> lines;  // 0: all
    Output output = Output::automatic;
    std::optional<unsigned long> count;
    bool per_core = false;
    bool relative_to_computer = false;
    bool ascii = false;
    bool no_color = false;
    std::string proc = "/proc";
    std::string etc = "/etc";
    std::string cgroup;  // empty: /sys/fs/cgroup, unless another /proc was chosen
    bool help = false;
    bool version = false;
};

struct ParsedOptions {
    Options options;
    std::string error;  // empty if the command line is correct
};

ParsedOptions parse_options(const std::vector<std::string>& arguments);
std::string help_text();

inline constexpr double shortest_interval = 0.1;
inline constexpr double longest_interval = 3600;

}  // namespace app
