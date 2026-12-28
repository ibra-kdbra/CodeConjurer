#include "trace/instruction.h"

#include <cstring>

namespace calltrace {

namespace {

constexpr std::uint64_t flagCarry = 0x001;
constexpr std::uint64_t flagParity = 0x004;
constexpr std::uint64_t flagZero = 0x040;
constexpr std::uint64_t flagSign = 0x080;
constexpr std::uint64_t flagOverflow = 0x800;

bool conditionHolds(unsigned condition, std::uint64_t flags) {
    const bool sign = flags & flagSign;
    const bool overflow = flags & flagOverflow;
    bool result = false;
    switch (condition >> 1) {
        case 0: result = overflow; break;
        case 1: result = flags & flagCarry; break;
        case 2: result = flags & flagZero; break;
        case 3: result = flags & (flagCarry | flagZero); break;
        case 4: result = sign; break;
        case 5: result = flags & flagParity; break;
        case 6: result = sign != overflow; break;
        default: result = (flags & flagZero) || sign != overflow; break;
    }
    return result != static_cast<bool>(condition & 1);
}

template <typename T>
std::uint64_t signedAt(const CodeBytes& code, std::size_t position) {
    T value;
    std::memcpy(&value, code.data() + position, sizeof value);
    return static_cast<std::uint64_t>(static_cast<std::int64_t>(value));
}

unsigned long long& registerByNumber(user_regs_struct& registers, unsigned number) {
    switch (number & 15) {
        case 0: return registers.rax;
        case 1: return registers.rcx;
        case 2: return registers.rdx;
        case 3: return registers.rbx;
        case 4: return registers.rsp;
        case 5: return registers.rbp;
        case 6: return registers.rsi;
        case 7: return registers.rdi;
        case 8: return registers.r8;
        case 9: return registers.r9;
        case 10: return registers.r10;
        case 11: return registers.r11;
        case 12: return registers.r12;
        case 13: return registers.r13;
        case 14: return registers.r14;
        default: return registers.r15;
    }
}

// mov between two registers, or between a register and a variable in the frame of the function: what usually follows
// a call.
bool emulateMove(const CodeBytes& code, std::uint64_t address, user_regs_struct& registers, const DataAccess& data) {
    std::size_t position = 0;
    const unsigned rex = (code[0] & 0xf0) == 0x40 ? code[position++] : 0u;
    const std::uint8_t operation = code[position++];
    if (operation != 0x89 && operation != 0x8b) return false;
    const bool isStore = operation == 0x89;
    const std::size_t size = rex & 8 ? 8 : 4;
    const unsigned operands = code[position++];
    const unsigned mode = operands >> 6;
    const unsigned base = (operands & 7) + (rex & 1 ? 8 : 0);
    unsigned long long& value = registerByNumber(registers, (operands >> 3 & 7) + (rex & 4 ? 8 : 0));
    // Writing the lower half of a register clears the upper one.
    const auto narrowed = [size](std::uint64_t whole) { return size == 8 ? whole : whole & 0xffffffffu; };
    if (mode == 3) {
        unsigned long long& other = registerByNumber(registers, base);
        if (isStore) other = narrowed(value);
        else value = narrowed(other);
        registers.rip = address + position;
        return true;
    }
    if (mode == 0) return false;
    if ((operands & 7) == 4) {
        // Only a plain stack pointer, no index. The bit of the prefix would make r12 the index.
        if (base != 4 || (rex & 2) || code[position++] != 0x24) return false;
    } else if (base != 5) {
        return false;
    }
    std::uint64_t place = registerByNumber(registers, base);
    if (mode == 1) {
        place += signedAt<std::int8_t>(code, position);
        position += 1;
    } else {
        place += signedAt<std::int32_t>(code, position);
        position += 4;
    }
    if (isStore) {
        if (!data.write(place, narrowed(value), size)) return false;
    } else {
        const auto found = data.read(place, size);
        if (!found) return false;
        value = narrowed(*found);
    }
    registers.rip = address + position;
    return true;
}

}  // namespace

bool emulateInstruction(const CodeBytes& code, std::uint64_t address, user_regs_struct& registers,
                        const DataAccess& data) {
    const std::uint8_t first = code[0];
    // endbr64 marks a permitted target of indirect calls and does nothing else.
    if (first == 0xf3 && code[1] == 0x0f && code[2] == 0x1e && code[3] == 0xfa) {
        registers.rip = address + 4;
        return true;
    }
    if (first == 0x90) {
        registers.rip = address + 1;
        return true;
    }
    const bool extended = first == 0x41;
    const std::uint8_t operation = extended ? code[1] : first;
    if (operation >= 0x50 && operation <= 0x57) {  // push
        const std::uint64_t value = registerByNumber(registers, (operation & 7u) + (extended ? 8 : 0));
        if (!data.write(registers.rsp - 8, value, 8)) return false;
        registers.rsp -= 8;
        registers.rip = address + (extended ? 2 : 1);
        return true;
    }
    if (first == 0x9c) {
        // pushf. While single instructions are executed the processor would also store the flag for that, and the
        // program would switch it on when it takes its flags back.
        constexpr std::uint64_t neverStored = 0x30000;
        if (!data.write(registers.rsp - 8, registers.eflags & ~neverStored, 8)) return false;
        registers.rsp -= 8;
        registers.rip = address + 1;
        return true;
    }
    if (emulateMove(code, address, registers, data)) return true;
    if (first == 0xeb) {
        registers.rip = address + 2 + signedAt<std::int8_t>(code, 1);
        return true;
    }
    if (first == 0xe9) {
        registers.rip = address + 5 + signedAt<std::int32_t>(code, 1);
        return true;
    }
    if (first >= 0x70 && first <= 0x7f) {
        registers.rip = address + 2;
        if (conditionHolds(first & 15u, registers.eflags)) registers.rip += signedAt<std::int8_t>(code, 1);
        return true;
    }
    if (first == 0x0f && code[1] >= 0x80 && code[1] <= 0x8f) {
        registers.rip = address + 6;
        if (conditionHolds(code[1] & 15u, registers.eflags)) registers.rip += signedAt<std::int32_t>(code, 2);
        return true;
    }
    if (first == 0xe8) {
        if (!data.write(registers.rsp - 8, address + 5, 8)) return false;
        registers.rsp -= 8;
        registers.rip = address + 5 + signedAt<std::int32_t>(code, 1);
        return true;
    }
    if (first == 0xc3 || (first == 0xf3 && code[1] == 0xc3)) {
        const auto target = data.read(registers.rsp, 8);
        if (!target) return false;
        registers.rsp += 8;
        registers.rip = *target;
        return true;
    }
    return false;
}

std::optional<Relocation> analyzeForCopy(const CodeBytes& code) {
    std::size_t position = 0;
    bool shortAddresses = false;
    for (;; ++position) {
        if (position >= 5) return std::nullopt;
        const std::uint8_t byte = code[position];
        if (byte == 0x67) shortAddresses = true;
        const bool prefix = byte == 0x66 || byte == 0x67 || byte == 0xf0 || byte == 0xf2 || byte == 0xf3 ||
                            byte == 0x2e || byte == 0x36 || byte == 0x3e || byte == 0x26 || byte == 0x64 ||
                            byte == 0x65;
        if (!prefix) break;
    }
    if ((code[position] & 0xf0) == 0x40) ++position;  // REX

    Relocation result;
    // Position is that of the byte that describes the operands.
    const auto withOperands = [&]() -> std::optional<Relocation> {
        if ((code[position] & 0xc7) == 0x05) {  // relative to the instruction pointer
            if (shortAddresses || position + 5 > code.size()) return std::nullopt;
            result.distanceAt = position + 1;
        }
        return result;
    };

    const std::uint8_t operation = code[position++];
    switch (operation) {
        case 0xc5: position += 2; return withOperands();  // VEX with 2 bytes
        case 0xc4: position += 3; return withOperands();  // VEX with 3 bytes
        case 0x62: position += 4; return withOperands();  // EVEX
        case 0x0f: {
            const std::uint8_t second = code[position++];
            if (second == 0x38 || second == 0x3a) {
                ++position;
                return withOperands();
            }
            // System calls, traps, and instructions that wait or tell where they are.
            if (second == 0x05 || second == 0x07 || second == 0x0b || second == 0x34 || second == 0x35 ||
                second == 0xaa || second == 0xb9 || second == 0xff || (second >= 0x80 && second <= 0x8f))
                return std::nullopt;
            const bool plain = second == 0x06 || second == 0x08 || second == 0x09 || second == 0x0e ||
                               (second >= 0x30 && second <= 0x37) || second == 0x77 || second == 0xa0 ||
                               second == 0xa1 || second == 0xa2 || second == 0xa8 || second == 0xa9 ||
                               (second >= 0xc8 && second <= 0xcf);
            return plain ? result : withOperands();
        }
        case 0x63:
        case 0x69:
        case 0x6b:
        case 0xc0:
        case 0xc1:
        case 0xc6:
        case 0xc7:
        case 0xd0:
        case 0xd1:
        case 0xd2:
        case 0xd3:
        case 0xf6:
        case 0xf7:
        case 0xfe: return withOperands();
        case 0xff: {
            const unsigned kind = code[position] >> 3 & 7;
            if (kind == 3 || kind == 5 || kind == 7) return std::nullopt;
            result.isCall = kind == 2;
            return withOperands();
        }
        case 0x68:
        case 0x6a:
        case 0xa8:
        case 0xa9:
        case 0xc8:
        case 0xc9:
        case 0x98:
        case 0x99: return result;
        default: break;
    }
    if (operation < 0x40) {
        const unsigned kind = operation & 7;
        if (kind < 4) return withOperands();
        if (kind < 6) return result;
        return std::nullopt;
    }
    if (operation >= 0x50 && operation <= 0x5f) return result;
    if (operation >= 0x80 && operation <= 0x8e) return withOperands();
    if (operation >= 0x90 && operation <= 0x97) return result;
    if (operation >= 0xa0 && operation <= 0xaf) return result;
    if (operation >= 0xb0 && operation <= 0xbf) return result;
    if (operation >= 0xd8 && operation <= 0xdf) return withOperands();
    return std::nullopt;
}

}  // namespace calltrace
