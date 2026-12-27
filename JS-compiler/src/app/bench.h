#pragma once

#include "app/command_line.h"
#include "base/source.h"

#include <memory>

namespace jsteps {

// Measures the programs of the command line, or the built-in ones, in both
// engines and prints a table. False if their results differ or a program fails.
// `current` is the program at work, for the report of a syntax error.
bool runBench(const CommandLine& line, std::shared_ptr<const SourceText>& current);

}  // namespace jsteps
