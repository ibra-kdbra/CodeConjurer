#include "arguments.hpp"

#include <algorithm>
#include <charconv>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <new>
#include <system_error>
#include <utility>

#include "output.hpp"

namespace kfs::apps {
namespace {

template <class Number>
std::optional<Number> whole_number(std::string_view text) {
    Number number{};
    const char* end = text.data() + text.size();
    const auto [stop, error] = std::from_chars(text.data(), end, number);
    if (text.empty() || error != std::errc() || stop != end) return std::nullopt;
    return number;
}

/// Reads one byte more than allowed at most, so the reader can tell that there is too much.
std::string read_all(std::istream& in, const std::string& source) {
    std::string text(max_file_bytes + 1, '\0');
    in.read(text.data(), static_cast<std::streamsize>(text.size()));
    text.resize(static_cast<std::size_t>(in.gcount()));
    if (in.bad()) throw ScenarioError(source + ": cannot be read");
    return text;
}

}  // namespace

std::optional<std::string> Arguments::next() {
    if (attached_) throw UsageError(option_ + " takes no value");
    if (position_ == words_.size()) return std::nullopt;
    option_ = words_[position_++];
    if (option_.size() < 2 || option_[0] != '-') throw UsageError("unexpected argument " + in_quotes(option_));
    if (const std::size_t equals = option_.find('='); equals != std::string::npos) {
        attached_ = option_.substr(equals + 1);
        option_.resize(equals);
    }
    return option_;
}

std::string Arguments::value() {
    if (attached_) return *std::exchange(attached_, std::nullopt);
    if (position_ == words_.size()) throw UsageError(option_ + " needs a value");
    return words_[position_++];
}

double parse_number(const std::string& option, std::string_view text, double low, double high) {
    const std::optional<double> number = whole_number<double>(text);
    // Written so that NaN fails.
    if (!number || !(*number >= low && *number <= high)) {
        throw UsageError(option + " needs a number from " + number_text(low) + " to " + number_text(high) + ", not " +
                         in_quotes(text));
    }
    return *number;
}

std::uint64_t parse_integer(const std::string& option, std::string_view text, std::uint64_t low, std::uint64_t high) {
    const std::optional<std::uint64_t> number = whole_number<std::uint64_t>(text);
    if (!number || *number < low || *number > high) {
        throw UsageError(option + " needs a whole number from " + std::to_string(low) + " to " + std::to_string(high) +
                         ", not " + in_quotes(text));
    }
    return *number;
}

std::string in_quotes(std::string_view text) {
    std::string result = "'";
    for (const char c : text) result += static_cast<unsigned char>(c) < 32 || c == 127 ? '?' : c;
    return result + "'";
}

bool same_file(const std::string& a, const std::string& b) {
    namespace fs = std::filesystem;
    if (a == b) return true;
    std::error_code error;
    if (fs::exists(a, error) && fs::exists(b, error)) {
        return fs::is_regular_file(a, error) && fs::equivalent(a, b, error);  // a terminal may be read and written
    }
    const fs::path path_a = fs::weakly_canonical(fs::absolute(a, error), error);
    const fs::path path_b = fs::weakly_canonical(fs::absolute(b, error), error);
    return !path_a.empty() && path_a == path_b;
}

Scenario load_scenario(const std::string& name) {
    for (const BuiltinScenario& builtin : builtin_scenarios()) {
        if (builtin.name == name) return parse_scenario(builtin.text, builtin.name);
    }
    if (name == "-") return parse_scenario(read_all(std::cin, "standard input"), "standard input");
    std::ifstream file(name, std::ios::binary);
    // A folder can be opened, but not read.
    if (!file || (file.peek() == std::ifstream::traits_type::eof() && file.bad())) {
        throw ScenarioError(in_quotes(name) + " is neither a built-in scenario nor a readable file");
    }
    file.clear();
    return parse_scenario(read_all(file, name), name);
}

bool RunArguments::take(const std::string& option, Arguments& arguments) {
    if (option == "--scenario") {
        scenario_ = arguments.value();
    } else if (option == "--filter") {
        const std::string name = arguments.value();
        const std::optional<FilterKind> kind = filter_from_name(name);
        if (!kind) throw UsageError("--filter needs lkf, ekf or ukf, not " + in_quotes(name));
        options_.filter = *kind;
        has_filter_ = true;
    } else if (option == "--seed") {
        options_.seed = parse_integer(option, arguments.value(), 0, UINT64_MAX);
    } else if (option == "--duration") {
        duration_ = parse_number(option, arguments.value(), 0, max_size);
    } else if (option == "--no-gate") {
        options_.gate = false;
    } else {
        return false;
    }
    return true;
}

Scenario RunArguments::scenario() const {
    Scenario scenario = load_scenario(scenario_);
    if (duration_) {
        scenario.duration_s = *duration_;
        check_scenario(scenario, "--duration");
    }
    return scenario;
}

void RunArguments::check_output(const std::string& option, const std::string& file) const {
    const auto& builtin = builtin_scenarios();
    const auto is_chosen = [&](const BuiltinScenario& b) { return b.name == scenario_; };
    const bool is_file = scenario_ != "-" && std::none_of(builtin.begin(), builtin.end(), is_chosen);
    if (is_file && same_file(file, scenario_)) {
        throw UsageError(option + " would overwrite the scenario file " + in_quotes(scenario_));
    }
}

const char* RunArguments::help() {
    return "  --scenario NAME|FILE|-   built-in scenario, scenario file or standard input, default turns\n"
           "  --filter lkf|ekf|ukf     linear, extended (default) or unscented Kalman filter\n"
           "  --seed N                 start of the random numbers, 0 to 18446744073709551615, default 1\n"
           "  --duration S             simulated seconds in place of those of the scenario\n"
           "  --no-gate                believe every measurement, however unlikely\n";
}

int run_program(const char* name, int (*body)(std::vector<std::string>), int argc, char** argv) {
    try {
        return body(std::vector<std::string>(argv + (argc > 0 ? 1 : 0), argv + argc));
    } catch (const UsageError& error) {
        std::cerr << name << ": " << error.what() << "\nTry '" << name << " --help'.\n";
        return exit_usage;
    } catch (const ScenarioError& error) {
        std::cerr << name << ": " << error.what() << '\n';
        return exit_usage;
    } catch (const FilterError& error) {
        std::cerr << name << ": the filter has failed: " << error.what() << '\n';
    } catch (const std::bad_alloc&) {
        std::cerr << name << ": not enough memory\n";
    } catch (const std::exception& error) {
        std::cerr << name << ": " << error.what() << '\n';
    }
    return exit_failed;
}

}  // namespace kfs::apps
