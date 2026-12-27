#include "options.hpp"

#include <algorithm>
#include <string_view>

#include "hailstone/number_text.hpp"

namespace app {

const char* const usage_text =
    "Usage: hailstone seq N [options]         print the sequence that starts at N\n"
    "       hailstone info N... [options]     one summary per number\n"
    "       hailstone scan FROM TO [options]  search a range for record holders\n"
    "       hailstone random D [options]      sequence of a random number with D digits\n"
    "       hailstone s N | g D               short forms of seq and random\n"
    "\n"
    "Numbers: 27, 1_000_000, 0x1b, 2^127-1, 10^50+1\n"
    "\n"
    "All commands\n"
    "  --format text|csv|json|jsonl  output format (default text)\n"
    "  -o, --output FILE             write to FILE instead of standard output\n"
    "  --max-steps K                 stop after K steps (default 10000000, 0: no limit)\n"
    "  --max-digits K                stop at values with more than K digits (default 100000, 0: no limit)\n"
    "  --shortcut                    count 3n+1 and the halving after it as one step\n"
    "  --quiet                       no notes on standard error\n"
    "seq and random\n"
    "  --summary                     only the summary\n"
    "  --head K, --tail K            only the first, the last K values\n"
    "  --seed S                      random: choose the number by S, 0 to 2^64-1\n"
    "info\n"
    "  --stdin                       read numbers from standard input, one per line\n"
    "scan\n"
    "  --records steps|peak|both     which records to list (default both)\n"
    "  --top K                       also list the K starts with most steps, 1 to 10000\n"
    "  --threads K                   1 to 256 (default: number of processors)\n"
    "  --table-mib K                 memory limit for lookup tables, 1 to 4096 MiB (default 64)\n"
    "  --progress                    show progress on standard error\n"
    "\n"
    "  --help, --version\n"
    "\n"
    "Exit codes: 0 complete, 1 internal error, 2 wrong usage or number, 3 stopped by a limit or Ctrl-C,\n"
    "            4 input or output failure\n";

namespace {

constexpr unsigned bit(Command command) { return 1U << static_cast<unsigned>(command); }
constexpr unsigned everywhere =
    bit(Command::sequence) | bit(Command::info) | bit(Command::scan) | bit(Command::random);
constexpr unsigned listings = bit(Command::sequence) | bit(Command::random);

struct OptionRule {
    std::string_view name;
    bool takes_value;
    unsigned commands;
};

constexpr OptionRule rules[] = {
    {"--format", true, everywhere},
    {"--output", true, everywhere},
    {"--max-steps", true, everywhere},
    {"--max-digits", true, everywhere},
    {"--shortcut", false, everywhere},
    {"--quiet", false, everywhere},
    {"--summary", false, listings},
    {"--head", true, listings},
    {"--tail", true, listings},
    {"--stdin", false, bit(Command::info)},
    {"--records", true, bit(Command::scan)},
    {"--top", true, bit(Command::scan)},
    {"--threads", true, bit(Command::scan)},
    {"--table-mib", true, bit(Command::scan)},
    {"--progress", false, bit(Command::scan)},
    {"--seed", true, bit(Command::random)},
};

Command parse_command(const std::string& word) {
    if (word == "seq" || word == "s") return Command::sequence;
    if (word == "random" || word == "g") return Command::random;
    if (word == "info") return Command::info;
    if (word == "scan") return Command::scan;
    throw UsageError("unknown command " + hailstone::quoted(word) + "; expected seq, info, scan or random");
}

// "-5" and "-0x5" are (refused) numbers and not misspelled options.
bool is_option(const std::string& argument) {
    if (argument.size() < 2 || argument[0] != '-') return false;
    const char second = argument[1];
    return !(second >= '0' && second <= '9') && second != '.' && second != ' ';
}

void apply(Options& options, std::string_view name, const std::string& value) {
    constexpr std::uint64_t any_count = INT64_MAX;
    const auto count = [&](std::uint64_t least, std::uint64_t most) {
        return hailstone::parse_count(value, least, most, name);
    };
    const auto choice = [&](std::initializer_list<const char*> words) {
        std::size_t index = 0;
        std::string expected;
        for (const char* word : words) {
            if (value == word) return index;
            expected += (index++ == 0 ? "" : ", ") + std::string(word);
        }
        throw UsageError(std::string(name) + " expects one of " + expected + ", got " + hailstone::quoted(value));
    };

    if (name == "--format") {
        options.format = static_cast<Format>(choice({"text", "csv", "json", "jsonl"}));
    } else if (name == "--output") {
        if (value.empty()) throw UsageError("--output expects a file name");
        options.output = value;
    } else if (name == "--max-steps") {
        options.limits.max_steps = count(0, any_count);
    } else if (name == "--max-digits") {
        options.limits.max_digits = count(0, any_count);
    } else if (name == "--shortcut") {
        options.rule = hailstone::Rule::shortcut;
    } else if (name == "--quiet") {
        options.quiet = true;
    } else if (name == "--summary") {
        options.summary_only = true;
    } else if (name == "--head") {
        options.head = count(0, any_count);
    } else if (name == "--tail") {
        options.tail = count(0, 10'000'000);
    } else if (name == "--stdin") {
        options.from_stdin = true;
    } else if (name == "--records") {
        const std::size_t kind = choice({"steps", "peak", "both"});
        options.steps_records = kind != 1;
        options.peak_records = kind != 0;
    } else if (name == "--top") {
        options.top = count(1, hailstone::max_scan_top);
    } else if (name == "--threads") {
        options.threads = count(1, hailstone::max_scan_threads);
    } else if (name == "--table-mib") {
        options.table_mib = count(1, 4096);
    } else if (name == "--progress") {
        options.progress = true;
    } else if (name == "--seed") {
        options.seed = count(0, UINT64_MAX);
    }
}

void check_operands(const Options& options) {
    const std::size_t given = options.operands.size();
    const auto expect = [&](std::size_t wanted, const char* what) {
        if (given < wanted) throw UsageError(std::string("missing argument: ") + what);
        if (given > wanted) throw UsageError("unexpected argument " + hailstone::quoted(options.operands[wanted]));
    };
    switch (options.command) {
        case Command::sequence: return expect(1, "seq needs a number");
        case Command::random: return expect(1, "random needs a number of digits");
        case Command::scan: return expect(2, "scan needs the first and the last number of the range");
        case Command::info:
            if (given == 0 && !options.from_stdin) throw UsageError("missing argument: info needs a number or --stdin");
            return;
        default: return;
    }
}

}  // namespace

Options parse_options(const std::vector<std::string>& arguments) {
    Options options;
    for (const std::string& argument : arguments) {
        if (argument == "--") break;
        if (argument == "--help" || argument == "-h") return options;
        if (argument == "--version") {
            options.command = Command::version;
            return options;
        }
    }
    if (arguments.empty()) throw UsageError("missing command");
    options.command = parse_command(arguments[0]);

    bool only_operands = false;
    for (std::size_t i = 1; i < arguments.size(); ++i) {
        const std::string& argument = arguments[i];
        if (only_operands || !is_option(argument)) {
            options.operands.push_back(argument);
            continue;
        }
        if (argument == "--") {
            only_operands = true;
            continue;
        }
        const std::size_t equals = argument.find('=');
        std::string name = argument.substr(0, equals);
        if (name == "-o") name = "--output";
        const auto* rule = std::find_if(std::begin(rules), std::end(rules), [&](const OptionRule& r) { return r.name == name; });
        if (rule == std::end(rules)) throw UsageError("unknown option " + hailstone::quoted(name));
        if ((rule->commands & bit(options.command)) == 0)
            throw UsageError(name + " does not apply to " + arguments[0]);
        std::string value;
        if (!rule->takes_value) {
            if (equals != std::string::npos) throw UsageError(name + " takes no value");
        } else if (equals != std::string::npos) {
            value = argument.substr(equals + 1);
        } else {
            if (i + 1 == arguments.size()) throw UsageError(name + " expects a value");
            value = arguments[++i];
        }
        apply(options, rule->name, value);
    }
    check_operands(options);
    return options;
}

}  // namespace app
