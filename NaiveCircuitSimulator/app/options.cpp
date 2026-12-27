#include "options.hpp"

#include <charconv>
#include <string_view>

namespace app {

const char* const usage_text =
    "Usage: nodewise [options] FILE\n"
    "Calculates the electric circuit described in the netlist FILE; '-' means standard input.\n"
    "\n"
    "  --check               read and check the circuit without calculating anything\n"
    "  --op                  operating point, in addition to the analyses in the file\n"
    "  --format FORMAT       text (default), csv or json\n"
    "  -o, --output FILE     write the results to FILE, which appears only after success\n"
    "  --precision N         significant digits, 3 to 17 (default 6)\n"
    "  --max-nodes N         refuse circuits with more nodes (default 5000)\n"
    "  --max-parts N         refuse circuits with more parts (default 100000)\n"
    "  --max-line N          refuse lines with more bytes (default 1048576)\n"
    "  --max-rows N          refuse analyses with more rows of output (default 10000000)\n"
    "  --quiet               do not print warnings\n"
    "  --help, --version\n"
    "\n"
    "A file without .op, .dc, .ac and .tran gets an operating point.\n"
    "Exit codes: 0 success, 1 the circuit has no solution, 2 wrong usage, 3 error in the netlist,\n"
    "            4 input or output failure\n";

namespace {

std::string quoted(const std::string& word) { return "'" + word.substr(0, 100) + "'"; }

std::uint64_t parse_count(const std::string& name, const std::string& text, std::uint64_t least, std::uint64_t most) {
    std::uint64_t value = 0;
    const std::from_chars_result read = std::from_chars(text.data(), text.data() + text.size(), value);
    if (read.ec != std::errc() || read.ptr != text.data() + text.size() || value < least || value > most)
        throw UsageError(name + " expects a whole number from " + std::to_string(least) + " to " + std::to_string(most) +
                         ", got " + quoted(text));
    return value;
}

void apply(Options& options, const std::string& name, const std::string& value) {
    constexpr std::uint64_t large = 1'000'000'000'000;
    if (name == "--format") {
        if (value == "text") options.format = Format::text;
        else if (value == "csv") options.format = Format::csv;
        else if (value == "json") options.format = Format::json;
        else throw UsageError("--format expects text, csv or json, got " + quoted(value));
    } else if (name == "--output") {
        if (value.empty()) throw UsageError("--output expects the name of a file");
        options.output = value;
    } else if (name == "--precision") {
        options.precision = static_cast<int>(parse_count(name, value, 3, 17));
    } else if (name == "--max-nodes") {
        options.read_limits.nodes = parse_count(name, value, 1, 1'000'000);
    } else if (name == "--max-parts") {
        options.read_limits.parts = parse_count(name, value, 1, 10'000'000);
    } else if (name == "--max-line") {
        options.read_limits.line = parse_count(name, value, 1, large);
    } else {
        options.run_limits.rows = parse_count(name, value, 1, large);
    }
}

bool takes_value(std::string_view name) {
    for (const std::string_view known :
         {"--format", "--output", "--precision", "--max-nodes", "--max-parts", "--max-line", "--max-rows"}) {
        if (name == known) return true;
    }
    return false;
}

}  // namespace

Options parse_options(const std::vector<std::string>& arguments) {
    Options options;
    std::vector<std::string> files;
    bool only_files = false;
    for (std::size_t i = 0; i < arguments.size(); ++i) {
        const std::string& argument = arguments[i];
        if (only_files || argument.size() < 2 || argument[0] != '-') {
            files.push_back(argument);
            continue;
        }
        if (argument == "--") {
            only_files = true;
            continue;
        }
        const std::size_t equals = argument.find('=');
        std::string name = argument.substr(0, equals);
        if (name == "-o") name = "--output";
        if (name == "-h") name = "--help";
        if (takes_value(name)) {
            if (equals != std::string::npos) {
                apply(options, name, argument.substr(equals + 1));
            } else {
                if (i + 1 == arguments.size()) throw UsageError(name + " expects a value");
                apply(options, name, arguments[++i]);
            }
            continue;
        }
        if (name == "--check") options.task = Task::check;
        else if (name == "--op") options.operating_point = true;
        else if (name == "--quiet") options.quiet = true;
        else if (name == "--help" || name == "--version") {
            options.task = name == "--help" ? Task::help : Task::version;
            return options;
        } else throw UsageError("unknown option " + quoted(name));
        if (equals != std::string::npos) throw UsageError(name + " takes no value");
    }
    if (files.empty()) throw UsageError("missing argument: the netlist file");
    if (files.size() > 1) throw UsageError("only one netlist file is possible, got also " + quoted(files[1]));
    if (files[0].empty()) throw UsageError("the name of the netlist file is empty");
    options.input = files[0];
    return options;
}

}  // namespace app
