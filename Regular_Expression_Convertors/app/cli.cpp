#include "cli.hpp"

#include <fstream>
#include <istream>
#include <iterator>
#include <limits>
#include <new>
#include <optional>
#include <ostream>
#include <sstream>
#include <utility>

#include "regauto/regauto.hpp"

namespace {

using regauto::Automaton;
using regauto::AutomatonKind;
using regauto::ErrorKind;
using regauto::Format;
using regauto::Pattern;

constexpr const char* help_text =
    R"(regauto - regular expressions as finite automata

usage: regauto convert [options] [EXPRESSION]
       regauto match   [options] [EXPRESSION [WORD...]]
       regauto compare [options] [FIRST [SECOND]]

convert   prints the automata of an expression
match     tells which words an expression accepts; without WORD, every line of the input is a word
compare   tells whether two expressions accept the same words, and shows a shortest word if they do not

An expression that is missing or "-" is read from standard input, one line each. An expression always covers the
whole word. Put "--" in front of an expression that begins with "-".

options for all commands
  -s, --syntax NAME       standard (default): | * + ? {m,n} . [a-z] [^a-z] \d \w \s \n \xHH \u{H..}, () = empty word
                          textbook: union | or +, dot for concatenation, star, $ = empty word
  -a, --alphabet SET      symbols that exist, for example a-z0-9 (default: all of Unicode)
  -o, --output FILE       write the result to a file, once it is complete
      --max-states N      states of an automaton (default 100000)
      --max-transitions N transitions of an automaton (default 10000000)
      --max-repeat N      largest number in {m,n} (default 10000)
      --max-size N        size of the expression with repetitions written out (default 1000000)
      --max-memory MIB    memory for the subset construction (default 256)
      --max-line MIB      length of an expression or a word in the input (default 16)

options for convert
  -t, --to KIND           enfa, nfa, dfa, min or all (default: all, with the plain format min)
  -f, --format FORMAT     table (default), dot, json or plain
      --complete          show the dead state of dfa and min

options for match
  -u, --use KIND          automaton to run: enfa, nfa, dfa or min (default)
  -w, --words FILE        read the words from a file, one per line
      --trace             show the states after every symbol

  -h, --help              show this text
      --version           show the version

exit status: 0 success, all words accepted, or equivalent; 1 a word was not accepted, or not equivalent;
2 wrong usage or malformed expression; 3 a limit was reached, or a file could not be read or written
)";

/// Text from the command line for a message. It may contain anything, also commands for the terminal.
std::string shown(const std::string& text) {
    std::string out;
    try {
        for (char32_t symbol : regauto::decode_utf8(text))
            out += symbol == U' ' ? std::string(" ") : regauto::escape_symbol(symbol);
    } catch (const regauto::Error&) {
        out.clear();
        for (char c : text) {
            const auto byte = static_cast<unsigned char>(c);
            if (byte >= 0x80)
                out += std::string("\\x") + "0123456789ABCDEF"[byte >> 4] + "0123456789ABCDEF"[byte & 0xF];
            else
                out += c == ' ' ? std::string(" ") : regauto::escape_symbol(byte);
        }
    }
    return out;
}

/// Ends the program with a message on standard error.
struct Failure {
    int status;
    std::string message;
};

constexpr const char* no_standard_output = "cannot write to standard output";

[[noreturn]] void usage_error(const std::string& message) {
    throw Failure{wrong_input, message + "\nTry \"regauto --help\"."};
}

struct Options {
    std::string command;
    std::vector<std::string> operands;
    regauto::ParseOptions parse;
    std::optional<std::string> output;
    std::optional<std::vector<AutomatonKind>> to;
    Format format = Format::table;
    bool complete = false;
    AutomatonKind use = AutomatonKind::minimal_dfa;
    std::optional<std::string> words;
    bool trace = false;
    std::size_t longest_line = std::size_t{16} << 20;
};

const std::vector<AutomatonKind> all_kinds{AutomatonKind::epsilon_nfa, AutomatonKind::nfa, AutomatonKind::dfa,
                                           AutomatonKind::minimal_dfa};

// ------------------------------------------------------------------------------------------- command line

AutomatonKind read_kind(const std::string& option, const std::string& value) {
    if (value == "enfa") return AutomatonKind::epsilon_nfa;
    if (value == "nfa") return AutomatonKind::nfa;
    if (value == "dfa") return AutomatonKind::dfa;
    if (value == "min") return AutomatonKind::minimal_dfa;
    usage_error(option + ": unknown automaton \"" + shown(value) + "\"");
}

std::size_t read_number(const std::string& option, const std::string& value, std::size_t largest) {
    std::size_t number = 0;
    for (char c : value) {
        if (c < '0' || c > '9') usage_error(option + ": \"" + shown(value) + "\" is not a number");
        const auto digit = static_cast<std::size_t>(c - '0');
        if (number > (largest - digit) / 10) usage_error(option + ": at most " + std::to_string(largest));
        number = number * 10 + digit;
    }
    if (number == 0) usage_error(option + ": a number from 1 is needed");
    return number;
}

regauto::SymbolSet read_alphabet(const std::string& value) {
    try {
        regauto::SymbolSet set = regauto::SymbolSet::parse(value);
        if (set.empty()) usage_error("--alphabet: at least one symbol is needed");
        return set;
    } catch (const regauto::Error& error) {
        throw Failure{wrong_input, "--alphabet: " + describe(error, value)};
    }
}

Options read_command_line(const std::vector<std::string>& arguments) {
    Options options;
    regauto::Limits& limits = options.parse.limits;
    bool only_operands = false;
    std::vector<std::string> convert_only;
    std::vector<std::string> match_only;

    for (std::size_t i = 0; i < arguments.size(); ++i) {
        const std::string& argument = arguments[i];
        if (only_operands || argument.size() < 2 || argument[0] != '-') {
            if (options.command.empty() && !only_operands)
                options.command = argument;
            else
                options.operands.push_back(argument);
            continue;
        }
        if (argument == "--") {
            only_operands = true;
            continue;
        }

        // --name=value, --name value, -n value
        std::string name = argument;
        std::optional<std::string> attached;
        const std::size_t equals = argument.find('=');
        if (argument[1] == '-' && equals != std::string::npos) {
            name = argument.substr(0, equals);
            attached = argument.substr(equals + 1);
        }
        const auto is = [&name](const char* short_name, const char* long_name) {
            return name == long_name || (*short_name != '\0' && name == short_name);
        };
        const auto value = [&]() -> std::string {
            if (attached) return *std::exchange(attached, std::nullopt);
            if (i + 1 == arguments.size()) usage_error(name + ": a value is missing");
            return arguments[++i];
        };
        const auto number = [&](std::size_t largest = std::numeric_limits<std::uint32_t>::max() - 1) {
            return read_number(name, value(), largest);
        };
        const auto mebibytes = [&] { return number(std::numeric_limits<std::size_t>::max() >> 20) << 20; };

        if (is("-s", "--syntax")) {
            const std::string syntax = value();
            if (syntax == "standard")
                options.parse.syntax = regauto::Syntax::standard;
            else if (syntax == "textbook")
                options.parse.syntax = regauto::Syntax::textbook;
            else
                usage_error(name + ": unknown notation \"" + shown(syntax) + "\"");
        } else if (is("-a", "--alphabet")) {
            options.parse.alphabet = read_alphabet(value());
        } else if (is("-o", "--output")) {
            options.output = value();
        } else if (is("", "--max-states")) {
            limits.max_states = number();
        } else if (is("", "--max-transitions")) {
            limits.max_transitions = number();
        } else if (is("", "--max-repeat")) {
            limits.max_repetition = static_cast<std::uint32_t>(number());
        } else if (is("", "--max-size")) {
            limits.max_expression = number();
        } else if (is("", "--max-memory")) {
            limits.max_set_memory = mebibytes();
        } else if (is("", "--max-line")) {
            options.longest_line = mebibytes();
        } else if (is("-t", "--to")) {
            convert_only.push_back(name);
            const std::string kind = value();
            options.to = kind == "all" ? all_kinds : std::vector<AutomatonKind>{read_kind(name, kind)};
        } else if (is("-f", "--format")) {
            convert_only.push_back(name);
            const std::string format = value();
            if (format == "table")
                options.format = Format::table;
            else if (format == "dot")
                options.format = Format::dot;
            else if (format == "json")
                options.format = Format::json;
            else if (format == "plain")
                options.format = Format::plain;
            else
                usage_error(name + ": unknown format \"" + shown(format) + "\"");
        } else if (is("", "--complete")) {
            convert_only.push_back(name);
            options.complete = true;
        } else if (is("-u", "--use")) {
            match_only.push_back(name);
            options.use = read_kind(name, value());
        } else if (is("-w", "--words")) {
            match_only.push_back(name);
            options.words = value();
        } else if (is("", "--trace")) {
            match_only.push_back(name);
            options.trace = true;
        } else {
            usage_error("unknown option \"" + shown(argument) + "\"");
        }
        if (attached) usage_error(name + " does not take a value");
    }

    if (options.command.empty()) usage_error("a command is missing: convert, match or compare");
    const bool convert = options.command == "convert";
    const bool match = options.command == "match";
    if (!convert && !match && options.command != "compare")
        usage_error("unknown command \"" + shown(options.command) + "\"");
    if (!convert && !convert_only.empty()) usage_error(convert_only.front() + " belongs to the command convert");
    if (!match && !match_only.empty()) usage_error(match_only.front() + " belongs to the command match");
    if (convert && options.operands.size() > 1)
        usage_error("convert takes one expression; put it in quotes if it contains spaces");
    if (options.command == "compare" && options.operands.size() > 2) usage_error("compare takes two expressions");
    if (match && options.words && options.operands.size() > 1)
        usage_error("the words come either from --words or from the command line");
    return options;
}

// -------------------------------------------------------------------------------------------------- input

/// Reads a line without its end, LF or CRLF. Returns false if there is none. The line is read in parts, so that input
/// without any line end, such as a device, is refused before it has filled the memory.
bool read_line(std::istream& in, std::string& line, std::size_t longest) {
    line.clear();
    char part[4096];
    for (;;) {
        in.getline(part, sizeof part);
        const auto count = static_cast<std::size_t>(in.gcount());
        if (in.bad()) return false;
        const bool at_end = in.eof();
        const bool goes_on = !at_end && in.fail() && count > 0;
        if (!at_end && in.fail() && count == 0) return false;
        // The line end is counted, but not stored.
        line.append(part, at_end || goes_on ? count : count - 1);
        if (line.size() > longest)
            throw Failure{not_possible, "a line of the input is longer than " + std::to_string(longest >> 20) +
                                            " MiB\nhint: the limit can be raised with --max-line"};
        if (at_end) return !line.empty();
        if (goes_on) {
            in.clear();
            continue;
        }
        if (!line.empty() && line.back() == '\r') line.pop_back();
        return true;
    }
}

class Program {
public:
    Program(Options options, std::istream& in, std::ostream& err, bool terminal)
        : options_(std::move(options)), in_(in), err_(err), terminal_(terminal) {}

    int run(std::ostream& out) {
        if (options_.command == "convert") return convert(out);
        if (options_.command == "match") return match(out);
        return compare(out);
    }

private:
    int convert(std::ostream& out) {
        std::vector<AutomatonKind> kinds = options_.to.value_or(
            options_.format == Format::plain ? std::vector<AutomatonKind>{AutomatonKind::minimal_dfa} : all_kinds);
        const auto deterministic = [](AutomatonKind kind) {
            return kind == AutomatonKind::dfa || kind == AutomatonKind::minimal_dfa;
        };
        if (kinds.size() == 1 && !deterministic(kinds.front()) && options_.complete)
            usage_error("--complete needs a deterministic automaton: dfa or min");
        if (options_.format == Format::plain && !deterministic(kinds.front()))
            usage_error("the plain format shows deterministic automata only: --to dfa or --to min");

        const std::string text = expression(0, "expression");
        const Pattern pattern = parse(text, "");
        regauto::RenderOptions render;
        render.expression = text;
        render.limits = options_.parse.limits;

        const bool array = options_.format == Format::json && kinds.size() > 1;
        if (array) out << "[\n";
        const Automaton first = to_epsilon_nfa(pattern, render.limits);
        std::optional<Automaton> dfa;
        for (std::size_t i = 0; i < kinds.size(); ++i) {
            const AutomatonKind kind = kinds[i];
            if (deterministic(kind) && !dfa) dfa = determinize(first, render.limits);
            const auto show = [&](const Automaton& automaton) {
                if (i > 0) out << (array ? ",\n" : "\n");
                regauto::render(out, options_.complete && deterministic(kind) ? complete(automaton, render.limits) : automaton,
                                options_.format, render);
            };
            switch (kind) {
            case AutomatonKind::epsilon_nfa: show(first); break;
            case AutomatonKind::nfa: show(remove_epsilon(first, render.limits)); break;
            case AutomatonKind::dfa: show(*dfa); break;
            case AutomatonKind::minimal_dfa: show(minimize(*dfa)); break;
            }
        }
        if (array) out << "]\n";
        return success;
    }

    int match(std::ostream& out) {
        const Pattern pattern = parse(expression(0, "expression"), "");
        const Automaton automaton = regauto::convert(pattern, options_.use, options_.parse.limits);
        const bool from_input = !options_.words && options_.operands.size() < 2;
        std::size_t count = 0;
        bool all_accepted = true;
        const auto check = [&](const std::string& word) {
            ++count;
            all_accepted = check_word(out, automaton, word, count) && all_accepted;
            // An answer is due when no other word is waiting: somebody may want to see it before writing the next one.
            if (from_input && in_.rdbuf()->in_avail() <= 0) out.flush();
            if (!out) throw Failure{not_possible, no_standard_output};
        };
        const auto check_lines = [&](std::istream& lines) {
            for (std::string line; read_line(lines, line, options_.longest_line);) check(line);
        };
        if (options_.words) {
            std::ifstream file(*options_.words, std::ios::binary);
            if (!file) throw Failure{not_possible, "cannot read \"" + shown(*options_.words) + "\""};
            check_lines(file);
            if (file.bad()) throw Failure{not_possible, "cannot read \"" + shown(*options_.words) + "\""};
        } else if (options_.operands.size() > 1) {
            for (std::size_t i = 1; i < options_.operands.size(); ++i) check(options_.operands[i]);
        } else {
            if (terminal_) err_ << "words, one per line: " << std::flush;
            check_lines(in_);
            require_readable_input();
        }
        if (count == 0) throw Failure{wrong_input, "there is no word to match (an empty line is the empty word)"};
        return all_accepted ? success : negative;
    }

    int compare(std::ostream& out) {
        const Pattern first = parse(expression(0, "first expression"), "first expression: ");
        const Pattern second = parse(expression(1, "second expression"), "second expression: ");
        const regauto::Comparison result = regauto::compare(first, second, options_.parse.limits);
        if (result.equivalent) {
            out << "equivalent\n";
            return success;
        }
        out << "not equivalent: " << regauto::quote_word(result.word) << " is accepted only by the "
            << (result.accepted_by == regauto::Comparison::Side::first ? "first" : "second") << " expression\n";
        return negative;
    }

    /// The end of the input and a failure to read look alike to read_line.
    void require_readable_input() const {
        if (in_.bad()) throw Failure{not_possible, "cannot read standard input"};
    }

    /// The operand with this index, or a line of standard input.
    std::string expression(std::size_t index, const std::string& what) {
        if (index < options_.operands.size() && options_.operands[index] != "-") return options_.operands[index];
        if (terminal_) err_ << what << ": " << std::flush;
        std::string line;
        const bool found = read_line(in_, line, options_.longest_line);
        require_readable_input();
        if (!found) throw Failure{wrong_input, "the input ended before the " + what};
        return line;
    }

    Pattern parse(const std::string& text, const std::string& prefix) const {
        try {
            return Pattern(text, options_.parse);
        } catch (const regauto::Error& error) {
            throw Failure{is_limit(error.kind()) ? not_possible : wrong_input,
                          prefix + describe(error, text) + limit_advice(error.kind())};
        }
    }

    bool check_word(std::ostream& out, const Automaton& automaton, const std::string& text, std::size_t number) const {
        std::u32string word;
        try {
            word = regauto::decode_utf8(text);
        } catch (const regauto::Error& error) {
            throw Failure{wrong_input, "word " + std::to_string(number) + ": " + describe(error, text)};
        }

        regauto::Run run(automaton);
        std::string reason;
        std::size_t steps = 0; // symbols with a transition
        for (; steps < word.size() && reason.empty(); ++steps) {
            const std::vector<regauto::StateId> before = run.states();
            const regauto::Verdict verdict = run.step(word[steps]);
            if (verdict == regauto::Verdict::accepted) continue;
            const std::string where = "symbol " + std::to_string(steps + 1) + ", " + regauto::quote_word({&word[steps], 1});
            reason = verdict == regauto::Verdict::outside_alphabet
                         ? where + ", is not in the alphabet"
                         : "stuck at " + where + ": no transition from " + states_text(before);
            break;
        }
        if (reason.empty() && !run.accepting()) reason = "ends in " + states_text(run.states()) + ", not accepting";

        out << (reason.empty() ? "accepted  " : "rejected  ") << shortened(word)
            << (reason.empty() ? "" : "  " + reason) << "\n";
        if (options_.trace) write_trace(out, automaton, {word.data(), steps});
        return reason.empty();
    }

    /// Runs again: the answer stands in front of the trace, and a trace can be too long to be kept until it is known.
    static void write_trace(std::ostream& out, const Automaton& automaton, std::u32string_view word) {
        regauto::Run run(automaton);
        out << "  start " << set_of(run.states()) << "\n";
        for (std::size_t i = 0; i < word.size() && out; ++i) {
            run.step(word[i]);
            out << "  " << regauto::quote_word({&word[i], 1}) << " -> " << set_of(run.states()) << "\n";
        }
    }

    static std::string set_of(const std::vector<regauto::StateId>& states) {
        std::string text = "{";
        for (std::size_t i = 0; i < states.size(); ++i) text += (i == 0 ? "" : ",") + std::to_string(states[i]);
        return text + "}";
    }

    static std::string states_text(const std::vector<regauto::StateId>& states) {
        constexpr std::size_t most = 10;
        std::string text = states.size() == 1 ? "state " : "states ";
        for (std::size_t i = 0; i < states.size() && i < most; ++i)
            text += (i == 0 ? "" : ", ") + std::to_string(states[i]);
        if (states.size() > most) text += " and " + std::to_string(states.size() - most) + " more";
        return text;
    }

    static std::string shortened(const std::u32string& word) {
        constexpr std::size_t most = 60;
        if (word.size() <= most) return regauto::quote_word(word);
        return regauto::quote_word(word.substr(0, most)) + "... (" + std::to_string(word.size()) + " symbols)";
    }

public:
    static std::string limit_advice(ErrorKind kind) {
        switch (kind) {
        case ErrorKind::state_limit: return "\nhint: the limit can be raised with --max-states";
        case ErrorKind::transition_limit: return "\nhint: the limit can be raised with --max-transitions";
        case ErrorKind::repetition_limit: return "\nhint: the limit can be raised with --max-repeat";
        case ErrorKind::expression_limit: return "\nhint: the limit can be raised with --max-size";
        case ErrorKind::memory_limit: return "\nhint: the limit can be raised with --max-memory";
        default: return "";
        }
    }

private:
    Options options_;
    std::istream& in_;
    std::ostream& err_;
    bool terminal_;
};

void write_text(const char* text, std::ostream& out) {
    if (!(out << text << std::flush)) throw Failure{not_possible, no_standard_output};
}

/// Copies in blocks. The operator << for a whole buffer does not report an error in the middle.
void copy(std::istream& from, std::ostream& to) {
    std::vector<char> block(std::size_t{1} << 16);
    while (to && (from.read(block.data(), static_cast<std::streamsize>(block.size())), from.gcount() > 0))
        to.write(block.data(), from.gcount());
    to.flush();
}

void write_result(const std::optional<std::string>& file_name, std::stringstream& result, std::ostream& out) {
    if (!file_name) {
        copy(result, out);
        if (!out) throw Failure{not_possible, no_standard_output};
        return;
    }
    std::ofstream file(*file_name, std::ios::binary);
    copy(result, file);
    file.close();
    if (!file) throw Failure{not_possible, "cannot write \"" + shown(*file_name) + "\""};
}

} // namespace

int run_program(const std::vector<std::string>& arguments, std::istream& in, std::ostream& out, std::ostream& err,
                bool terminal) {
    try {
        // Options in front of "--" only: behind it, "--help" may be an expression.
        for (const std::string& argument : arguments) {
            if (argument == "--") break;
            if (argument == "-h" || argument == "--help") {
                write_text(help_text, out);
                return success;
            }
            if (argument == "--version") {
                write_text("regauto " REGAUTO_VERSION "\n", out);
                return success;
            }
        }
        Options options = read_command_line(arguments);
        const std::optional<std::string> file_name = options.output;
        // There can be any number of words, so match writes every answer as soon as it is known.
        const bool at_once = options.command == "match" && !file_name;
        Program program(std::move(options), in, err, terminal);
        if (at_once) {
            const int status = program.run(out);
            write_text("", out);
            return status;
        }
        // All other results are complete before anything is written, so an error never leaves a part of them behind.
        std::stringstream result;
        const int status = program.run(result);
        write_result(file_name, result, out);
        return status;
    } catch (const Failure& failure) {
        err << "regauto: " << failure.message << "\n";
        return failure.status;
    } catch (const regauto::Error& error) {
        err << "regauto: " << error.what();
        if (!error.hint().empty()) err << "\nhint: " << error.hint();
        err << Program::limit_advice(error.kind()) << "\n";
        return is_limit(error.kind()) ? not_possible : wrong_input;
    } catch (const std::bad_alloc&) {
        err << "regauto: not enough memory\n";
        return not_possible;
    } catch (const std::exception& error) {
        err << "regauto: " << error.what() << "\n";
        return not_possible;
    }
}
