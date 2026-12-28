#include "arguments.hpp"

#include <algorithm>
#include <charconv>
#include <exception>
#include <iostream>
#include <new>
#include <system_error>
#include <utility>

#include "output.hpp"

namespace verlet::apps {
namespace {

std::string quoted(std::string_view text) { return "'" + std::string(text) + "'"; }

template <class Number>
std::optional<Number> whole_number(std::string_view text) {
    Number number{};
    const char* end = text.data() + text.size();
    const auto [stop, error] = std::from_chars(text.data(), end, number);
    if (text.empty() || error != std::errc() || stop != end) return std::nullopt;
    return number;
}

std::pair<double, double> parse_pair(const std::string& option, const std::string& text, char separator, double low,
                                     double high, const char* form) {
    const std::size_t middle = text.find(separator);
    if (middle == std::string::npos) throw UsageError(option + " needs the form " + form + ", not " + quoted(text));
    const std::string_view view = text;
    return {parse_number(option, view.substr(0, middle), low, high),
            parse_number(option, view.substr(middle + 1), low, high)};
}

}  // namespace

std::optional<std::string> Arguments::next() {
    if (attached_) throw UsageError(option_ + " takes no value");
    if (position_ == words_.size()) return std::nullopt;
    option_ = words_[position_++];
    if (option_.size() < 2 || option_[0] != '-') throw UsageError("unexpected argument " + quoted(option_));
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
                         quoted(text));
    }
    return *number;
}

std::uint64_t parse_integer(const std::string& option, std::string_view text, std::uint64_t low, std::uint64_t high) {
    const std::optional<std::uint64_t> number = whole_number<std::uint64_t>(text);
    if (!number || *number < low || *number > high) {
        throw UsageError(option + " needs a whole number from " + std::to_string(low) + " to " + std::to_string(high) +
                         ", not " + quoted(text));
    }
    return *number;
}

unsigned parse_threads(const std::string& option, std::string_view text) {
    if (text == "auto") return TaskPool::hardware_threads();
    return static_cast<unsigned>(parse_integer(option, text, 1, TaskPool::max_threads));
}

std::vector<std::uint64_t> parse_integer_list(const std::string& option, std::string_view text, std::uint64_t low,
                                              std::uint64_t high) {
    std::vector<std::uint64_t> numbers;
    for (std::size_t begin = 0;;) {
        const std::size_t comma = text.find(',', begin);
        numbers.push_back(parse_integer(option, text.substr(begin, comma - begin), low, high));
        if (comma == std::string_view::npos) return numbers;
        begin = comma + 1;
    }
}

bool SceneArguments::take(const std::string& option, Arguments& arguments) {
    if (option == "--scene") {
        const std::string name = arguments.value();
        const std::optional<SceneKind> kind = scene_from_name(name);
        if (!kind) throw UsageError("--scene needs jet, block, rain or gas, not " + quoted(name));
        kind_ = *kind;
    } else if (option == "--discs") {
        discs_ = parse_integer(option, arguments.value(), 1, World::max_discs);
    } else if (option == "--size") {
        const auto [width, height] = parse_pair(option, arguments.value(), 'x', 1e-6, 1e9, "WIDTHxHEIGHT");
        width_ = width;
        height_ = height;
    } else if (option == "--radius") {
        radius_ = parse_number(option, arguments.value(), 1e-6, 1e6);
    } else if (option == "--threads") {
        threads_ = parse_threads(option, arguments.value());
    } else if (option == "--steps") {
        steps_ = static_cast<int>(parse_integer(option, arguments.value(), 1, 1000));
    } else if (option == "--iterations") {
        iterations_ = static_cast<int>(parse_integer(option, arguments.value(), 1, 100));
    } else if (option == "--gravity") {
        const auto [x, y] = parse_pair(option, arguments.value(), ',', -1e6, 1e6, "X,Y");
        gravity_ = Vec2{x, y};
    } else if (option == "--drag") {
        drag_ = parse_number(option, arguments.value(), 0, 1000);
    } else if (option == "--restitution") {
        restitution_ = parse_number(option, arguments.value(), 0, 1);
    } else if (option == "--seed") {
        seed_ = parse_integer(option, arguments.value(), 0, UINT64_MAX);
    } else {
        return false;
    }
    return true;
}

SceneOptions SceneArguments::options() const {
    SceneOptions options = scene_defaults(kind_);
    Settings& s = options.settings;
    options.discs = discs_.value_or(options.discs);
    options.seed = seed_.value_or(options.seed);
    s.width = width_.value_or(s.width);
    s.height = height_.value_or(s.height);
    s.radius = radius_.value_or(s.radius);
    s.drag = drag_.value_or(s.drag);
    s.restitution = restitution_.value_or(s.restitution);
    s.gravity = gravity_.value_or(s.gravity);
    s.steps_per_frame = steps_.value_or(s.steps_per_frame);
    s.iterations = iterations_.value_or(s.iterations);
    s.max_iterations = std::max(s.iterations, s.max_iterations);
    return options;
}

const char* SceneArguments::help() {
    return "Scene:\n"
           "  --scene NAME        jet (default), block, rain or gas\n"
           "  --discs N           number of discs, default 4000, at most 5000000\n"
           "  --size WxH          size of the box, default 120x80\n"
           "  --radius R          radius of the discs, default 0.5\n"
           "  --gravity X,Y       acceleration, default 0,10 (y points down), 0,0 for gas\n"
           "  --drag D            air drag per second, default 0\n"
           "  --restitution E     0 (default): hits do not bounce, 1: they give all speed back.\n"
           "                      Hits slower than 8 steps of free fall never bounce\n"
           "  --steps N           steps per frame of 1/60 s, default 8. More for small or very fast discs:\n"
           "                      if one goes more than half a diameter per step, there is a warning, because\n"
           "                      discs can then fly through each other\n"
           "  --iterations N      contact iterations per step, default 3; up to 16 if discs are too close\n"
           "  --seed N            start of the random numbers, default 1\n"
           "  --threads N|auto    threads to use, 1 to 256, default auto. Never changes the result\n";
}

int run_program(const char* name, int (*body)(Arguments&), int argc, char** argv) {
    try {
        Arguments arguments(argc, argv);
        return body(arguments);
    } catch (const UsageError& error) {
        std::cerr << name << ": " << error.what() << "\nTry '" << name << " --help'.\n";
        return exit_usage;
    } catch (const std::bad_alloc&) {
        std::cerr << name << ": not enough memory\n";
    } catch (const std::exception& error) {
        std::cerr << name << ": " << error.what() << '\n';
    }
    return exit_failed;
}

}  // namespace verlet::apps
