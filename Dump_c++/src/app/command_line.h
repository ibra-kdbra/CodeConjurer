// What the person who started the program wants.
#pragma once

#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "../core/comparison.h"
#include "../core/report.h"

namespace abidump {

/// The arguments make no sense. The text names the wrong one.
class UsageError : public std::runtime_error {
public:
    explicit UsageError(const std::string& what) : std::runtime_error(what) {}
};

struct CommandLine {
    enum class Command { help, version, symbols, vtables, classes, diff };
    Command command = Command::help;
    std::string file;
    std::string new_file;  ///< for diff
    std::optional<std::string> filter;
    bool ignore_case = false, plain_text = false, json = false, no_demangle = false;
    SymbolOptions symbols;
    TableOptions tables;
    ClassOptions classes;
    CompareOptions compare;
};

/// `arguments` without the name of the program. Throws UsageError.
CommandLine parse_command_line(const std::vector<std::string>& arguments);

const char* help_text();

}  // namespace abidump
