// Finds the directory in which the program starts.
#pragma once

#include <string>

#include "files/os.hpp"
#include "files/paths.hpp"

namespace app {

struct Start {
    files::Place place;
    std::string select;  // the entry to select, if the path was not a directory
};

// `argument` may be empty for the current directory. `shell_directory` is the value of PWD: it says over which links the
// user came here, and is used if it is true. Throws files::Failure.
Start find_start(files::Os& os, const std::string& argument, const std::string& shell_directory);

}  // namespace app
