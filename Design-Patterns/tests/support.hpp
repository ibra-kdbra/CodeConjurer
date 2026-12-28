#pragma once

#include "common/cli.hpp"

#include <functional>
#include <sstream>
#include <string>
#include <vector>

/// What all unit tests need: the program without a process, and exceptions as text.
namespace support {

struct Result {
    int status;
    std::string out;
    std::string err;
};

inline Result run(const patterns::Catalogue& catalogue, const std::vector<std::string>& arguments,
                  const std::string& input = "") {
    std::istringstream in(input);
    std::ostringstream out;
    std::ostringstream err;
    const int status = patterns::run_program(catalogue, arguments, {in, out}, err);
    return {status, out.str(), err.str()};
}

/// The message of the exception of type `Error` that `action` throws; "(nothing thrown)" if there is none.
template <class Error, class Action>
std::string message_of(Action action) {
    try {
        action();
    } catch (const Error& error) {
        return error.what();
    }
    return "(nothing thrown)";
}

inline bool contains(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

}  // namespace support
