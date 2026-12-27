#pragma once

#include "rules.h"

#include <cstdint>
#include <iosfwd>
#include <optional>
#include <string>
#include <vector>

namespace snake {

constexpr const char* version = "2.0.0";
constexpr int fastest_speed = 60;

struct Options {
    bool help = false;
    bool version = false;
    bool open_edges = false;
    bool mute = false;
    std::optional<std::uint64_t> seed;
    std::optional<Field> field;
    std::optional<int> steps_per_second;
    std::optional<std::string> simulate;
    std::string name;
};

/// Returns nothing after writing what is wrong to `errors`.
std::optional<Options> read_options(const std::vector<std::string>& arguments, std::ostream& errors);
void print_help(std::ostream& output);

} // namespace snake
