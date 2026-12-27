#ifndef GENX_CLI_H
#define GENX_CLI_H

#include "random.h"

#include <ostream>
#include <string>
#include <vector>

namespace genx {

enum ExitCode { EXIT_OK = 0, EXIT_RUNTIME = 1, EXIT_USAGE = 2 };

// The whole program without main(): arguments (UTF-8, program name left out) in, exit code out.
// While generating, out receives the passwords, one per line, and nothing else.
int runCli(const std::vector<std::string> &arguments, std::ostream &out, std::ostream &err, RandomSource &source);

} // namespace genx

#endif
