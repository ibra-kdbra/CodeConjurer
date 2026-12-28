// Finds the file that belongs to the name of a program.
#pragma once

#include <stdexcept>
#include <string>

namespace calltrace {

class SearchError : public std::runtime_error {
public:
    SearchError(const std::string& text, int status) : std::runtime_error(text), status(status) {}
    int status;  // for the end of the tool, as in a shell
};

// A name without a slash is searched in the directories of `searchPath`, which are separated by colons.
// Throws SearchError if there is no such program, or if it must not be executed.
std::string findProgram(const std::string& name, const std::string& searchPath);

}  // namespace calltrace
