#include "proc/formats.hpp"

#include <algorithm>
#include <limits>

namespace proc {
namespace {

constexpr std::uint64_t most = std::numeric_limits<std::uint64_t>::max();

bool is_digit(char c) { return c >= '0' && c <= '9'; }
bool is_space(char c) { return c == ' ' || c == '\t' || c == '\n'; }

// Calls `use` for each line that is complete. A file that was cut off ends in the middle of a line, and half a number
// looks like a whole one.
template <typename Use>
void for_each_complete_line(std::string_view text, Use use) {
    for (std::size_t begin = 0; begin < text.size();) {
        const std::size_t end = text.find('\n', begin);
        if (end == std::string_view::npos) return;
        use(text.substr(begin, end - begin));
        begin = end + 1;
    }
}

// Takes words from the front of a text, separated by blanks.
class Words {
public:
    explicit Words(std::string_view text) : rest_(text) {}

    std::optional<std::string_view> next() {
        while (!rest_.empty() && is_space(rest_.front())) rest_.remove_prefix(1);
        if (rest_.empty()) return std::nullopt;
        std::size_t length = 0;
        while (length < rest_.size() && !is_space(rest_[length])) ++length;
        const std::string_view word = rest_.substr(0, length);
        rest_.remove_prefix(length);
        return word;
    }
    // Like next(), but only if something follows the word, so that it cannot be the beginning of a longer one.
    std::optional<std::string_view> next_terminated() {
        const auto word = next();
        return word && !rest_.empty() ? word : std::nullopt;
    }

private:
    std::string_view rest_;
};

// Digits with an optional decimal part, as in /proc/uptime. Does not depend on the locale.
std::optional<double> parse_decimal(std::string_view text) {
    const std::size_t dot = text.find('.');
    const auto whole = parse_number(text.substr(0, dot));
    if (!whole) return std::nullopt;
    double value = static_cast<double>(*whole);
    if (dot != std::string_view::npos) {
        double weight = 0.1;
        for (const char digit : text.substr(dot + 1)) {
            if (!is_digit(digit)) return std::nullopt;
            value += weight * (digit - '0');
            weight /= 10;
        }
    }
    return value;
}

// "Name:   123 kB" as bytes, if the line has this name.
bool read_kilobytes(std::string_view line, std::string_view name, std::optional<std::uint64_t>& target) {
    if (line.size() <= name.size() || line.substr(0, name.size()) != name || line[name.size()] != ':') return false;
    Words words(line.substr(name.size() + 1));
    const auto number = words.next();
    const auto value = number ? parse_number(*number) : std::nullopt;
    target = value && *value <= most / 1024 ? std::optional(*value * 1024) : std::nullopt;
    return true;
}

// The value of an assignment by the rules of the shell, as os-release(5) demands. No value if a quote is not closed.
std::optional<std::string> parse_shell_value(std::string_view text) {
    std::string value;
    char quote = 0;
    for (std::size_t at = 0; at < text.size(); ++at) {
        const char c = text[at];
        if (quote == 0 && (c == ' ' || c == '\t')) break;
        if (quote == 0 && (c == '"' || c == '\'')) {
            quote = c;
        } else if (c == quote) {
            quote = 0;
        } else if (c == '\\' && quote != '\'' && at + 1 < text.size()) {
            const char next = text[++at];
            const bool special = next == '"' || next == '\\' || next == '$' || next == '`';
            if (quote == '"' && !special) value += '\\';
            value += next;
        } else {
            value += c;
        }
    }
    return quote == 0 ? std::optional(value) : std::nullopt;
}

}  // namespace

std::optional<std::uint64_t> parse_number(std::string_view text) {
    if (text.empty()) return std::nullopt;
    std::uint64_t value = 0;
    for (const char c : text) {
        if (!is_digit(c)) return std::nullopt;
        const auto digit = static_cast<std::uint64_t>(c - '0');
        if (value > (most - digit) / 10) return std::nullopt;
        value = value * 10 + digit;
    }
    return value;
}

ProcessorTable parse_processors(std::string_view stat) {
    ProcessorTable table;
    for_each_complete_line(stat, [&](std::string_view line) {
        if (line.substr(0, 3) != "cpu") return;
        Words words(line);
        const std::string_view label = words.next()->substr(3);
        const auto core = parse_number(label);
        if (!label.empty() && (!core || *core > 1'000'000)) return;

        ProcessorTimes times;
        std::size_t known = 0;
        while (known < times.ticks.size()) {
            const auto word = words.next();
            if (!word) break;
            const auto value = parse_number(*word);
            if (!value) return;  // one wrong number makes the share of all others wrong
            times.ticks[known++] = *value;
        }
        if (known <= ProcessorTimes::idle) return;  // every kernel has at least these four
        if (label.empty()) {
            table.total = times;
        } else {
            table.cores[static_cast<int>(*core)] = times;
        }
    });
    return table;
}

MemoryNumbers parse_memory(std::string_view meminfo) {
    MemoryNumbers memory;
    std::optional<std::uint64_t> free;
    std::optional<std::uint64_t> buffers;
    std::optional<std::uint64_t> cached;
    std::optional<std::uint64_t> reclaimable;
    std::optional<std::uint64_t> shared;
    for_each_complete_line(meminfo, [&](std::string_view line) {
        read_kilobytes(line, "MemTotal", memory.total) || read_kilobytes(line, "MemAvailable", memory.available) ||
            read_kilobytes(line, "SwapTotal", memory.swap_total) || read_kilobytes(line, "SwapFree", memory.swap_free) ||
            read_kilobytes(line, "MemFree", free) || read_kilobytes(line, "Buffers", buffers) ||
            read_kilobytes(line, "Cached", cached) || read_kilobytes(line, "SReclaimable", reclaimable) ||
            read_kilobytes(line, "Shmem", shared);
    });
    if (!memory.available && free) {
        // Kernels before 3.14: what programs could get is estimated. Shared memory is counted as cache by the kernel,
        // but it cannot be given up.
        std::uint64_t estimate = *free;
        for (const auto& part : {buffers, cached, reclaimable}) {
            const std::uint64_t bytes = part.value_or(0);
            estimate = bytes > most - estimate ? most : estimate + bytes;
        }
        memory.available = estimate - std::min(estimate, shared.value_or(0));
    }
    return memory;
}

std::optional<double> parse_uptime(std::string_view uptime) {
    const auto word = Words(uptime).next_terminated();
    return word ? parse_decimal(*word) : std::nullopt;
}

std::optional<std::array<double, 3>> parse_load(std::string_view loadavg) {
    Words words(loadavg);
    std::array<double, 3> load{};
    for (double& average : load) {
        const auto word = words.next_terminated();
        const auto value = word ? parse_decimal(*word) : std::nullopt;
        if (!value) return std::nullopt;
        average = *value;
    }
    return load;
}

ProcessStat parse_process_stat(std::string_view stat) {
    ProcessStat process;
    // The name stands in parentheses and may contain anything, also parentheses. No field after it contains one.
    const std::size_t open = stat.find('(');
    const std::size_t close = stat.rfind(')');
    if (open == std::string_view::npos || close == std::string_view::npos || close < open) return process;
    process.name = stat.substr(open + 1, close - open - 1);

    Words words(stat.substr(close + 1));
    const auto state = words.next_terminated();
    if (!state || state->size() != 1) return process;
    process.state = state->front();

    // The numbers are those of proc(5): the state is field 3.
    constexpr int last_needed = 24;
    for (int field = 4; field <= last_needed; ++field) {
        const auto word = words.next_terminated();
        if (!word) break;
        switch (field) {
            case 4: process.parent = parse_number(*word); break;
            case 14: process.user_ticks = parse_number(*word); break;
            case 15: process.system_ticks = parse_number(*word); break;
            case 22: process.start_ticks = parse_number(*word); break;
            case 24: process.resident_pages = parse_number(*word); break;
            default: break;
        }
    }
    return process;
}

ProcessStatus parse_process_status(std::string_view status) {
    ProcessStatus result;
    for_each_complete_line(status, [&](std::string_view line) {
        if (line.substr(0, 4) == "Uid:") {
            // Real, effective, saved and file system user.
            Words words(line.substr(4));
            words.next();
            const auto effective = words.next();
            const auto number = effective ? parse_number(*effective) : std::nullopt;
            if (number && *number <= std::numeric_limits<std::uint32_t>::max()) {
                result.effective_user = static_cast<std::uint32_t>(*number);
            }
        } else {
            read_kilobytes(line, "VmRSS", result.resident_bytes);
        }
    });
    return result;
}

std::vector<std::string> parse_arguments(std::string_view cmdline) {
    std::vector<std::string> arguments;
    for (std::size_t begin = 0; begin < cmdline.size();) {
        const std::size_t end = std::min(cmdline.find('\0', begin), cmdline.size());
        arguments.emplace_back(cmdline.substr(begin, end - begin));
        begin = end + 1;
    }
    const auto is_empty = [](const std::string& argument) { return argument.empty(); };
    if (std::all_of(arguments.begin(), arguments.end(), is_empty)) return {};
    // Servers write a title such as "sshd: anna [priv]" into the place of their arguments and fill the rest with zeros.
    const bool is_title = arguments.size() > 1 && arguments.front().find(' ') != std::string::npos &&
                          std::all_of(arguments.begin() + 1, arguments.end(), is_empty);
    if (is_title) arguments.resize(1);
    return arguments;
}

std::string parse_system_name(std::string_view os_release) {
    std::string pretty;
    std::string name;
    std::string version;
    const auto read_line = [&](std::string_view line) {
        while (!line.empty() && (line.front() == ' ' || line.front() == '\t')) line.remove_prefix(1);
        const std::size_t equals = line.find('=');
        if (line.empty() || line.front() == '#' || equals == std::string_view::npos) return;
        const std::string_view key = line.substr(0, equals);
        std::string* const target =
            key == "PRETTY_NAME" ? &pretty : key == "NAME" ? &name : key == "VERSION" ? &version : nullptr;
        if (!target) return;
        if (const auto value = parse_shell_value(line.substr(equals + 1))) *target = *value;
    };
    // This file is written by people, and the last line may lack its end.
    for_each_complete_line(std::string(os_release) + "\n", read_line);

    if (!pretty.empty()) return pretty;
    if (name.empty()) return "Linux";
    return version.empty() ? name : name + " " + version;
}

std::map<std::uint32_t, std::string> parse_users(std::string_view passwd) {
    std::map<std::uint32_t, std::string> users;
    for_each_complete_line(passwd, [&](std::string_view line) {
        // name:password:number:group:comment:directory:shell. Every field but the name may be empty.
        const std::size_t first = line.find(':');
        const std::size_t second = first == std::string_view::npos ? first : line.find(':', first + 1);
        const std::size_t third = second == std::string_view::npos ? second : line.find(':', second + 1);
        if (first == 0 || third == std::string_view::npos) return;
        const auto number = parse_number(line.substr(second + 1, third - second - 1));
        if (!number || *number > std::numeric_limits<std::uint32_t>::max()) return;
        users.emplace(static_cast<std::uint32_t>(*number), line.substr(0, first));  // the first entry counts
    });
    return users;
}

std::optional<std::string> parse_cgroup_path(std::string_view cgroup) {
    std::optional<std::string> path;
    for_each_complete_line(cgroup, [&](std::string_view line) {
        if (line.substr(0, 4) == "0::/") path = line.substr(3);
    });
    return path;
}

std::optional<double> parse_core_limit(std::string_view cpu_max) {
    Words words(cpu_max);
    const auto quota = words.next();
    const auto period = words.next_terminated();
    if (!quota || !period) return std::nullopt;
    const auto quota_value = parse_number(*quota);
    const auto period_value = parse_number(*period);
    if (!quota_value || !period_value || *period_value == 0) return std::nullopt;
    return static_cast<double>(*quota_value) / static_cast<double>(*period_value);
}

std::optional<std::uint64_t> parse_byte_count(std::string_view content) {
    const auto word = Words(content).next_terminated();
    return word ? parse_number(*word) : std::nullopt;
}

}  // namespace proc
