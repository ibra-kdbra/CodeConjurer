// The command line and the settings file, and how a project is made from them.
#pragma once

#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/project.hpp"

namespace cgen {

enum class Repository { none, init, commit };

constexpr std::size_t max_answer_bytes = 1000;
constexpr std::size_t max_author_bytes = 200;
constexpr std::size_t max_packages = 100;

// The spelling of the values on the command line, in the settings file and in the questions.
template <typename T>
struct Word {
    T value;
    std::string_view text;
};
inline constexpr std::array<Word<Language>, 2> language_words = {{{Language::c, "C"}, {Language::cxx, "C++"}}};
inline constexpr std::array<Word<Kind>, 2> kind_words = {
    {{Kind::executable, "executable"}, {Kind::library, "library"}}};
inline constexpr std::array<Word<Linking>, 3> linking_words = {
    {{Linking::fixed, "static"}, {Linking::dynamic, "dynamic"}, {Linking::both, "both"}}};
inline constexpr std::array<Word<BuildSystem>, 3> build_words = {
    {{BuildSystem::make, "make"}, {BuildSystem::cmake, "cmake"}, {BuildSystem::both, "both"}}};
inline constexpr std::array<Word<bool>, 2> tests_words = {{{true, "yes"}, {false, "no"}}};
inline constexpr std::array<Word<Repository>, 3> repository_words = {
    {{Repository::none, "none"}, {Repository::init, "init"}, {Repository::commit, "commit"}}};

template <typename T, std::size_t N>
std::string_view word_for(const std::array<Word<T>, N>& words, T value) {
    for (const Word<T>& word : words) {
        if (word.value == value) {
            return word.text;
        }
    }
    return "";
}

// Values that somebody has given; everything can be missing.
struct Choices {
    std::optional<std::string> name;
    std::optional<std::string> title;
    std::optional<std::string> description;
    std::optional<Language> language;
    std::optional<int> standard;
    std::optional<Kind> kind;
    std::optional<Linking> linking;
    std::optional<BuildSystem> build;
    std::vector<std::string> packages;
    std::optional<const License*> license;
    std::optional<std::string> author;
    std::optional<std::string> year;
    std::optional<bool> tests;
    std::optional<Repository> repository;
    std::optional<std::string> output;
    std::optional<std::string> template_directory;
};

enum class Action { create, print_template, list_licenses, help, version };

struct CommandLine {
    Action action = Action::create;
    Choices choices;
    std::string print_directory;
    std::optional<std::string> settings_file;
    bool no_settings = false;
    bool in_place = false;
    bool keep_existing = false;
    bool dry_run = false;
    bool yes = false;
};

// Throws UsageError. --help, --version and --list-licenses end the reading at once.
CommandLine parse_command_line(const std::vector<std::string>& arguments);

// Reads "key = value" lines. "path" is used in messages: "PATH:LINE: reason". Throws UsageError.
Choices parse_settings(std::string_view content, std::string_view path);

// One value for each question: the option, else the settings file, else the built-in default.
// A value of the settings file that does not fit to an option is ignored: "std = 20" together
// with "--lang c". Throws UsageError if values do not fit otherwise.
Choices combine(const Choices& options, const Choices& settings);

// The default standard of a language.
int default_standard(Language language);

std::string help_text();
std::string version_text();
std::string license_list();

}  // namespace cgen
