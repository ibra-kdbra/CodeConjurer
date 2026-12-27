// What the monitor shows: finished values without any reference to files or to the time of reading.
#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace model {

// The same process is the same number and the same start: the system uses numbers again.
struct Identity {
    std::uint64_t number = 0;
    std::uint64_t start = 0;

    bool operator==(const Identity& other) const { return number == other.number && start == other.start; }
    bool operator!=(const Identity& other) const { return !(*this == other); }
};

// A value that is missing could not be determined.
struct Process {
    Identity identity;
    std::optional<std::uint64_t> parent;
    std::optional<std::uint32_t> user_number;
    std::string user;  // the name, or the number if there is no name
    std::optional<char> state;
    std::optional<double> cpu_percent;
    std::optional<std::uint64_t> resident;  // bytes
    std::optional<double> memory_percent;
    std::optional<double> cpu_seconds;
    std::optional<double> age_seconds;
    std::string name;
    std::vector<std::string> arguments;
    std::string command;  // the arguments as a shell would need them, or the name in brackets
};

struct Snapshot {
    double time = 0;  // seconds since 1970
    std::string host;
    std::string system_name;
    std::string kernel;
    std::optional<double> uptime;
    std::optional<std::array<double, 3>> load;
    std::optional<double> cpu_percent;
    std::map<int, std::optional<double>> cores;  // by number, in percent
    std::optional<std::uint64_t> memory_total;
    std::optional<std::uint64_t> memory_used;
    std::optional<std::uint64_t> memory_available;
    std::optional<std::uint64_t> swap_total;
    std::optional<std::uint64_t> swap_used;
    std::optional<double> core_limit;  // of the container
    std::optional<std::uint64_t> memory_limit;
    std::optional<std::uint64_t> memory_limit_used;
    std::vector<Process> processes;
    std::size_t running = 0;
};

// Percent of `whole`; no value if one is missing or the whole is 0.
std::optional<double> share(std::optional<std::uint64_t> part, std::optional<std::uint64_t> whole);

}  // namespace model
