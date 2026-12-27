#include "options.hpp"

#include <functional>
#include <string_view>

#include "proc/formats.hpp"
#include "term/text.hpp"

namespace app {
namespace {

// Decimal digits with an optional fraction; independent of the locale.
std::optional<double> parse_seconds(std::string_view text) {
    const std::size_t dot = text.find('.');
    const std::string_view whole = text.substr(0, dot);
    const std::string_view fraction = dot == std::string_view::npos ? std::string_view() : text.substr(dot + 1);
    if (whole.empty() && fraction.empty()) return std::nullopt;
    if (whole.size() > 9 || fraction.size() > 9) return std::nullopt;
    const auto whole_value = whole.empty() ? 0 : proc::parse_number(whole);
    const auto fraction_value = fraction.empty() ? 0 : proc::parse_number(fraction);
    if (!whole_value || !fraction_value) return std::nullopt;
    double weight = 1;
    for (std::size_t digit = 0; digit < fraction.size(); ++digit) weight *= 10;
    return static_cast<double>(*whole_value) + static_cast<double>(*fraction_value) / weight;
}

struct Definition {
    char letter;  // 0: only the long name
    std::string_view name;
    bool takes_value;
    std::function<bool(Options&, const std::string&)> apply;  // false if the value is not acceptable
    std::string_view expected;
};

const std::vector<Definition>& definitions() {
    static const std::vector<Definition> all = {
        {'d', "interval", true,
         [](Options& o, const std::string& value) {
             const auto seconds = parse_seconds(value);
             if (!seconds || *seconds < shortest_interval || *seconds > longest_interval) return false;
             o.interval = *seconds;
             o.interval_given = true;
             return true;
         },
         "seconds from 0.1 to 3600"},
        {'s', "sort", true,
         [](Options& o, const std::string& value) {
             const auto order = model::parse_order(value);
             if (order) o.order = *order;
             return order.has_value();
         },
         "cpu, mem, time, age, pid, user or command, with a leading - to reverse the order"},
        {'u', "user", true,
         [](Options& o, const std::string& value) {
             o.user = value;
             return !value.empty();
         },
         "a user name or number"},
        {'f', "filter", true,
         [](Options& o, const std::string& value) {
             o.filter = value;
             return true;
         },
         "a text"},
        {'n', "lines", true,
         [](Options& o, const std::string& value) {
             const auto lines = proc::parse_number(value);
             if (lines) o.lines = static_cast<std::size_t>(*lines);
             return lines.has_value();
         },
         "a number of processes, 0 for all"},
        {0, "count", true,
         [](Options& o, const std::string& value) {
             const auto count = proc::parse_number(value);
             if (!count || *count == 0) return false;
             o.count = static_cast<unsigned long>(*count);
             return true;
         },
         "a number from 1 on"},
        {0, "proc", true,
         [](Options& o, const std::string& value) {
             o.proc = value;
             // "/proc/" is what a shell makes of it when it completes the name.
             while (o.proc.size() > 1 && o.proc.back() == '/') o.proc.pop_back();
             return !value.empty();
         },
         "a directory"},
        {0, "etc", true,
         [](Options& o, const std::string& value) {
             o.etc = value;
             return !value.empty();
         },
         "a directory"},
        {0, "cgroup", true,
         [](Options& o, const std::string& value) {
             o.cgroup = value;
             return !value.empty();
         },
         "a directory"},
        {0, "once", false,
         [](Options& o, const std::string&) {
             if (o.output == Output::automatic) o.output = Output::text;
             return true;
         },
         {}},
        {0, "json", false, [](Options& o, const std::string&) { o.output = Output::json; return true; }, {}},
        {0, "per-core", false, [](Options& o, const std::string&) { return o.per_core = true; }, {}},
        {0, "irix", false, [](Options& o, const std::string&) { return !(o.relative_to_computer = false); }, {}},
        {0, "solaris", false, [](Options& o, const std::string&) { return o.relative_to_computer = true; }, {}},
        {0, "ascii", false, [](Options& o, const std::string&) { return o.ascii = true; }, {}},
        {0, "no-color", false, [](Options& o, const std::string&) { return o.no_color = true; }, {}},
        {'h', "help", false, [](Options& o, const std::string&) { return o.help = true; }, {}},
        {0, "version", false, [](Options& o, const std::string&) { return o.version = true; }, {}},
    };
    return all;
}

}  // namespace

ParsedOptions parse_options(const std::vector<std::string>& arguments) {
    ParsedOptions result;
    const auto fail = [&](const std::string& message) {
        result.error = term::visible(message);
        return result;
    };

    for (std::size_t index = 0; index < arguments.size(); ++index) {
        const std::string& argument = arguments[index];
        const bool is_long = argument.compare(0, 2, "--") == 0;
        std::string written;                // the option as the user knows it, for messages
        std::optional<std::string> value;  // given in the same argument
        const Definition* found = nullptr;
        if (is_long && argument.size() > 2) {
            const std::size_t equals = argument.find('=');
            written = argument.substr(0, equals);
            if (equals != std::string::npos) value = argument.substr(equals + 1);
            for (const Definition& definition : definitions()) {
                if (written.compare(2, std::string::npos, definition.name) == 0) found = &definition;
            }
        } else if (!is_long && argument.size() > 1 && argument[0] == '-') {
            written = argument.substr(0, 2);
            if (argument.size() > 2) value = argument.substr(2);
            for (const Definition& definition : definitions()) {
                if (definition.letter != 0 && definition.letter == argument[1]) found = &definition;
            }
        } else {
            return fail("unexpected argument \"" + argument + "\"");
        }

        if (!found) return fail("unknown option " + (is_long ? written : argument));
        if (!found->takes_value && value) return fail("option " + written + " takes no value");
        if (found->takes_value && !value) {
            if (index + 1 == arguments.size()) {
                return fail("option " + written + " needs " + std::string(found->expected));
            }
            value = arguments[++index];
        }
        if (!found->apply(result.options, value.value_or(std::string()))) {
            return fail("\"" + *value + "\" is not possible for " + written + ", expected: " + std::string(found->expected));
        }
    }
    return result;
}

std::string help_text() {
    return R"(Usage: monitor [OPTIONS]

Shows how busy this computer is and which processes are responsible. Without options the picture fills the terminal and
is renewed every second; press h there for the keys and q to end.

  -d, --interval SECONDS  time between two pictures, 0.1 to 3600 (1)
  -s, --sort COLUMN       cpu, mem, time, age, pid, user or command (mem); -COLUMN reverses the order
  -u, --user NAME         only processes of this user, by name or number
  -f, --filter TEXT       only processes whose command contains the text, upper and lower case are the same
  -n, --lines N           highest number of processes in text output, 0 for all (10; with --json all)
      --once              write one picture as text and end
      --json              write one picture as JSON and end
      --count N           end after N pictures; text and JSON are written N times
      --per-core          one bar per core
      --irix              CPU% of a process relative to one core, which is the default
      --solaris           CPU% of a process relative to the whole computer
      --ascii             frames and bars only from ASCII characters
      --no-color          no colours, as if the variable NO_COLOR were set
      --proc DIR          read DIR instead of /proc
      --etc DIR           read os-release and passwd in DIR instead of /etc
      --cgroup DIR        read the limits of a container in DIR instead of /sys/fs/cgroup
  -h, --help              show this text
      --version           show the version

Status: 0 after a normal end, 1 if /proc cannot be read or the output fails, 2 after wrong use.
)";
}

}  // namespace app
