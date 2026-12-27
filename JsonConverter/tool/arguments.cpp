#include "arguments.hpp"

#include <algorithm>
#include <charconv>
#include <limits>
#include <system_error>

namespace jsonconv {

namespace {

using jsonconverter::Layout;
using jsonconverter::printable;
using jsonconverter::RepeatedNames;

// What a command, or a format, can be told. An option belongs to one of these groups.
enum Group : unsigned {
    reading = 1U << 0U,
    indentation = 1U << 1U,
    notation = 1U << 2U,
    output = 1U << 3U,
    raw = 1U << 4U,
    text_value = 1U << 5U,
    conversion = 1U << 6U,
};

struct Command {
    std::string_view name;
    unsigned groups;
    std::size_t least_operands;
    std::size_t most_operands;
};

constexpr std::size_t any_number = std::numeric_limits<std::size_t>::max();

constexpr Command commands[] = {
    {"check", reading, 0, any_number},
    {"format", reading | indentation | notation | output, 0, 1},
    {"compact", reading | notation | output, 0, 1},
    {"get", reading | indentation | notation | output | raw, 1, 2},
    {"set", reading | indentation | notation | output | text_value, 2, 3},
    {"remove", reading | indentation | notation | output, 1, 2},
    {"convert", reading | indentation | notation | output | conversion, 0, 1},
    {"equal", reading, 2, 2},
};

std::size_t number(std::string_view option, std::string_view text, std::size_t largest) {
    std::size_t result = 0;
    const char* const end = text.data() + text.size();
    const std::from_chars_result parsed = std::from_chars(text.data(), end, result);
    if (parsed.ec != std::errc() || parsed.ptr != end || result > largest) {
        std::string message = std::string(option) + " needs a whole number";
        if (largest != any_number) {
            message += " from 0 to " + std::to_string(largest);
        }
        throw UsageError(message + ", not \"" + printable(text, 40) + "\"");
    }
    return result;
}

Format format(std::string_view option, std::string_view text) {
    if (text == "json") {
        return Format::json;
    }
    if (text == "jsonl") {
        return Format::json_lines;
    }
    if (text == "csv") {
        return Format::csv;
    }
    throw UsageError(std::string(option) + " needs json, jsonl or csv, not \"" + printable(text, 40) + "\"");
}

RepeatedNames repeated_names(std::string_view text) {
    if (text == "last") {
        return RepeatedNames::use_last;
    }
    if (text == "first") {
        return RepeatedNames::use_first;
    }
    if (text == "error") {
        return RepeatedNames::refuse;
    }
    throw UsageError("--repeated-keys needs last, first or error, not \"" + printable(text, 40) + "\"");
}

struct Option {
    std::string_view name;
    unsigned group;
    bool has_value;
    void (*apply)(Arguments& arguments, std::string_view value);
};

constexpr std::size_t widest_indentation = 100;

const Option options[] = {
    {"--max-depth", reading, true,
     [](Arguments& a, std::string_view value) { a.reading.max_depth = number("--max-depth", value, any_number); }},
    {"--repeated-keys", reading, true,
     [](Arguments& a, std::string_view value) { a.reading.repeated_names = repeated_names(value); }},
    {"--exact-integers", reading, false,
     [](Arguments& a, std::string_view) { a.reading.huge_integers = jsonconverter::HugeIntegers::refuse; }},
    {"--comments", reading, false, [](Arguments& a, std::string_view) { a.reading.allow_comments = true; }},
    {"--trailing-commas", reading, false, [](Arguments& a, std::string_view) { a.reading.allow_trailing_commas = true; }},
    {"--lone-surrogates", reading, false,
     [](Arguments& a, std::string_view) { a.reading.replace_lone_surrogates = true; }},

    {"--indent", indentation, true,
     [](Arguments& a, std::string_view value) {
         a.writing.layout = Layout::spaces;
         a.writing.indent_width = static_cast<unsigned>(number("--indent", value, widest_indentation));
     }},
    {"--tab", indentation, false, [](Arguments& a, std::string_view) { a.writing.layout = Layout::tabs; }},
    {"--one-line", indentation, true,
     [](Arguments& a, std::string_view value) { a.writing.one_line_width = number("--one-line", value, any_number); }},

    {"--sort-keys", notation, false, [](Arguments& a, std::string_view) { a.writing.sort_names = true; }},
    {"--ascii", notation, false, [](Arguments& a, std::string_view) { a.writing.ascii_only = true; }},
    {"--html", notation, false, [](Arguments& a, std::string_view) { a.writing.escape_for_html = true; }},

    {"-o", output, true, [](Arguments& a, std::string_view value) { a.output = std::string(value); }},
    {"--output", output, true, [](Arguments& a, std::string_view value) { a.output = std::string(value); }},
    {"--in-place", output, false, [](Arguments& a, std::string_view) { a.in_place = true; }},

    {"--raw", raw, false, [](Arguments& a, std::string_view) { a.raw = true; }},
    {"--string", text_value, false, [](Arguments& a, std::string_view) { a.value_is_text = true; }},

    {"--from", conversion, true, [](Arguments& a, std::string_view value) { a.from = format("--from", value); }},
    {"--to", conversion, true, [](Arguments& a, std::string_view value) { a.to = format("--to", value); }},
    {"--numbers", conversion, false, [](Arguments& a, std::string_view) { a.numbers = true; }},
};

const Command& find_command(const std::string& name) {
    const auto* const found = std::find_if(std::begin(commands), std::end(commands),
                                           [&name](const Command& command) { return command.name == name; });
    if (found == std::end(commands)) {
        throw UsageError("unknown command \"" + printable(name, 40) + "\"");
    }
    return *found;
}

// The options for writing that have no effect on the format. To accept them would let somebody
// believe that, for example, a table with other characters in it is ASCII.
unsigned groups_without_effect(Format format) {
    switch (format) {
        case Format::json: break;
        case Format::json_lines: return indentation;
        case Format::csv: return indentation | notation;
    }
    return 0;
}

void check(const Arguments& arguments, const Command& command, const std::vector<const Option*>& used) {
    if (arguments.operands.size() < command.least_operands) {
        throw UsageError(arguments.command + ": something is missing after the command");
    }
    if (arguments.operands.size() > command.most_operands) {
        throw UsageError(arguments.command + ": unexpected argument \"" +
                         printable(arguments.operands[command.most_operands], 40) + "\"");
    }
    if (command.name == "convert" && (!arguments.from || !arguments.to)) {
        throw UsageError("convert: --from and --to are needed");
    }
    if (arguments.numbers && arguments.from != Format::csv) {
        throw UsageError("convert: --numbers goes with --from csv");
    }
    for (const Option* const option : used) {
        if (arguments.to && (option->group & groups_without_effect(*arguments.to)) != 0) {
            throw UsageError("convert: " + std::string(option->name) + " has no effect with --to " +
                             (arguments.to == Format::csv ? "csv" : "jsonl"));
        }
    }
    if (arguments.in_place && arguments.output) {
        throw UsageError(arguments.command + ": --in-place and --output exclude each other");
    }
    const bool names_file = arguments.operands.size() == command.most_operands && arguments.operands.back() != "-";
    if (arguments.in_place && !names_file) {
        throw UsageError(arguments.command + ": --in-place needs a file");
    }
    if (command.name == "equal" && arguments.operands[0] == "-" && arguments.operands[1] == "-") {
        throw UsageError("equal: only one of the files can be standard input");
    }
}

}  // namespace

Arguments parse_arguments(const std::vector<std::string>& words) {
    Arguments arguments;
    arguments.writing.layout = Layout::spaces;
    // The nesting was limited while reading.
    arguments.writing.max_depth = jsonconverter::WriteOptions::no_limit;

    const Command* command = nullptr;
    std::vector<const Option*> used;
    bool options_ended = false;
    for (std::size_t index = 0; index < words.size(); ++index) {
        const std::string& word = words[index];
        if (options_ended || word.size() < 2 || word.front() != '-') {
            if (command != nullptr) {
                arguments.operands.push_back(word);
            } else {
                command = &find_command(word);
                arguments.command = word;
            }
            continue;
        }
        if (word == "--") {
            options_ended = true;
            continue;
        }
        if (word == "--help" || word == "-h") {
            arguments.help = true;
            return arguments;
        }
        if (word == "--version") {
            arguments.version = true;
            return arguments;
        }

        // --name value or --name=value
        const std::size_t equals = word.compare(0, 2, "--") == 0 ? word.find('=') : std::string::npos;
        const std::string name = word.substr(0, equals);
        const auto* const option = std::find_if(std::begin(options), std::end(options),
                                                [&name](const Option& known) { return known.name == name; });
        if (option == std::end(options)) {
            throw UsageError("unknown option \"" + printable(name, 40) +
                             "\"; an argument that begins with '-' goes after \"--\"");
        }
        if (command == nullptr) {
            throw UsageError("the command goes in front of the option " + name);
        }
        if ((command->groups & option->group) == 0) {
            throw UsageError(arguments.command + " has no option " + name);
        }
        std::string value;
        if (option->has_value) {
            if (equals != std::string::npos) {
                value = word.substr(equals + 1);
            } else if (++index < words.size()) {
                value = words[index];
            } else {
                throw UsageError(name + " needs a value");
            }
        } else if (equals != std::string::npos) {
            throw UsageError(name + " takes no value");
        }
        option->apply(arguments, value);
        used.push_back(option);
    }

    if (command == nullptr) {
        throw UsageError("no command");
    }
    check(arguments, *command, used);
    return arguments;
}

std::string_view help_text() noexcept {
    return R"(Checks, formats, queries, changes and converts JSON.

Usage: jsonconv COMMAND [OPTION...] [ARGUMENT...]

  check [FILE...]               report files that are not valid JSON
  format [FILE]                 indent the text
  compact [FILE]                remove all white space
  get POINTER [FILE]            print one value
  set POINTER VALUE [FILE]      add or replace a value; VALUE is JSON
  remove POINTER [FILE]         remove a value
  convert --from F --to F [FILE]
                                convert between json, jsonl and csv
  equal FILE1 FILE2             compare the data; print the path of the first difference

Without FILE, or with -, standard input is read. POINTER is a JSON Pointer such as
/users/0/name; "" is the whole document, and "-" as the last part adds to an array.

Reading (all commands; for convert, those that suit the format):
  --max-depth N                 allow N levels of arrays and objects (1000)
  --repeated-keys last|first|error
                                what to do with a key that occurs twice (last)
  --exact-integers              refuse integers that need more than 64 bits
  --comments                    allow // and /* */
  --trailing-commas             allow a comma after the last element
  --lone-surrogates             replace \ud800 to \udfff without a partner by U+FFFD

Writing (not check and equal; for convert, those that suit the format):
  --indent N, --tab             indent by N spaces (2) or by tabs (not compact)
  --one-line N                  keep simple arrays on one line of up to N characters (not compact)
  --sort-keys                   sort the members of all objects
  --ascii                       write other characters as \u escapes
  --html                        also escape <, >, &, U+2028 and U+2029
  -o FILE, --output FILE        write to FILE instead of standard output
  --in-place                    write to the file that was read

Single commands:
  --raw                         get: print a string without quotes and escapes
  --string                      set: VALUE is text, not JSON
  --numbers                     convert --from csv: fields that are JSON numbers become numbers

  --                            the end of the options: jsonconv set -- /offset -5
  --help, --version

Exit status: 0 success; 1 invalid data, value not found, or not equal; 2 wrong use;
3 a file could not be read or written.
)";
}

}  // namespace jsonconv
