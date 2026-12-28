// The registers of an x86-64 processor in the numbering of DWARF, as far as they can hold arguments and results.
#pragma once

#include <array>
#include <cstdint>

namespace calltrace {

struct Registers {
    enum Number : unsigned { rax, rdx, rcx, rbx, rsi, rdi, rbp, rsp, r8, r9, r10, r11, r12, r13, r14, r15, rip };
    static constexpr unsigned firstVector = 17;  // xmm0
    static constexpr unsigned firstX87 = 33;     // st0

    std::array<std::uint64_t, 17> general{};
    std::array<std::array<std::uint8_t, 64>, 16> vector{};  // xmm, ymm and zmm share these places
    std::array<std::array<std::uint8_t, 16>, 8> x87{};
};

}  // namespace calltrace
