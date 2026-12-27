// The text formats in which Linux publishes its numbers, see proc(5), os-release(5), passwd(5) and cgroups(7).
//
// All functions take the content of a file as it is, also if it is empty, cut off or damaged. What cannot be read with
// certainty has no value; nothing here throws because of a file.
#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace proc {

// Decimal digits and nothing else. No value if the number does not fit into 64 bits.
std::optional<std::uint64_t> parse_number(std::string_view text);

// Ticks a processor has spent in its different states since the start of the computer.
struct ProcessorTimes {
    enum State { user, nice, system, idle, iowait, irq, softirq, steal, states };
    std::array<std::uint64_t, states> ticks{};
};

struct ProcessorTable {
    std::optional<ProcessorTimes> total;
    std::map<int, ProcessorTimes> cores;  // by number; cores that are switched off are missing
};
ProcessorTable parse_processors(std::string_view stat);

struct MemoryNumbers {  // bytes
    std::optional<std::uint64_t> total;
    std::optional<std::uint64_t> available;
    std::optional<std::uint64_t> swap_total;
    std::optional<std::uint64_t> swap_free;
};
MemoryNumbers parse_memory(std::string_view meminfo);

std::optional<double> parse_uptime(std::string_view uptime);
std::optional<std::array<double, 3>> parse_load(std::string_view loadavg);

// /proc/PID/stat
struct ProcessStat {
    std::string name;
    std::optional<char> state;
    std::optional<std::uint64_t> parent;
    std::optional<std::uint64_t> user_ticks;
    std::optional<std::uint64_t> system_ticks;
    std::optional<std::uint64_t> start_ticks;
    std::optional<std::uint64_t> resident_pages;
};
ProcessStat parse_process_stat(std::string_view stat);

// /proc/PID/status
struct ProcessStatus {
    std::optional<std::uint32_t> effective_user;
    std::optional<std::uint64_t> resident_bytes;
};
ProcessStatus parse_process_status(std::string_view status);

// /proc/PID/cmdline. A program that has written a title over its arguments is shown with this title as the only one.
std::vector<std::string> parse_arguments(std::string_view cmdline);

// The name of the operating system according to the content of os-release.
std::string parse_system_name(std::string_view os_release);

// User names by number, from a file in the format of passwd(5).
std::map<std::uint32_t, std::string> parse_users(std::string_view passwd);

// The path of the process in the cgroup v2 hierarchy, from /proc/PID/cgroup.
std::optional<std::string> parse_cgroup_path(std::string_view cgroup);
// The content of cpu.max as a number of cores; no value if there is no limit.
std::optional<double> parse_core_limit(std::string_view cpu_max);
// The first number of memory.max or memory.current; no value for "max".
std::optional<std::uint64_t> parse_byte_count(std::string_view content);

}  // namespace proc
