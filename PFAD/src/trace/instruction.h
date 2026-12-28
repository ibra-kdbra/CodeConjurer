// Executing the instruction under a breakpoint without taking the breakpoint out.
//
// While a breakpoint is removed, other threads could run past it unnoticed. Therefore the few instructions that
// usually stand at such places are carried out by the tracer itself, and most others in a copy at another address.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <sys/user.h>

namespace calltrace {

constexpr std::size_t longestInstruction = 15;
using CodeBytes = std::array<std::uint8_t, 16>;

// Reads and writes 4 or 8 bytes of the program. Fails where the program itself could not do it.
struct DataAccess {
    std::function<bool(std::uint64_t address, std::uint64_t value, std::size_t size)> write;
    std::function<std::optional<std::uint64_t>(std::uint64_t address, std::size_t size)> read;
};

// Changes the registers as the instruction would do. False if it is none of the known ones; then nothing is changed.
bool emulateInstruction(const CodeBytes& code, std::uint64_t address, user_regs_struct& registers,
                        const DataAccess& data);

struct Relocation {
    // Position of a 32-bit distance to data, counted from the next instruction, that must be corrected in a copy.
    std::optional<std::size_t> distanceAt;
    // An indirect call: the return address on the stack must be corrected afterwards.
    bool isCall = false;
};

// Nothing if the instruction only works at its own place, or is unknown.
std::optional<Relocation> analyzeForCopy(const CodeBytes& code);

}  // namespace calltrace
