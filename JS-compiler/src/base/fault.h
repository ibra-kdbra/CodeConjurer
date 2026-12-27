#pragma once

#include "base/position.h"

#include <stdexcept>
#include <string>

namespace jsteps {

// Input that was refused before anything ran: a program with a syntax error,
// a faulty assembly text or a bytecode file that failed its checks.
class InputError : public std::runtime_error {
public:
    InputError(std::string name, const std::string& text, Position at = {})
        : std::runtime_error(text), name_(std::move(name)), at_(at) {}

    const std::string& name() const { return name_; }
    Position at() const { return at_; }

private:
    std::string name_;
    Position at_;
};

class SyntaxFault : public InputError {
public:
    SyntaxFault(const std::string& text, Position at) : InputError("SyntaxError", text, at) {}
};

// A limit that a script cannot catch: steps or memory.
class LimitReached : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// A file that cannot be read or written.
class FileError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

}  // namespace jsteps
