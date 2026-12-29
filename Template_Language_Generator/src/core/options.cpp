#include "core/options.hpp"

#include <algorithm>
#include <map>
#include <set>
#include <utility>

#include "core/errors.hpp"
#include "core/text.hpp"

namespace cgen {

namespace {

constexpr std::string_view program_version = "1.0.0";

template <typename T, std::size_t N>
T parse_word(const std::array<Word<T>, N>& words, std::string_view text) {
    std::string expected;
    for (const Word<T>& word : words) {
        if (to_lower(word.text) == to_lower(text)) {
            return word.value;
        }
        expected += (expected.empty() ? "" : &word == &words.back() ? " or " : ", ") + to_lower(word.text);
    }
    throw UsageError("the value is " + quoted(text) + ", but must be " + expected);
}

std::string parse_line(std::string_view text, std::size_t max_bytes) {
    const std::string_view line = trim(text);
    if (const auto problem = problem_with_line(line, max_bytes)) {
        throw UsageError("the value cannot be used: " + *problem);
    }
    return std::string(line);
}

std::string parse_filled_line(std::string_view text, std::size_t max_bytes) {
    std::string line = parse_line(text, max_bytes);
    if (line.empty()) {
        throw UsageError("the value is empty");
    }
    return line;
}

int parse_standard(std::string_view text) {
    for (const int standard : {99, 11, 14, 17, 20, 23}) {
        if (text == std::to_string(standard)) {
            return standard;
        }
    }
    throw UsageError("the value is " + quoted(text) +
                     ", but must be 99, 11, 17 or 23 for C, and 11, 14, 17, 20 or 23 for C++");
}

const License* parse_license(std::string_view text) {
    const License* license = find_license(text);
    if (license == nullptr) {
        throw UsageError("the licence " + quoted(text) + " is not known; --list-licenses shows the list");
    }
    return license;
}

std::string parse_year(std::string_view text) {
    if (text.size() != 4 || !std::all_of(text.begin(), text.end(), is_digit)) {
        throw UsageError("the value is " + quoted(text) + ", but must be a year with four digits");
    }
    return std::string(text);
}

std::string parse_package(std::string_view text) {
    const bool valid = !text.empty() && text.front() != '-' && text.size() <= 200 &&
                       std::all_of(text.begin(), text.end(), [](char c) {
                           return is_letter(c) || is_digit(c) || c == '-' || c == '_' || c == '.' || c == '+';
                       });
    if (!valid) {
        throw UsageError(quoted(text) + " is not the name of a package");
    }
    return std::string(text);
}

std::string parse_path(std::string_view text) {
    if (text.empty() || text.find('\0') != std::string_view::npos) {
        throw UsageError("the value is not a path");
    }
    return std::string(text);
}

// Stores a value that can be given on the command line as well as in the settings file.
// Returns the value in one spelling, so that repeated options can be compared.
using Setter = std::string (*)(Choices&, std::string_view);

struct Key {
    std::string_view name;
    bool in_settings_file;
    Setter set;
};

const std::vector<Key>& all_keys() {
    static const std::vector<Key> keys = {
        {"title", false,
         [](Choices& choices, std::string_view text) {
             return *(choices.title = parse_filled_line(text, max_answer_bytes));
         }},
        {"description", false,
         [](Choices& choices, std::string_view text) {
             return *(choices.description = parse_line(text, max_answer_bytes));
         }},
        {"lang", true,
         [](Choices& choices, std::string_view text) {
             choices.language = parse_word(language_words, text);
             return std::string(word_for(language_words, *choices.language));
         }},
        {"std", true,
         [](Choices& choices, std::string_view text) {
             return std::to_string(*(choices.standard = parse_standard(text)));
         }},
        {"type", true,
         [](Choices& choices, std::string_view text) {
             choices.kind = parse_word(kind_words, text);
             return std::string(word_for(kind_words, *choices.kind));
         }},
        {"linking", true,
         [](Choices& choices, std::string_view text) {
             choices.linking = parse_word(linking_words, text);
             return std::string(word_for(linking_words, *choices.linking));
         }},
        {"build", true,
         [](Choices& choices, std::string_view text) {
             choices.build = parse_word(build_words, text);
             return std::string(word_for(build_words, *choices.build));
         }},
        {"license", true,
         [](Choices& choices, std::string_view text) {
             choices.license = parse_license(text);
             return std::string((*choices.license)->id);
         }},
        {"author", true,
         [](Choices& choices, std::string_view text) {
             return *(choices.author = parse_filled_line(text, max_author_bytes));
         }},
        {"year", false,
         [](Choices& choices, std::string_view text) { return *(choices.year = parse_year(text)); }},
        {"tests", true,
         [](Choices& choices, std::string_view text) {
             choices.tests = parse_word(tests_words, text);
             return std::string(word_for(tests_words, *choices.tests));
         }},
        {"git", true,
         [](Choices& choices, std::string_view text) {
             choices.repository = parse_word(repository_words, text);
             return std::string(word_for(repository_words, *choices.repository));
         }},
        {"output", true,
         [](Choices& choices, std::string_view text) { return *(choices.output = parse_path(text)); }},
        {"template", true,
         [](Choices& choices, std::string_view text) {
             return *(choices.template_directory = parse_path(text));
         }},
    };
    return keys;
}

const Key* find_key(std::string_view name) {
    for (const Key& key : all_keys()) {
        if (key.name == name) {
            return &key;
        }
    }
    return nullptr;
}

// Options without a value that stand for a key with a value.
struct Shortcut {
    std::string_view option;
    std::string_view key;
    std::string_view value;
};
constexpr Shortcut shortcuts[] = {
    {"--tests", "tests", "yes"},   {"--no-tests", "tests", "no"},   {"--git", "git", "init"},
    {"--commit", "git", "commit"}, {"--no-git", "git", "none"},
};

class CommandLineReader {
public:
    explicit CommandLineReader(const std::vector<std::string>& arguments) : arguments_(arguments) {}

    CommandLine read() {
        bool only_names = false;
        while (next_ < arguments_.size() && result_.action != Action::help &&
               result_.action != Action::version && result_.action != Action::list_licenses) {
            const std::string& argument = arguments_[next_++];
            if (!only_names && argument == "--") {
                only_names = true;
            } else if (!only_names && argument.size() > 1 && argument.front() == '-') {
                read_option(argument);
            } else {
                read_name(argument);
            }
        }
        check_combinations();
        return std::move(result_);
    }

private:
    static std::string known_name(const std::string& option) {
        static const std::map<std::string, std::string> short_names = {
            {"-d", "--description"}, {"-l", "--lang"}, {"-t", "--type"}, {"-L", "--license"},
            {"-a", "--author"},      {"-o", "--output"}, {"-n", "--dry-run"}, {"-y", "--yes"},
            {"-h", "--help"},        {"-V", "--version"},
        };
        const auto found = short_names.find(option);
        return found == short_names.end() ? option : found->second;
    }

    void read_name(const std::string& argument) {
        if (has_name_) {
            throw UsageError("more than one name: " + quoted(*result_.choices.name) + " and " + quoted(argument) +
                             "; a name with spaces needs quotes");
        }
        has_name_ = true;
        make_project_name(argument);
        result_.choices.name = argument;
    }

    void read_option(const std::string& argument) {
        const std::size_t equals = argument.compare(0, 2, "--") == 0 ? argument.find('=') : std::string::npos;
        const std::string option = known_name(argument.substr(0, equals));
        std::optional<std::string> attached;
        if (equals != std::string::npos) {
            attached = argument.substr(equals + 1);
        }

        if (read_switch(option)) {
            if (attached) {
                throw UsageError(option + " has no value");
            }
            return;
        }
        const Key* key = option.compare(0, 2, "--") == 0 ? find_key(std::string_view(option).substr(2)) : nullptr;
        const bool other = option == "--pkg" || option == "--config" || option == "--print-template";
        if (key == nullptr && !other) {
            throw UsageError("unknown option " + quoted(option));
        }
        if (!attached) {
            if (next_ == arguments_.size()) {
                throw UsageError(option + " needs a value");
            }
            attached = arguments_[next_++];
        }
        try {
            if (key != nullptr) {
                remember(std::string(key->name), key->set(result_.choices, *attached), option);
            } else {
                read_other_value(option, *attached);
            }
        } catch (const RepeatedOption&) {
            throw;
        } catch (const UsageError& error) {
            throw UsageError(option + ": " + error.what());
        }
    }

    bool read_switch(const std::string& option) {
        for (const Shortcut& shortcut : shortcuts) {
            if (option == shortcut.option) {
                find_key(shortcut.key)->set(result_.choices, shortcut.value);
                remember(std::string(shortcut.key), std::string(shortcut.value), option);
                return true;
            }
        }
        static const std::map<std::string, bool CommandLine::*> switches = {
            {"--in-place", &CommandLine::in_place}, {"--keep-existing", &CommandLine::keep_existing},
            {"--dry-run", &CommandLine::dry_run},   {"--yes", &CommandLine::yes},
        };
        static const std::map<std::string, Action> actions = {
            {"--help", Action::help}, {"--version", Action::version}, {"--list-licenses", Action::list_licenses}};
        if (const auto found = switches.find(option); found != switches.end()) {
            result_.*(found->second) = true;
            creates_ = true;
            return true;
        }
        if (const auto found = actions.find(option); found != actions.end()) {
            result_.action = found->second;
            return true;
        }
        if (option == "--no-config") {
            remember("config", "", option);
            result_.no_settings = true;
            return true;
        }
        return false;
    }

    void read_other_value(const std::string& option, const std::string& value) {
        if (option == "--pkg") {
            creates_ = true;
            const std::string package = parse_package(value);
            auto& packages = result_.choices.packages;
            if (std::find(packages.begin(), packages.end(), package) == packages.end()) {
                packages.push_back(package);
            }
            if (packages.size() > max_packages) {
                throw UsageError("more than " + std::to_string(max_packages) + " packages");
            }
        } else if (option == "--config") {
            result_.settings_file = parse_path(value);
            remember("config", "=" + value, option);
        } else {
            result_.print_directory = parse_path(value);
            result_.action = Action::print_template;
            remember("print-template", value, option);
        }
    }

    class RepeatedOption : public UsageError {
    public:
        using UsageError::UsageError;
    };

    // The same option twice is accepted if both mean the same.
    void remember(const std::string& key, const std::string& value, const std::string& option) {
        const auto [entry, is_new] = given_.emplace(key, std::make_pair(value, option));
        if (!is_new && entry->second.first != value) {
            throw RepeatedOption(entry->second.second == option
                                     ? option + " is given twice with different values"
                                     : entry->second.second + " and " + option + " contradict each other");
        }
    }

    void check_combinations() {
        if (result_.action == Action::print_template) {
            const bool other_options = given_.size() > 1 || creates_ || has_name_;
            if (other_options) {
                throw UsageError("--print-template is used alone, without a name and other options");
            }
        }
        if (result_.action != Action::create) {
            return;
        }
        if (result_.keep_existing && !result_.in_place) {
            throw UsageError("--keep-existing is only possible together with --in-place");
        }
        if (result_.in_place && result_.choices.output) {
            throw UsageError("--in-place uses the working directory and cannot be combined with --output");
        }
    }

    const std::vector<std::string>& arguments_;
    std::size_t next_ = 0;
    CommandLine result_;
    std::map<std::string, std::pair<std::string, std::string>> given_;  // key: value, option
    bool has_name_ = false;
    bool creates_ = false;  // an option that makes sense only for a new project
};

}  // namespace

CommandLine parse_command_line(const std::vector<std::string>& arguments) {
    return CommandLineReader(arguments).read();
}

Choices parse_settings(std::string_view content, std::string_view path) {
    Choices result;
    std::map<std::string, std::size_t, std::less<>> lines;
    std::size_t number = 0;
    while (!content.empty()) {
        ++number;
        const std::size_t end = content.find('\n');
        const std::string_view line = trim(content.substr(0, end));
        content.remove_prefix(end == std::string_view::npos ? content.size() : end + 1);
        if (line.empty() || line.front() == '#') {
            continue;
        }

        const auto fail = [&](const std::string& reason) {
            throw UsageError(printable(path) + ":" + std::to_string(number) + ": " + reason);
        };
        const std::size_t equals = line.find('=');
        if (equals == std::string_view::npos) {
            fail("expected 'key = value'");
        }
        const std::string_view name = trim(line.substr(0, equals));
        const Key* key = find_key(name);
        if (key == nullptr || !key->in_settings_file) {
            fail("unknown key " + quoted(name.substr(0, 80)));
        }
        const auto [first, is_new] = lines.emplace(std::string(name), number);
        if (!is_new) {
            fail(quoted(name) + " is already set in line " + std::to_string(first->second));
        }
        try {
            key->set(result, trim(line.substr(equals + 1)));
            if (result.language && result.standard && !standard_exists(*result.language, *result.standard)) {
                throw UsageError("there is no standard " + std::to_string(*result.standard) + " for " +
                                 std::string(word_for(language_words, *result.language)));
            }
            if (result.kind == Kind::executable && result.linking == Linking::both) {
                throw UsageError("'both' is only possible for a library");
            }
        } catch (const UsageError& error) {
            fail(std::string(name) + ": " + error.what());
        }
    }
    return result;
}

int default_standard(Language language) { return language == Language::c ? 11 : 17; }

Choices combine(const Choices& options, const Choices& settings) {
    Choices result = options;
    const auto take = [](auto& target, const auto& from_settings, const auto& value) {
        if (!target) {
            target = from_settings ? *from_settings : value;
        }
    };
    take(result.description, settings.description, std::string());
    take(result.language, settings.language, Language::c);
    take(result.kind, settings.kind, Kind::executable);
    take(result.build, settings.build, BuildSystem::both);
    take(result.license, settings.license, find_license("Unlicense"));
    take(result.tests, settings.tests, true);
    if (!result.author) {
        result.author = settings.author;
    }
    if (!result.output) {
        result.output = settings.output;
    }
    if (!result.template_directory) {
        result.template_directory = settings.template_directory;
    }
    if (!result.repository) {
        result.repository = settings.repository;
    }

    if (!result.standard && settings.standard) {
        if (standard_exists(*result.language, *settings.standard)) {
            result.standard = settings.standard;
        } else if (!options.language) {
            throw UsageError("the settings file asks for the standard " + std::to_string(*settings.standard) +
                             ", which needs the key 'lang' or the option --lang");
        }
    }
    if (!result.standard) {
        result.standard = default_standard(*result.language);
    }
    if (!standard_exists(*result.language, *result.standard)) {
        throw UsageError("there is no standard " + std::to_string(*result.standard) + " for " +
                         std::string(word_for(language_words, *result.language)) +
                         "; --lang selects the language");
    }

    if (!result.linking && settings.linking) {
        if (*result.kind == Kind::library || *settings.linking != Linking::both) {
            result.linking = settings.linking;
        } else if (!options.kind) {
            throw UsageError("the settings file asks for 'linking = both', which needs 'type = library'");
        }
    }
    if (!result.linking) {
        result.linking = Linking::dynamic;
    }
    if (*result.kind == Kind::executable && *result.linking == Linking::both) {
        throw UsageError("--linking both is only possible together with --type library");
    }
    return result;
}

std::string help_text() {
    return R"(usage: cgen [options] [NAME]

Creates the skeleton of a C or C++ project in the new directory NAME. In a
terminal the program asks for everything that is not given as an option.

The project:
  -d, --description TEXT   one line for the README and the build files
      --title TEXT         title of the README (default: NAME)
  -l, --lang c|c++         language (default: c)
      --std N              99, 11, 17 or 23 for C (default: 11);
                           11, 14, 17, 20 or 23 for C++ (default: 17)
  -t, --type executable|library
                           default: executable
      --linking static|dynamic|both
                           default: dynamic; 'both' only for a library
      --build make|cmake|both
                           build files to create (default: both)
      --pkg NAME           use this pkg-config package; can be repeated
  -L, --license ID         SPDX identifier or 'none' (default: Unlicense)
  -a, --author NAME        copyright holder (default: from git or the system)
      --year YEAR          year of the copyright (default: this year)
      --tests, --no-tests  with or without a first test (default: with)

The place:
  -o, --output DIR         create the project in this directory
      --in-place           use the working directory, make no new one
      --keep-existing      with --in-place: leave out files that exist already
      --git                create a git repository
      --commit             create a git repository with a first commit
      --no-git             neither (default if nothing is asked)

The program:
      --template DIR       use the templates in this directory
      --print-template DIR write the built-in templates to the new directory DIR
      --config FILE        settings file (default: ~/.config/cgen/config)
      --no-config          use no settings file
  -n, --dry-run            print the paths of the files, create nothing
  -y, --yes                ask nothing, use the defaults
      --list-licenses      print the identifiers and names of the licences
  -h, --help               print this text
  -V, --version            print the version

Exit status: 0 done, 1 the project was not created, 2 wrong use.
)";
}

std::string version_text() { return "cgen " + std::string(program_version) + "\n"; }

std::string license_list() {
    std::string result;
    for (const License& license : all_licenses()) {
        std::string line(license.id);
        line.resize(20, ' ');
        result += line + std::string(license.name) + "\n";
    }
    return result;
}

}  // namespace cgen
