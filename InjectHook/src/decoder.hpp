// Measures the instructions of x86 processors.
//
// Only what is needed to move an instruction is found out: its length, the parts that depend on
// its address, and what is executed after it. The decoder has no state and calls no system
// function, so both modes can be tested on every machine.
#pragma once

#include <cstddef>
#include <cstdint>

namespace hook::detail {

enum class Mode : std::uint8_t { x86, x64 };

enum class Flow : std::uint8_t {
    next,           // continues with the next instruction
    jump,           // relative jump
    conditional,    // relative jump or next instruction
    call,           // relative call
    jump_indirect,  // jump to an address in a register or in memory
    call_indirect,  // call of an address in a register or in memory
    end,            // return, trap: nothing after it is executed
};

struct Instruction {
    std::uint8_t length = 0;  // 0: not known, or it needs more bytes than there are
    Flow flow = Flow::next;
    bool truncated = false;           // needs more bytes than there are
    bool fixed = false;               // the length is known, but it cannot be moved
    std::uint8_t opcode = 0;          // position of the last byte of the opcode
    std::uint8_t modrm = 0;           // position of the byte behind the opcode, 0: none
    std::uint8_t distance = 0;        // position of the distance of a relative jump or call, 0: none
    std::uint8_t distance_size = 0;   // 1 or 4
    std::uint8_t rip_offset = 0;      // position of a 32-bit offset to the instruction pointer, 0: none
};

constexpr std::size_t longest_instruction = 15;

Instruction decode(const std::uint8_t* bytes, std::size_t available, Mode mode) noexcept;

// The destination of a relative jump or call at this address.
std::uint64_t destination(const std::uint8_t* bytes, const Instruction& instruction, std::uint64_t address,
                          Mode mode) noexcept;

}  // namespace hook::detail
