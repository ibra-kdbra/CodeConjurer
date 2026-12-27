#pragma once

#include "options.hpp"

namespace app {

enum ExitCode { exit_complete = 0, exit_internal = 1, exit_usage = 2, exit_stopped = 3, exit_files = 4 };

// Runs seq, info, scan or random and returns the exit code. Errors that end the program come as exceptions.
int run_command(const Options& options);

}  // namespace app
