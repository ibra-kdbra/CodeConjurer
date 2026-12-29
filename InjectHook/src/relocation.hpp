// Moves the first instructions of a function to another place.
//
// Like the decoder this works on bytes only: the addresses are numbers, and nothing is read from or
// written to them.
#pragma once

#include "decoder.hpp"

namespace hook::detail {

constexpr std::size_t jump_size = 5;  // E9 and a distance of 32 bits
constexpr std::size_t most_moved = jump_size - 1 + longest_instruction;
constexpr std::size_t relay_size = 16;
constexpr std::size_t moved_limit = 112;  // space for the moved instructions

enum class Obstacle : std::uint8_t {
    none,
    not_readable,     // the memory ends before enough instructions were found
    unknown,          // an instruction is not known
    too_short,        // the function ends before enough bytes were found
    breakpoint,       // the function begins with a breakpoint
    fixed,            // an instruction cannot have the same effect at another place
    call_inside,      // a call would return into the overwritten bytes
    jump_inside,      // the function jumps into the overwritten bytes
};

// The instructions at the beginning of a function that a jump would overwrite.
struct Beginning {
    Mode mode = Mode::x64;
    std::uint8_t count = 0;
    std::uint8_t size = 0;  // of all of them together
    Instruction instructions[jump_size];
    std::uint8_t offsets[jump_size] = {};
    Obstacle obstacle = Obstacle::none;
    std::size_t obstacle_offset = 0;
};

// Looks at a function that is located at an address. With "move" false only the number of bytes
// matters, not whether the instructions can be moved.
Beginning examine(const std::uint8_t* code, std::size_t available, std::uint64_t address, Mode mode,
                  bool move) noexcept;

// Does the code at an address jump back to a place between "low" and this address? Then it is no
// function of its own: a loop can begin with a jump to its condition.
bool jumps_back(const std::uint8_t* code, std::size_t available, std::uint64_t address, std::uint64_t low, Mode mode) noexcept;

// Makes the range low..high smaller, so that a copy at every address in it reaches all data that the
// instructions address relative to the instruction pointer. The range can become empty.
void limit_place(const std::uint8_t* code, const Beginning& beginning, std::uint64_t address, std::uint64_t& low,
                 std::uint64_t& high) noexcept;

struct Moved {
    std::uint8_t size = 0;  // 0: something is out of reach
    std::uint8_t offsets[jump_size] = {};
};

// Writes instructions with the same effect, and a jump to the rest of the function. "out" has
// moved_limit bytes and will be executed at the address "place".
Moved move(const std::uint8_t* code, const Beginning& beginning, std::uint64_t address, std::uint8_t* out,
           std::uint64_t place) noexcept;

// Writes a jump to any address; "out" has relay_size bytes and will be executed at "place".
void write_relay(std::uint8_t* out, std::uint64_t place, std::uint64_t to, Mode mode) noexcept;

// Writes the jump of jump_size bytes. Returns false if the destination is too far away.
bool write_jump(std::uint8_t* out, std::uint64_t place, std::uint64_t to, Mode mode) noexcept;

}  // namespace hook::detail
