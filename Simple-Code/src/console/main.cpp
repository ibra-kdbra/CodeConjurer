// algo: solves classic problems of algorithms from the command line.
#include <algorithm>
#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstring>
#include <memory>
#include <new>

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#else
#include <unistd.h>
#endif

#include "console/memory_guard.hpp"
#include "console/problem.hpp"
#include "core/number.hpp"
#include "core/utf8.hpp"
#include "methods/limit.hpp"
#include "methods/texts.hpp"

#ifndef ALGO_VERSION
#define ALGO_VERSION "0"
#endif

namespace algo {
namespace {

const std::vector<Option>& commonOptions() {
    static const std::vector<Option> options{
        {"--file", "FILE", "read the input from FILE (short: -f)"},
        {"--no-count", "", "the list has no number of elements in front and goes to the end"},
        {"--quiet", "", "print only the first line of the result (short: -q)"},
        {"--steps", "", "show the intermediate states on standard error"},
        {"--json", "", "print the result and its details as one JSON object"},
        {"--max-memory", "SIZE", "end with status 3 above this size (default: 1G)"},
        {"--help", "", "explain the problem (short: -h)"},
    };
    return options;
}

std::string optionTable(const std::vector<Option>& options) {
    std::size_t width = 0;
    const auto left = [](const Option& o) { return o.argument.empty() ? o.name : o.name + " " + o.argument; };
    for (const Option& option : options) width = std::max(width, left(option).size());
    std::string text;
    for (const Option& option : options) {
        const std::string name = left(option);
        text += "  " + name + std::string(width - name.size() + 2, ' ') + option.text + "\n";
    }
    return text;
}

std::string generalHelp() {
    return "algo - classic problems of algorithms and data structures\n"
           "\n"
           "  algo PROBLEM [OPTIONS] [VALUE...]   solve a problem\n"
           "  algo list                           all problems\n"
           "  algo help PROBLEM                   input, output, method and an example\n"
           "  algo example PROBLEM                an input to try: algo example lcs | algo lcs\n"
           "  algo --help, algo --version\n"
           "\n"
           "Without a VALUE the input comes from standard input or from the file given with -f.\n"
           "A list on the command line has no number of elements in front: algo sort 30 7 7 12\n"
           "\n"
           "Options of all problems:\n" +
           optionTable(commonOptions()) +
           "  --                 the rest are values, not options\n"
           "\n"
           "Exit status: 0 solved, 1 no solution (the output is \"none\"), 2 wrong use or input,\n"
           "3 a limit, a read or a write error.\n";
}

std::string listOfProblems() {
    std::string text;
    std::string group;
    for (const Problem& problem : problems()) {
        if (problem.group != group) {
            text += (text.empty() ? "" : "\n") + problem.group + "\n";
            group = problem.group;
        }
        text += "  " + problem.name + std::string(21 - problem.name.size(), ' ') + problem.summary + "\n";
    }
    return text;
}

std::string problemHelp(const Problem& problem) {
    std::string text = helpPage(problem.name);
    if (!problem.options.empty()) text += "\nOptions of this problem:\n" + optionTable(problem.options);
    return text + "\nOptions of all problems: algo --help\n";
}

const Problem& problemOrError(const std::string& name) {
    if (const Problem* problem = findProblem(name)) return *problem;
    std::string message = "there is no problem " + quoted(name) + "; 'algo list' shows all of them";
    // The name that needs the fewest changes is probably the one that was meant.
    std::u32string wanted;
    if (name.size() < 100 && decodeUtf8(name, wanted) == kUtf8Good) {
        std::size_t best = 3;
        for (const Problem& problem : problems()) {
            const std::size_t distance =
                editDistance(wanted, std::u32string(problem.name.begin(), problem.name.end()));
            if (distance >= best) continue;
            best = distance;
            message = "there is no problem " + quoted(name) + "; did you mean " + problem.name + "?";
        }
    }
    throw InputError(message);
}

std::uint64_t parseSize(const std::string& text) {
    std::string digits = text;
    std::uint64_t unit = 1;
    if (!digits.empty()) {
        const std::string letters = "KMGT";
        const char last = digits.back() >= 'a' ? static_cast<char>(digits.back() - 'a' + 'A') : digits.back();
        const std::size_t place = letters.find(last);
        if (place != std::string::npos) {
            unit = std::uint64_t{1} << (10 * (place + 1));
            digits.pop_back();
        }
    }
    std::int64_t value = 0;
    if (parseNumber(digits, value) != NumberState::Good || value < 1 ||
        static_cast<std::uint64_t>(value) > (std::uint64_t{1} << 62) / unit)
        throw InputError("--max-memory needs a size like 500M or 2G, not " + quoted(text));
    return static_cast<std::uint64_t>(value) * unit;
}

struct Arguments {
    std::map<std::string, std::string> options;
    std::vector<std::string> values;
};

Arguments parseArguments(const Problem& problem, const std::vector<std::string>& given) {
    Arguments result;
    bool onlyValues = false;
    for (std::size_t i = 0; i < given.size(); ++i) {
        std::string text = given[i];
        const bool negativeNumber = text.size() > 1 && text[0] == '-' && text[1] >= '0' && text[1] <= '9';
        if (onlyValues || text.size() < 2 || text[0] != '-' || negativeNumber) {
            result.values.push_back(std::move(text));
            continue;
        }
        if (text == "--") {
            onlyValues = true;
            continue;
        }
        const std::size_t equals = text.compare(0, 2, "--") == 0 ? text.find('=') : std::string::npos;
        std::string name = text.substr(0, equals);
        if (name == "-f") name = "--file";
        if (name == "-q") name = "--quiet";
        if (name == "-h") name = "--help";
        const Option* option = nullptr;
        for (const std::vector<Option>* list : {&problem.options, &commonOptions()})
            for (const Option& candidate : *list)
                if (candidate.name == name && option == nullptr) option = &candidate;
        if (option == nullptr || (name == "--no-count" && !problem.hasList))
            throw InputError("unknown option " + quoted(name) + "; see 'algo help " + problem.name + "'");
        std::string value;
        if (option->argument.empty()) {
            if (equals != std::string::npos) throw InputError(name + " takes no value");
        } else if (equals != std::string::npos) {
            value = text.substr(equals + 1);
        } else {
            if (i + 1 == given.size()) throw InputError(name + " needs a value (" + option->argument + ")");
            value = given[++i];
        }
        if (!result.options.emplace(name, value).second) throw InputError(name + " was given twice");
    }
    return result;
}

bool inputIsTerminal() {
#ifdef _WIN32
    return _isatty(_fileno(stdin)) != 0;
#else
    return isatty(STDIN_FILENO) != 0;
#endif
}

struct FileCloser {
    void operator()(std::FILE* file) const { std::fclose(file); }
};

int solve(const Problem& problem, const std::vector<std::string>& given) {
    Arguments arguments = parseArguments(problem, given);
    const auto has = [&](const char* name) { return arguments.options.count(name) != 0; };
    if (has("--help")) {
        writeOut(problemHelp(problem));
        finishOut();
        return kSolved;
    }
    if (has("--max-memory")) setMemoryLimit(parseSize(arguments.options["--max-memory"]));
    if (has("--file") && !arguments.values.empty())
        throw InputError("the input comes either from a file or from the command line, not from both");

    std::unique_ptr<std::FILE, FileCloser> file;
    std::unique_ptr<Input> input;
    const bool counted = problem.hasList && !has("--no-count");
    if (!arguments.values.empty()) {
        input = std::make_unique<Input>(std::move(arguments.values));
    } else if (has("--file")) {
        const std::string& name = arguments.options["--file"];
        file.reset(std::fopen(name.c_str(), "rb"));
        if (!file) throw FileError("cannot open " + quoted(name) + ": " + std::strerror(errno));
        input = std::make_unique<Input>(file.get(), name, false, counted);
    } else {
        input = std::make_unique<Input>(stdin, "", inputIsTerminal(), counted);
    }

    Answer answer(problem.name, has("--json"), has("--quiet"));
    Steps steps;
    if (has("--steps")) steps = Steps([](const std::string& line) { std::fprintf(stderr, "%s\n", line.c_str()); });
    Call call{problem.name, *input, answer, steps, std::move(arguments.options)};
    problem.run(call);
    input->finish();
    if (problem.name != "brackets" || call.has("--count")) answer.print();
    finishOut();
    return answer.solved() ? kSolved : kNoSolution;
}

int run(const std::vector<std::string>& arguments, std::string& name) {
    if (arguments.empty()) throw InputError("no problem given; 'algo list' shows all of them, 'algo --help' explains");
    const std::string first = arguments[0];
    const auto only = [&](std::size_t count) {
        if (arguments.size() > count) throw InputError("unexpected argument " + quoted(arguments[count]));
    };
    std::string text;
    if (first == "--help" || first == "-h" || (first == "help" && arguments.size() == 1)) {
        only(1);
        text = generalHelp();
    } else if (first == "--version") {
        only(1);
        text = "algo " ALGO_VERSION "\n";
    } else if (first == "list") {
        only(1);
        text = listOfProblems();
    } else if (first == "help" || first == "example") {
        if (arguments.size() < 2) throw InputError("'algo " + first + "' needs the name of a problem");
        only(2);
        const Problem& problem = problemOrError(arguments[1]);
        text = first == "help" ? problemHelp(problem) : pageBlock(problem.name, "input");
    } else if (first.size() > 1 && first[0] == '-') {
        throw InputError("unknown option " + quoted(first) + "; see 'algo --help'");
    } else {
        const Problem& problem = problemOrError(first);
        name += " " + problem.name;
        return solve(problem, {arguments.begin() + 1, arguments.end()});
    }
    writeOut(text);
    finishOut();
    return kSolved;
}

} // namespace
} // namespace algo

int main(int argc, char** argv) {
    using namespace algo;
#ifdef _WIN32
    _setmode(_fileno(stdout), _O_BINARY);
#else
    std::signal(SIGPIPE, SIG_IGN); // a closed pipe is reported like every other write error
#endif
    std::string name = "algo";
    const auto report = [&](const char* text, int status) {
        std::fflush(stdout);
        std::fprintf(stderr, "%s: %s\n", name.c_str(), text);
        return status;
    };
    const auto outOfMemory = [&] {
        const std::uint64_t limit = memoryLimit();
        const bool megabytes = limit >= (1u << 20);
        char text[120];
        std::snprintf(text, sizeof text, "this needs more than the allowed memory of %llu %s; see --max-memory",
                      static_cast<unsigned long long>(megabytes ? limit >> 20 : limit), megabytes ? "MB" : "bytes");
        return report(text, kFailure);
    };
    try {
        return run(std::vector<std::string>(argv + 1, argv + argc), name);
    } catch (const InputError& error) {
        return report(error.what(), kWrongInput);
    } catch (const FileError& error) {
        return report(error.what(), kFailure);
    } catch (const LimitError& error) {
        return report(error.what(), kFailure);
    } catch (const std::bad_alloc&) {
        return outOfMemory();
    } catch (const std::length_error&) {
        return outOfMemory();
    }
}
