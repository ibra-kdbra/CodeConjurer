// Where arguments and results are at the moment of a call: the System V calling convention for x86-64.
#pragma once

#include "values/type.h"

#include <cstdint>
#include <vector>

namespace calltrace {

// A piece of a value in one register (numbering of Registers) or, rarely, on the stack.
struct RegisterPart {
    static constexpr unsigned onStack = ~0u;

    unsigned number = 0;
    std::uint64_t offset = 0;  // in the value
    std::uint64_t size = 0;
    std::uint64_t stackOffset = 0;  // for onStack, counted like PassedValue::stackOffset
};

struct PassedValue {
    enum class Kind {
        Nothing,      // an empty class or void: no register and no place on the stack is used
        InRegisters,  // parts
        OnStack,      // stackOffset, counted from the first byte behind the return address
        AddressInRegister,  // parts has one entry; the value is where it points to
        AddressOnStack,
    };
    Kind kind = Kind::Nothing;
    std::vector<RegisterPart> parts;
    std::uint64_t stackOffset = 0;
};

struct CallLayout {
    std::vector<PassedValue> arguments;
    PassedValue result;  // at the moment of the return
};

enum class CompilerFamily { Gcc, Clang };

CallLayout layoutCall(TypePtr result, const std::vector<TypePtr>& arguments, CompilerFamily compiler);

}  // namespace calltrace
