#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "nodewise/circuit.hpp"
#include "nodewise/error.hpp"

namespace nodewise {

struct ReadLimits {
    std::size_t bytes = std::size_t{16} << 20;
    std::size_t line = std::size_t{1} << 20;  // bytes in one line
    std::size_t nodes = 5000;                 // the reference included
    std::size_t parts = 100'000;
};

// An error or a warning with its place in the text.
struct Message {
    bool is_warning = false;
    ErrorKind kind = ErrorKind::syntax;
    std::string text;
    std::vector<std::string> names;
    std::size_t line = 0;    // counted from 1, 0 when the message is about the whole text
    std::size_t column = 0;  // in characters, counted from 1
    std::string excerpt;     // the line, or the part of a long line around the column
    std::string marker;      // blanks and a caret below the column
};

inline constexpr std::size_t most_errors = 20;
inline constexpr std::size_t most_warnings = 100;

struct ReadResult {
    std::optional<Circuit> circuit;  // absent when there is at least one error
    std::vector<Message> messages;   // in the order of the text, at most most_errors and most_warnings
    std::size_t omitted_errors = 0;  // how many more there were
    std::size_t omitted_warnings = 0;
};

// Reads a netlist. Problems of the text are returned and never thrown.
ReadResult read_netlist(std::string_view text, const ReadLimits& limits = {});

// "file:line:column: error: text", then the excerpt and the marker, each on its own line, without a final line end.
std::string format_message(const Message& message, std::string_view file);

// read_netlist() turns the result into an equal circuit. Parameters are written as the numbers they stand for.
std::string write_netlist(const Circuit& circuit);

}  // namespace nodewise
