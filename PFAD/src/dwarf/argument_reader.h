// Finds arguments and results in the registers and the memory of a stopped thread.
#pragma once

#include "dwarf/program.h"
#include "values/memory.h"
#include "values/registers.h"

namespace calltrace {

struct Moment {
    const Registers& registers;
    const Memory& memory;
    std::uint64_t loadBias = 0;
};

// The place of an argument when the first instruction of the function has not run yet.
Place placeOfArgument(const Function& function, const Parameter& parameter, const Moment& moment);
// The place of the result directly after the return.
Place placeOfResult(const Signature& signature, const Moment& moment);
// Whole number in an argument, for lengths; nothing for other types.
std::optional<std::uint64_t> wholeNumber(TypePtr type, const Place& place);

}  // namespace calltrace
