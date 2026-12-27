#pragma once

#include "bytecode/program.h"
#include "syntax/tree.h"

namespace jsteps {

// Translates a syntax tree into bytecode. Throws SyntaxFault with a position if
// one function needs more than `limit` registers or instructions, and LimitReached
// if the budget of the tree is used up.
Program compileProgram(const SyntaxTree& tree, std::uint32_t limit = kMaxPerFunction);

}  // namespace jsteps
