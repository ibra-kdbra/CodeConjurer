#pragma once

#include "runtime/runtime.h"

#include <string>

namespace jsteps {

// Writes a text, a long one in pieces: it can be as large as the memory allows,
// and there should not be a second copy of it.
void writeText(Output& out, std::u16string_view units);

// Writes all arguments of console.log and the line end.
void writeLine(Runtime& runtime, Output& out, const Value* values, std::uint32_t count);

// A value as console.log shows it when it is part of something else: strings
// stand between quotes. Always one line. No script code runs. This is meant for
// messages and traces, so a long text is shortened, and nothing is ever raised.
std::string displayed(Runtime& runtime, Value value);

// The text that a function is converted to.
Value functionText(Runtime& runtime, const Object* function);

}  // namespace jsteps
