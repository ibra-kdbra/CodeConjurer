#pragma once

#include "bytecode/program.h"
#include "runtime/runtime.h"
#include "syntax/tree.h"

namespace jsteps {

// The two ways to run a program. The output of the script goes to `output`, and
// messages, traces and the report of an uncaught exception to `messages`. The
// result is false if the script ended with an exception. Throws LimitReached
// and FileError.
bool interpret(const SyntaxTree& tree, const RunOptions& options, Output& output, Output& messages);
// The program must have passed checkProgram(). With its source text the report
// shows the line of an error.
bool execute(const Program& program, const SourceText* source, const RunOptions& options, Output& output,
             Output& messages);

}  // namespace jsteps
