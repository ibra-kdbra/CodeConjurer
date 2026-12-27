#ifndef JSONCONV_ARGUMENTS_HPP
#define JSONCONV_ARGUMENTS_HPP

#include <jsonconverter/read.hpp>
#include <jsonconverter/write.hpp>

#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace jsonconv {

enum class Format { json, json_lines, csv };

/// The command line in a form the commands can work with.
struct Arguments {
    std::string command;
    std::vector<std::string> operands;  // everything that is neither the command nor an option

    jsonconverter::ReadOptions reading;
    jsonconverter::WriteOptions writing;
    std::optional<std::string> output;
    bool in_place = false;
    bool raw = false;
    bool value_is_text = false;
    bool numbers = false;
    std::optional<Format> from;
    std::optional<Format> to;

    bool help = false;
    bool version = false;
};

/// The command line does not make sense.
class UsageError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

/// Throws a UsageError for unknown commands and options, for options that the command does not
/// have, and for a wrong number of operands.
Arguments parse_arguments(const std::vector<std::string>& words);

std::string_view help_text() noexcept;

}  // namespace jsonconv

#endif
