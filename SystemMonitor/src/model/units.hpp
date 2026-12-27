// How values are written for people.
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace model {

inline constexpr const char* unknown = "-";

// 86399 s is 23:59:59, 400000 s is 4d 15:06:40.
std::string duration_text(std::optional<double> seconds);
// Powers of 1024: 512K, 7.0M, 1.5G, 250G.
std::string memory_text(std::optional<std::uint64_t> bytes);
// "1.9G of 7.6G"
std::string amount_text(std::optional<std::uint64_t> used, std::optional<std::uint64_t> total);
// One decimal place, without a percent sign.
std::string percent_text(std::optional<double> percent);
// A limit of a container: "1 core", "1.5 cores", "0.25 cores".
std::string cores_text(double cores);
std::string load_text(const std::optional<std::array<double, 3>>& load);

// One argument the way a shell would need it: as it is, or in quotes.
std::string quoted_argument(const std::string& argument);
// The whole command line, or the name in square brackets if there is none.
std::string command_text(const std::vector<std::string>& arguments, const std::string& name);

}  // namespace model
