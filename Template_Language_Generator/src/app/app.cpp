#include "app/app.hpp"

#include <pwd.h>
#include <sys/types.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <exception>
#include <new>
#include <optional>
#include <utility>

#include "app/files.hpp"
#include "app/git.hpp"
#include "app/prompt.hpp"
#include "app/signals.hpp"
#include "core/errors.hpp"
#include "core/options.hpp"
#include "core/text.hpp"

namespace cgen {

namespace {

// A variable of the environment, if it is set and not empty.
std::optional<std::string> variable(const char* name) {
    const char* value = std::getenv(name);
    if (value == nullptr || *value == '\0') {
        return std::nullopt;
    }
    return std::string(value);
}

void print(const std::string& text) {
    const bool written = std::fwrite(text.data(), 1, text.size(), stdout) == text.size();
    if (std::fflush(stdout) != 0 || !written) {
        throw Failure(std::string("cannot write to standard output: ") + std::strerror(errno));
    }
}

void print_error(const std::string& message) { std::fprintf(stderr, "cgen: %s\n", message.c_str()); }

std::string default_year() {
    std::time_t now = std::time(nullptr);
    if (const auto epoch = variable("SOURCE_DATE_EPOCH")) {
        constexpr std::size_t enough_digits = 12;  // the year 9999 has 12
        if (epoch->size() > enough_digits || !std::all_of(epoch->begin(), epoch->end(), is_digit)) {
            throw UsageError("the variable SOURCE_DATE_EPOCH is " + quoted(*epoch) +
                             ", but must be a number of seconds since 1970");
        }
        now = static_cast<std::time_t>(std::stoll(*epoch));
    }
    std::tm date{};
    if (gmtime_r(&now, &date) == nullptr || date.tm_year + 1900 > 9999) {
        throw UsageError("the date of today cannot be used; --year sets the year");
    }
    std::string year = std::to_string(date.tm_year + 1900);
    return std::string(4 - year.size(), '0') + year;
}

// The full name in the user database. A name that is only the login name does not count.
std::string system_user_name() {
    const passwd* user = getpwuid(getuid());
    if (user == nullptr || user->pw_gecos == nullptr) {
        return "";
    }
    const std::string_view field = user->pw_gecos;
    const std::string name(trim(field.substr(0, field.find(','))));
    const bool is_login = name.find('&') != std::string::npos || to_lower(name) == to_lower(user->pw_name);
    return is_login ? "" : name;
}

std::string shell_quoted(const std::string& text) {
    const bool plain = !text.empty() && std::all_of(text.begin(), text.end(), [](char c) {
        return is_letter(c) || is_digit(c) || std::strchr("_-./+,:@%", c) != nullptr;
    });
    if (plain) {
        return text;
    }
    std::string result = "'";
    for (const char c : text) {
        result += c == '\'' ? std::string("'\\''") : std::string(1, c);
    }
    return result + "'";
}

// One run that creates a project.
class Creation {
public:
    explicit Creation(CommandLine command) : command_(std::move(command)), options_(command_.choices) {}

    void run() {
        settings_ = read_settings();
        interactive_ = !command_.yes && isatty(STDIN_FILENO) == 1 && isatty(STDERR_FILENO) == 1;
        if (!interactive_ && !options_.name) {
            throw UsageError("the name of the project is missing");
        }
        const Choices first_values = combine(options_, settings_);
        parent_path_ = command_.in_place ? "." : first_values.output.value_or(".");
        parent_ = open_directory(parent_path_);
        const std::vector<TextFile> templates =
            first_values.template_directory ? load_templates(*first_values.template_directory) : builtin_templates();
        if (options_.name) {
            if (*first_values.kind == Kind::library && (options_.kind || !interactive_)) {
                check_library_name(make_project_name(*options_.name));
            }
            check_name_and_place(*options_.name);
        }

        if (interactive_) {
            ask(first_values);
        }
        const Project project = make_project();
        const std::vector<TextFile> all_files = make_files(templates, make_values(project));
        std::vector<TextFile> files = check_before_writing(project, all_files);
        if (command_.dry_run) {
            print_paths(files, project);
            return;
        }
        if (interactive_ && !confirm(project)) {
            throw Failure("nothing has been created");
        }
        write(project, files);
        try {
            print(final_message(project));
        } catch (const Failure& error) {
            print_error(error.what());  // the project exists, so this is not a failure
        }
    }

private:
    Choices read_settings() const {
        if (command_.no_settings) {
            return {};
        }
        if (command_.settings_file) {
            const auto content = read_settings_file(*command_.settings_file);
            if (!content) {
                throw UsageError("the settings file " + printable(*command_.settings_file) + " does not exist");
            }
            return parse_settings(*content, *command_.settings_file);
        }
        std::string path;
        if (const auto base = variable("XDG_CONFIG_HOME"); base && base->front() == '/') {
            path = *base + "/cgen/config";
        } else if (const auto home = variable("HOME")) {
            path = *home + "/.config/cgen/config";
        } else {
            return {};
        }
        const auto content = read_settings_file(path);
        return content ? parse_settings(*content, path) : Choices{};
    }

    // Throws UsageError for a name that cannot be used, Failure if the place is taken.
    void check_name_and_place(const std::string& name) const {
        const ProjectName forms = make_project_name(name);
        if (command_.in_place) {
            return;
        }
        const std::string path = join_path(parent_path_, forms.file_name);
        if (look_at(parent_.get(), forms.file_name, path) == PathState::occupied) {
            throw Failure(printable(path) + " exists already");
        }
    }

    // --- questions -------------------------------------------------------------------------

    template <typename T, std::size_t N>
    T ask_word(const std::string& question, const std::array<Word<T>, N>& words, T default_value,
               std::size_t count = N) {
        std::vector<MenuEntry> entries;
        std::size_t default_entry = 0;
        for (std::size_t i = 0; i < count; ++i) {
            entries.push_back({std::string(words[i].text), ""});
            if (words[i].value == default_value) {
                default_entry = i;
            }
        }
        return words[prompt_.ask_choice(question, entries, default_entry)].value;
    }

    // Asks for everything that was not given as an option and stores it like an option.
    void ask(const Choices& defaults) {
        if (!options_.name) {
            ask_name(options_.kind == Kind::library);
        }
        if (!options_.description) {
            options_.description =
                prompt_.ask_line("Description, one line", "", [](const std::string&) { return std::nullopt; });
        }
        // A standard that exists only for one language has been checked against the default.
        if (!options_.language && options_.standard &&
            standard_exists(Language::c, *options_.standard) != standard_exists(Language::cxx, *options_.standard)) {
            options_.language = defaults.language;
        }
        if (!options_.language) {
            options_.language = ask_word("Language", language_words, *defaults.language);
        }
        if (!options_.standard) {
            ask_standard(defaults);
        }
        if (!options_.kind && options_.linking == Linking::both) {
            options_.kind = defaults.kind;
        }
        if (!options_.kind) {
            options_.kind = ask_word("Kind", kind_words, *defaults.kind);
            const auto problem = reason_against([&] { check_library_name(make_project_name(*options_.name)); });
            if (*options_.kind == Kind::library && problem) {
                prompt_.show("  " + *problem + "\n");
                ask_name(true);
            }
        }
        if (!options_.linking) {
            const bool library = *options_.kind == Kind::library;
            const Linking wanted = settings_.linking.value_or(Linking::dynamic);
            options_.linking = ask_word("Linking", linking_words,
                                        wanted == Linking::both && !library ? Linking::dynamic : wanted,
                                        library ? 3 : 2);
        }
        if (!options_.build) {
            options_.build = ask_word("Build files", build_words, *defaults.build);
        }
        if (!options_.tests) {
            options_.tests = ask_word("With a first test", tests_words, *defaults.tests);
        }
        if (!options_.license) {
            ask_license(*defaults.license);
        }
        if (!options_.author && !(*options_.license)->public_domain) {
            ask_author();
        }
        if (!command_.in_place && !options_.output) {
            command_.in_place = !ask_word("Create a new directory", tests_words, true);
            if (!command_.in_place) {
                parent_path_ = settings_.output.value_or(".");
            } else {
                parent_path_ = ".";
            }
            parent_ = open_directory(parent_path_);
        }
        if (!options_.repository) {
            ask_repository();
        }
    }

    void ask_name(bool for_library) {
        options_.name = prompt_.ask_line("Name of the project", "", [&](const std::string& answer) {
            return reason_against([&] {
                check_name_and_place(answer);
                if (for_library) {
                    check_library_name(make_project_name(answer));
                }
            });
        });
    }

    static std::optional<std::string> reason_against(const std::function<void()>& check) {
        try {
            check();
            return std::nullopt;
        } catch (const std::runtime_error& error) {
            return error.what();
        }
    }

    void ask_standard(const Choices& defaults) {
        const Language language = *options_.language;
        int default_value = default_standard(language);
        for (const auto& wanted : {settings_.standard, defaults.standard}) {
            const bool same_language = defaults.language == language;
            if (wanted && same_language && standard_exists(language, *wanted)) {
                default_value = *wanted;
                break;
            }
        }
        std::vector<int> standards;
        std::vector<MenuEntry> entries;
        std::size_t default_entry = 0;
        for (const int standard : {99, 11, 14, 17, 20, 23}) {
            if (!standard_exists(language, standard)) {
                continue;
            }
            if (standard == default_value) {
                default_entry = entries.size();
            }
            standards.push_back(standard);
            entries.push_back({std::string(word_for(language_words, language)) + std::to_string(standard), "",
                               std::to_string(standard)});
        }
        options_.standard = standards[prompt_.ask_choice("Standard", entries, default_entry)];
    }

    void ask_license(const License* default_license) {
        std::vector<MenuEntry> entries;
        std::size_t default_entry = 0;
        for (const License& license : all_licenses()) {
            if (&license == default_license) {
                default_entry = entries.size();
            }
            entries.push_back({std::string(license.id), std::string(license.name)});
        }
        options_.license = &all_licenses()[prompt_.ask_choice("License", entries, default_entry)];
    }

    void ask_author() {
        const bool needed = (*options_.license)->text_names_holder();
        options_.author = prompt_.ask_line(
            "Copyright holder", find_author(), [&](const std::string& answer) -> std::optional<std::string> {
                if (answer.empty() && needed) {
                    return "this licence needs the name of the holder";
                }
                if (const auto problem = problem_with_line(answer, max_author_bytes)) {
                    return "the answer cannot be used: " + *problem;
                }
                return std::nullopt;
            });
    }

    void ask_repository() {
        std::string reason;
        if (!git_.is_available()) {
            reason = "git is not installed";
        } else if (const auto problem = git_.reason_against_repository(parent_.get())) {
            reason = *problem;
        }
        if (!reason.empty()) {
            prompt_.show("No git repository will be created: " + reason + ".\n");
            options_.repository = Repository::none;
            return;
        }
        const std::vector<MenuEntry> entries = {{"yes", "with a first commit"},
                                                {"empty", "a repository without a commit"},
                                                {"no", ""}};
        const Repository answers[] = {Repository::commit, Repository::init, Repository::none};
        const Repository wanted = settings_.repository.value_or(Repository::commit);
        const auto default_entry =
            static_cast<std::size_t>(std::find(std::begin(answers), std::end(answers), wanted) - std::begin(answers));
        for (;;) {
            options_.repository = answers[prompt_.ask_choice("Create a git repository", entries, default_entry)];
            const auto problem = options_.repository == Repository::commit
                                     ? reason_against([&] { git_.check_identity(parent_.get()); })
                                     : std::nullopt;
            if (!problem) {
                return;
            }
            prompt_.show("  " + *problem + "\n");
        }
    }

    // Shows all values and waits for one key.
    bool confirm(const Project& project) {
        std::string text = "\n";
        const auto line = [&](std::string label, const std::string& value) {
            label.resize(14, ' ');
            text += "  " + label + value + "\n";
        };
        line("Directory", command_.in_place ? "the working directory" : printable(target_path(project)));
        line("Name", project.name.typed);
        if (project.title != project.name.typed) {
            line("Title", project.title);
        }
        line("Description", project.description.empty() ? "-" : project.description);
        line("Language", std::string(word_for(language_words, project.language)) + std::to_string(project.standard));
        line("Kind", std::string(word_for(kind_words, project.kind)) + ", " +
                         std::string(word_for(linking_words, project.linking)));
        line("Build files", std::string(word_for(build_words, project.build)));
        if (!project.packages.empty()) {
            std::string packages;
            for (const std::string& package : project.packages) {
                packages += (packages.empty() ? "" : ", ") + package;
            }
            line("Packages", packages);
        }
        line("Tests", std::string(word_for(tests_words, project.tests)));
        line("License", std::string(project.license->id));
        if (!project.license->public_domain) {
            line("Copyright", project.year + " " + (project.author.empty() ? "-" : project.author));
        }
        const Repository repository = *options_.repository;
        line("Repository", repository == Repository::commit ? "with a first commit"
                           : repository == Repository::init ? "without a commit"
                                                            : "no");
        prompt_.show(text + "\n");
        return prompt_.ask_yes("Create the project?");
    }

    // --- values ----------------------------------------------------------------------------

    std::string find_author() const {
        if (settings_.author) {
            return *settings_.author;
        }
        const auto usable = [](const std::string& name) {
            return !name.empty() && !problem_with_line(name, max_author_bytes);
        };
        if (git_.is_available()) {
            const std::string name = git_.user_name(parent_.get());
            if (usable(name)) {
                return name;
            }
        }
        const std::string name = system_user_name();
        return usable(name) ? name : "";
    }

    Project make_project() {
        const Choices values = combine(options_, settings_);
        Project project;
        project.name = make_project_name(*values.name);
        project.title = values.title.value_or(project.name.typed);
        project.description = *values.description;
        project.language = *values.language;
        project.standard = *values.standard;
        project.kind = *values.kind;
        project.linking = *values.linking;
        project.build = *values.build;
        project.packages = values.packages;
        project.license = *values.license;
        project.year = values.year ? *values.year : default_year();
        project.tests = *values.tests;
        project.author = options_.author ? *options_.author : find_author();
        if (project.license->text_names_holder() && project.author.empty()) {
            throw UsageError("the licence " + std::string(project.license->id) +
                             " needs a copyright holder; --author sets the name");
        }
        // Without questions a repository is created only if somebody asks for it.
        options_.repository = values.repository.value_or(Repository::none);
        return project;
    }

    std::string target_path(const Project& project) const {
        return command_.in_place ? "." : join_path(parent_path_, project.name.file_name);
    }

    // --- writing ---------------------------------------------------------------------------

    // Finds everything that would go wrong later. Returns the files that have to be written.
    std::vector<TextFile> check_before_writing(const Project& project, const std::vector<TextFile>& all_files) {
        if (all_files.empty()) {
            throw Failure("the templates make no file for these values");
        }
        std::vector<TextFile> files = all_files;
        if (command_.in_place) {
            const Conflicts conflicts = find_conflicts(parent_.get(), all_files);
            const bool refuse = !conflicts.others.empty() ||
                                (!conflicts.existing_files.empty() && !command_.keep_existing);
            if (refuse) {
                for (const std::string& path : conflicts.others) {
                    print_error(printable(path) + " is in the way");
                }
                if (!command_.keep_existing) {
                    for (const std::string& path : conflicts.existing_files) {
                        print_error(printable(path) + " exists already");
                    }
                }
                throw Failure(command_.keep_existing || !conflicts.others.empty()
                                  ? "nothing has been created"
                                  : "nothing has been created; --keep-existing leaves out files that exist");
            }
            kept_files_ = conflicts.existing_files;
            files.erase(std::remove_if(files.begin(), files.end(),
                                       [&](const TextFile& file) {
                                           return std::find(kept_files_.begin(), kept_files_.end(), file.path) !=
                                                  kept_files_.end();
                                       }),
                        files.end());
        } else {
            check_name_and_place(project.name.typed);
        }

        if (*options_.repository != Repository::none) {
            if (!git_.is_available()) {
                throw Failure("git is not installed, or not in PATH; --no-git works without it");
            }
            if (const auto reason = git_.reason_against_repository(parent_.get())) {
                throw Failure(*reason + "; use --no-git");
            }
            if (command_.in_place && look_at(parent_.get(), ".git", ".git") != PathState::missing) {
                throw Failure(".git exists already; use --no-git");
            }
            if (*options_.repository == Repository::commit) {
                if (files.empty()) {
                    throw Failure("all files exist already, so there is nothing to commit");
                }
                git_.check_identity(parent_.get());
            }
        }
        return files;
    }

    void write_repository(int directory, const std::vector<TextFile>& files) const {
        if (*options_.repository != Repository::none) {
            git_.create_repository(directory);
        }
        if (*options_.repository == Repository::commit) {
            git_.commit(directory, files);
        }
    }

    void write(const Project& project, const std::vector<TextFile>& files) {
        if (command_.in_place) {
            TreeWriter writer(parent_.get(), "");
            writer.write(files);
            if (*options_.repository != Repository::none) {
                writer.also_remove(".git");
            }
            write_repository(parent_.get(), files);
            check_signals();
            writer.keep();
            return;
        }
        NewDirectory directory(parent_.get(), parent_path_, project.name.file_name);
        TreeWriter writer(directory.descriptor(), target_path(project));
        writer.keep();  // the directory is removed as a whole
        writer.write(files);
        write_repository(directory.descriptor(), files);
        check_signals();
        directory.publish();
    }

    // --- output ----------------------------------------------------------------------------

    void print_paths(const std::vector<TextFile>& files, const Project& project) const {
        std::string text;
        for (const TextFile& file : files) {
            text += printable(join_path(target_path(project), file.path)) + "\n";
        }
        print(text);
    }

    std::string final_message(const Project& project) const {
        const std::string path = target_path(project);
        std::string text = "Created " + (command_.in_place ? "the project in the working directory" : printable(path));
        text += "\n";
        for (const std::string& kept : kept_files_) {
            text += "Kept " + printable(kept) + "\n";
        }
        if (options_.template_directory || settings_.template_directory) {
            return text;  // what these files need is not known
        }
        text += "\n";
        if (!command_.in_place && printable(path) == path) {
            text += "  cd " + shell_quoted(path.front() == '-' ? "./" + path : path) + "\n";
        }
        const std::string program =
            project.kind == Kind::library ? std::string("example 1 2 6") : project.name.file_name;
        if (project.build == BuildSystem::cmake) {
            text += "  cmake -S . -B build && cmake --build build\n  ./build/bin/" + program + "\n";
        } else {
            text += std::string("  make") + (project.tests ? " && make check" : "") + "\n  ./out/bin/" + program + "\n";
        }
        return text;
    }

    CommandLine command_;
    Choices options_;  // the options, and later the answers too
    Choices settings_;
    bool interactive_ = false;
    std::string parent_path_;
    Descriptor parent_;  // the directory for the new directory, or the working directory
    std::vector<std::string> kept_files_;
    Git git_;
    Prompt prompt_;
};

// Writes the built-in templates into a new directory.
void print_templates(std::string path) {
    while (path.size() > 1 && path.back() == '/') {
        path.pop_back();
    }
    const std::size_t slash = path.rfind('/');
    const std::string name = path.substr(slash == std::string::npos ? 0 : slash + 1);
    const std::string parent_path =
        slash == std::string::npos ? "." : slash == 0 ? "/" : path.substr(0, slash);
    const Descriptor parent = open_directory(parent_path);
    if (name.empty() || name == "." || name == ".." || look_at(parent.get(), name, path) == PathState::occupied) {
        throw Failure(printable(path) + " exists already");
    }
    NewDirectory directory(parent.get(), parent_path, name);
    TreeWriter writer(directory.descriptor(), path);
    writer.keep();
    writer.write(builtin_templates());
    check_signals();
    directory.publish();
    print("Created " + printable(path) + "\n");
}

void run_action(CommandLine command) {
    switch (command.action) {
        case Action::help:
            print(help_text());
            break;
        case Action::version:
            print(version_text());
            break;
        case Action::list_licenses:
            print(license_list());
            break;
        case Action::print_template:
            print_templates(command.print_directory);
            break;
        case Action::create:
            Creation(std::move(command)).run();
            break;
    }
}

}  // namespace

int run(const std::vector<std::string>& arguments) {
    int ending_signal = 0;
    try {
        hold_signals();
        run_action(parse_command_line(arguments));
        return 0;
    } catch (const Interrupted& interrupted) {
        ending_signal = interrupted.signal;
    } catch (const UsageError& error) {
        print_error(std::string(error.what()) + " (see cgen --help)");
        return 2;
    } catch (const std::bad_alloc&) {
        print_error("there is not enough memory");
        return 1;
    } catch (const std::exception& error) {
        print_error(error.what());
        return 1;
    }
    end_by_signal(ending_signal);
}

}  // namespace cgen
