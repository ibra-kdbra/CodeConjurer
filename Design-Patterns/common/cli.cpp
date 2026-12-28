#include "cli.hpp"

#include "errors.hpp"
#include "text.hpp"
#include "trace.hpp"

#include <algorithm>
#include <exception>
#include <istream>
#include <new>
#include <ostream>

namespace patterns {

namespace {

constexpr const char* version = "1.0.0";

struct Entry {
    const Category* category;
    const Lesson* lesson;
};

std::vector<Entry> entries(const Catalogue& catalogue) {
    std::vector<Entry> result;
    for (const Category& category : catalogue) {
        for (const Lesson& lesson : category.lessons) result.push_back({&category, &lesson});
    }
    return result;
}

/// "Abstract Factory" and "abstract_factory" mean "abstract-factory".
std::string normalised(const std::string& name) {
    std::string result;
    for (const char c : name) {
        if (c >= 'A' && c <= 'Z') {
            result.push_back(static_cast<char>(c - 'A' + 'a'));
        } else {
            result.push_back(c == ' ' || c == '_' ? '-' : c);
        }
    }
    return result;
}

std::vector<std::string> names_like(const std::vector<Entry>& all, const std::string& wanted) {
    // Longer input cannot be near to any name and would only cost time.
    if (wanted.size() > 40) return {};
    const std::size_t tolerance = std::max<std::size_t>(2, wanted.size() / 3);
    std::size_t nearest = tolerance;
    std::vector<std::string> result;
    for (const Entry& entry : all) {
        const std::size_t steps = distance(wanted, entry.lesson->name);
        if (steps > nearest) continue;
        if (steps < nearest) result.clear();
        nearest = steps;
        result.push_back(entry.lesson->name);
    }
    return result;
}

Entry find(const Catalogue& catalogue, const std::string& name) {
    const std::vector<Entry> all = entries(catalogue);
    const std::string wanted = normalised(name);
    if (wanted.empty()) throw UsageError("the name of a pattern is empty; see \"patterns list\"");

    std::vector<Entry> beginnings;
    std::vector<std::string> candidates;
    for (const Entry& entry : all) {
        if (entry.lesson->name == wanted) return entry;
        if (entry.lesson->name.compare(0, wanted.size(), wanted) == 0) {
            beginnings.push_back(entry);
            candidates.push_back(entry.lesson->name);
        }
    }
    if (beginnings.size() == 1) return beginnings.front();
    if (beginnings.size() > 1) {
        throw UsageError(text::quoted(name) + " is not unique: " + text::joined(candidates));
    }
    const std::vector<std::string> near = names_like(all, wanted);
    throw UsageError("unknown pattern " + text::quoted(name) +
                     (near.empty() ? "; see \"patterns list\"" : "; did you mean " + text::joined(near, " or ") + "?"));
}

void print_help(std::ostream& out) {
    out << "usage: patterns list\n"
           "       patterns show NAME\n"
           "       patterns run NAME [options]\n"
           "       patterns run --all [--trace]\n"
           "       patterns --help | --version\n"
           "\n"
           "  list         all patterns: name, category, one line of explanation\n"
           "  show NAME    explanation of one pattern\n"
           "  run NAME     run its example; \"patterns run NAME --help\" lists the options\n"
           "  run --all    run all examples one after another\n"
           "  --trace      also show which objects are created, called and destroyed\n"
           "\n"
           "A unique beginning of a NAME is enough: \"patterns run obs\".\n"
           "\n"
           "exit status: 0 success, 1 wrong input of an example or output not written,\n"
           "             2 wrong command line\n";
}

void print_list(const Catalogue& catalogue, std::ostream& out) {
    const std::vector<Entry> all = entries(catalogue);
    std::size_t names = 0;
    std::size_t categories = 0;
    for (const Entry& entry : all) {
        names = std::max(names, entry.lesson->name.size());
        categories = std::max(categories, entry.category->name.size());
    }
    for (const Entry& entry : all) {
        out << text::padded(entry.lesson->name, names + 2) << text::padded(entry.category->name, categories + 2)
            << entry.lesson->summary << '\n';
    }
}

void print_options(const Lesson& lesson, const std::vector<Option>& options, std::ostream& out) {
    out << "usage: patterns run " << lesson.name << " [options]\n\n"
        << lesson.title << ": " << lesson.summary << "\n\n"
        << describe(options);
}

void run_lesson(const Lesson& lesson, const std::vector<std::string>& arguments, Console& console) {
    std::vector<Option> options = lesson.options;
    options.push_back(Option::flag("trace", "also show which objects are created, called and destroyed"));
    options.push_back(Option::flag("help", "this text"));
    // Help is given even if other options are wrong: whoever asks for it may not know them yet.
    if (std::find(arguments.begin(), arguments.end(), "--help") != arguments.end()) {
        print_options(lesson, options, console.out);
        return;
    }
    const Options parsed = Options::parse(options, arguments);
    if (parsed.given("trace")) {
        const trace::Recording recording(console.out);
        lesson.run(parsed, console);
    } else {
        lesson.run(parsed, console);
    }
}

void run_all(const Catalogue& catalogue, const std::vector<std::string>& arguments, Console& console) {
    const Options parsed = Options::parse({Option::flag("trace", "")}, arguments);
    const std::vector<std::string> passed =
        parsed.given("trace") ? std::vector<std::string>{"--trace"} : std::vector<std::string>();
    bool first = true;
    for (const Entry& entry : entries(catalogue)) {
        if (!first) console.out << '\n';
        first = false;
        const std::string heading = entry.lesson->title + " (" + entry.category->name + ")";
        console.out << heading << '\n' << std::string(heading.size(), '=') << '\n';
        run_lesson(*entry.lesson, passed, console);
    }
}

void dispatch(const Catalogue& catalogue, const std::vector<std::string>& arguments, Console& console) {
    if (arguments.empty()) throw UsageError("a command is missing: list, show or run");
    const std::string& command = arguments.front();
    std::vector<std::string> rest(arguments.begin() + 1, arguments.end());

    const auto no_more = [&rest] {
        if (!rest.empty()) throw UsageError("unexpected argument " + text::quoted(rest.front()));
    };
    if (command == "--help" || command == "help") {
        no_more();
        print_help(console.out);
    } else if (command == "--version") {
        no_more();
        console.out << "patterns " << version << '\n';
    } else if (command == "list") {
        no_more();
        print_list(catalogue, console.out);
    } else if (command == "show" || command == "run") {
        if (rest.empty()) throw UsageError(command + " needs the name of a pattern; see \"patterns list\"");
        const std::string name = rest.front();
        rest.erase(rest.begin());
        if (command == "run" && name == "--all") {
            run_all(catalogue, rest, console);
            return;
        }
        if (name.compare(0, 2, "--") == 0) throw UsageError("unknown option " + text::quoted(name));
        const Entry entry = find(catalogue, name);
        if (command == "run") {
            run_lesson(*entry.lesson, rest, console);
        } else {
            no_more();
            console.out << explain(*entry.category, *entry.lesson);
        }
    } else {
        throw UsageError("unknown command " + text::quoted(command) + "; known are list, show and run");
    }
}

}  // namespace

std::size_t distance(const std::string& a, const std::string& b) {
    // Rows of the usual table: the one before the last, the last and the present one.
    std::vector<std::size_t> older;
    std::vector<std::size_t> old(b.size() + 1);
    for (std::size_t j = 0; j <= b.size(); ++j) old[j] = j;
    for (std::size_t i = 1; i <= a.size(); ++i) {
        std::vector<std::size_t> row(b.size() + 1);
        row[0] = i;
        for (std::size_t j = 1; j <= b.size(); ++j) {
            const std::size_t replaced = old[j - 1] + (a[i - 1] == b[j - 1] ? 0 : 1);
            row[j] = std::min({replaced, old[j] + 1, row[j - 1] + 1});
            if (i > 1 && j > 1 && a[i - 1] == b[j - 2] && a[i - 2] == b[j - 1]) {
                row[j] = std::min(row[j], older[j - 2] + 1);
            }
        }
        older = std::move(old);
        old = std::move(row);
    }
    return old[b.size()];
}

int run_program(const Catalogue& catalogue, const std::vector<std::string>& arguments, Console console,
                std::ostream& err) {
    const auto report = [&](const char* message, int status) {
        console.out.flush();  // the message comes after what the example has written until then, also in a file
        err << "patterns: " << message << '\n';
        return status;
    };
    try {
        dispatch(catalogue, arguments, console);
        return status_ok;
    } catch (const UsageError& error) {
        return report(error.what(), status_usage);
    } catch (const std::bad_alloc&) {
        return report("not enough memory", status_failed);
    } catch (const std::exception& error) {
        return report(error.what(), status_failed);
    }
}

}  // namespace patterns
