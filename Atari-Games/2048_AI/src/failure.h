#pragma once

#include <stdexcept>
#include <string>

namespace ai2048 {

/// Something that ends a command with a message. status() is the exit status of the program.
class Failure : public std::runtime_error {
public:
    Failure(int status, const std::string& message) : std::runtime_error(message), status_(status) {}
    int status() const { return status_; }

private:
    int status_;
};

/// A file could not be read or written.
struct FileFailure : Failure {
    explicit FileFailure(const std::string& message) : Failure(1, message) {}
};

/// A command, an option or a parameter that does not exist or is outside its range.
struct WrongUse : Failure {
    explicit WrongUse(const std::string& message) : Failure(2, message) {}
};

/// A record, a model or a table that does not follow its format, or a board without a move.
struct InvalidData : Failure {
    explicit InvalidData(const std::string& message) : Failure(3, message) {}
};

} // namespace ai2048
