#pragma once

#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "verlet/scene.hpp"

namespace verlet::apps {

constexpr int exit_ok = 0;
constexpr int exit_failed = 1;
constexpr int exit_usage = 2;

/// The user made a mistake on the command line.
struct UsageError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

/// Walks through "--name value" and "--name" arguments. "--name=value" works, too.
class Arguments {
public:
    Arguments(int argc, char** argv) : words_(argv + (argc > 0 ? 1 : 0), argv + argc) {}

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

// All of these take the name of the option for the message and throw UsageError unless the whole text is one valid
// number inside the limits.
double parse_number(const std::string& option, std::string_view text, double low, double high);
std::uint64_t parse_integer(const std::string& option, std::string_view text, std::uint64_t low, std::uint64_t high);
unsigned parse_threads(const std::string& option, std::string_view text);  ///< 1 to 256, or "auto"
std::vector<std::uint64_t> parse_integer_list(const std::string& option, std::string_view text, std::uint64_t low,
                                              std::uint64_t high);  ///< "1,2,4"

/// The options that choose a scene. They are the same for the program without a window and for the viewer.
class SceneArguments {
public:
    /// Returns false if `option` is none of them.
    bool take(const std::string& option, Arguments& arguments);

    /// Combines what was given with the defaults of the chosen scene.
    SceneOptions options() const;
    unsigned threads() const { return threads_; }

    static const char* help();

private:
    SceneKind kind_ = SceneKind::jet;
    std::optional<std::size_t> discs_;
    std::optional<std::uint64_t> seed_;
    std::optional<double> width_, height_, radius_, drag_, restitution_;
    std::optional<Vec2> gravity_;
    std::optional<int> steps_, iterations_;
    unsigned threads_ = TaskPool::hardware_threads();
};

/// Runs `body` and turns exceptions into a message on standard error and an exit status.
int run_program(const char* name, int (*body)(Arguments&), int argc, char** argv);

}  // namespace verlet::apps
