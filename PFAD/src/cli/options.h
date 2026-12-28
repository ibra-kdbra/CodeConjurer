// The command line.
#pragma once

#include "report/inspector.h"
#include "trace/tracer.h"

#include <optional>
#include <stdexcept>
#include <string>
#include <sys/types.h>
#include <vector>

namespace calltrace {

struct Options {
    enum class Action { Trace, List, Help, Version };
    enum class Color { Auto, Always, Never };

    Action action = Action::Trace;
    std::string outputFile;  // empty: standard error, or standard output for a list
    bool json = false;
    bool count = false;
    bool types = true;
    bool addresses = false;
    Color color = Color::Auto;
    std::vector<std::string> functions;
    std::vector<std::string> excludedFunctions;
    std::vector<std::string> files;
    std::vector<std::string> excludedFiles;
    InspectionSettings inspection;
    TraceSettings trace;
    std::optional<pid_t> process;
    std::string program;
    std::vector<std::string> arguments;  // without the name of the program
};

class UsageError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// `arguments` without the name of the tool. Throws UsageError.
Options parseOptions(const std::vector<std::string>& arguments);
std::string helpText();

}  // namespace calltrace
