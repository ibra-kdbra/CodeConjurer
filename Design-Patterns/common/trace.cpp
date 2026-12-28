#include "trace.hpp"

#include <ostream>
#include <utility>

namespace patterns::trace {

namespace {

// Per thread, so that examples with threads need no lock and never mix their lines.
thread_local std::ostream* output = nullptr;
thread_local int depth = 0;

}  // namespace

bool active() { return output != nullptr; }

void write(const std::string& line) {
    if (output == nullptr) return;
    *output << '~' << std::string(1 + 2 * static_cast<std::size_t>(depth), ' ') << line << '\n';
}

void indent() { ++depth; }
void outdent() { --depth; }

Life::Life(const std::string& name) {
    if (!active()) return;
    name_ = name;
    say(name_, " is created");
}

Life::Life(const Life& other) {
    if (!active() || other.name_.empty()) return;
    name_ = other.name_;
    say(name_, " is copied");
}

Life::Life(Life&& other) noexcept : name_(std::exchange(other.name_, {})) {}

Life::~Life() {
    if (name_.empty()) return;
    try {
        say(name_, " is destroyed");
    } catch (...) {
        // A lost line of the trace must not end the program.
    }
}

Recording::Recording(std::ostream& out)
    : previous_out_(std::exchange(output, &out)), previous_depth_(std::exchange(depth, 0)) {}

Recording::~Recording() {
    output = previous_out_;
    depth = previous_depth_;
}

}  // namespace patterns::trace
