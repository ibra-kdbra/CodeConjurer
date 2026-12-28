#pragma once

#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "kfs/simulation.hpp"

namespace kfs::apps {

constexpr int exit_ok = 0;
constexpr int exit_failed = 1;
constexpr int exit_usage = 2;  // wrong command line or bad scenario

/// The user made a mistake on the command line.
struct UsageError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

/// Walks through "--name value" and "--name" arguments. "--name=value" works, too.
class Arguments {
public:
    explicit Arguments(std::vector<std::string> words) : words_(std::move(words)) {}

    /// Moves on to the next option and returns its name, or nothing at the end. Throws UsageError for a word that does
    /// not belong to an option.
    std::optional<std::string> next();

    /// The value of the current option. Throws UsageError if there is none.
    std::string value();

private:
    std::vector<std::string> words_;
    std::size_t position_ = 0;
    std::string option_;
    std::optional<std::string> attached_;  // the part after '='
};

// Both take the name of the option for the message and throw UsageError unless the whole text is one valid number
// inside the limits.
double parse_number(const std::string& option, std::string_view text, double low, double high);
std::uint64_t parse_integer(const std::string& option, std::string_view text, std::uint64_t low, std::uint64_t high);

/// Text from the outside for a message, without control characters.
std::string in_quotes(std::string_view text);

/// Whether both names lead to the same file, for example through a link. Neither of them has to exist.
bool same_file(const std::string& a, const std::string& b);

/// A built-in scenario, a file, or standard input for "-". Throws ScenarioError.
Scenario load_scenario(const std::string& name);

/// The options that choose a run. They are the same for the command line and for the viewer.
class RunArguments {
public:
    /// Returns false if `option` is none of them.
    bool take(const std::string& option, Arguments& arguments);

    Scenario scenario() const;

    /// Throws UsageError if `file`, the value of `option`, is the scenario file, which would be lost.
    void check_output(const std::string& option, const std::string& file) const;

    const RunOptions& options() const { return options_; }
    bool has_filter() const { return has_filter_; }

    static const char* help();

private:
    std::string scenario_ = "turns";
    std::optional<double> duration_;
    RunOptions options_;
    bool has_filter_ = false;
};

/// Runs `body` with the words of the command line and turns exceptions into a message on standard error and an exit
/// status.
int run_program(const char* name, int (*body)(std::vector<std::string>), int argc, char** argv);

}  // namespace kfs::apps
