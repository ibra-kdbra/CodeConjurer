#include "relocation.hpp"

namespace hook::detail {

namespace {

constexpr std::size_t scan_limit = 4096;
constexpr std::uint64_t reach = 0x7fffff00;  // a little less than 2 GiB

bool ends_flow(const Instruction& instruction) {
    return instruction.flow == Flow::end || instruction.flow == Flow::jump || instruction.flow == Flow::jump_indirect;
}

bool is_relative_jump(const Instruction& instruction) {
    return instruction.flow == Flow::jump || instruction.flow == Flow::conditional;
}

// Is the address of this call or jump computed with the stack pointer?
bool uses_stack_pointer(const std::uint8_t* bytes, const Instruction& instruction, Mode mode) {
    const std::uint8_t modrm = bytes[instruction.modrm];
    const bool extended = mode == Mode::x64 && instruction.opcode > 0 && (bytes[instruction.opcode - 1] & 0xf1) == 0x41;
    if ((modrm & 7) != 4 || extended) {
        return false;
    }
    return modrm >= 0xc0 || (bytes[instruction.modrm + 1] & 7) == 4;
}

// Can this jump lead to one of several places in the same function, as "switch" does it with a table?
// Its address is then in a register or in a table with an index. The jumps of import tables and of
// virtual functions read one certain place in the memory.
bool can_use_table(const std::uint8_t* bytes, const Instruction& instruction, Mode mode) {
    if (instruction.flow != Flow::jump_indirect || instruction.modrm == 0) {
        return false;
    }
    const std::uint8_t modrm = bytes[instruction.modrm];
    if (modrm >= 0xc0) {
        return true;
    }
    if ((modrm & 7) != 4) {
        return false;
    }
    const std::uint8_t before = instruction.opcode > 0 ? bytes[instruction.opcode - 1] : std::uint8_t{0};
    const bool extended = mode == Mode::x64 && (before & 0xf2) == 0x42;
    return (bytes[instruction.modrm + 1] >> 3 & 7) != 4 || extended;
}

// Follows the code of a function in the order of the addresses, as far as it is known that it
// belongs to the function.
class Walk {
public:
    enum class Tables { ignore, follow };

    // With Tables::follow, the walk goes on behind a jump that can use a table: the cases are there.
    // Nothing tells where the last one ends, so the next functions can follow. See certain().
    Walk(std::uint64_t address, Mode mode, Tables tables) : address_(address), mode_(mode), tables_(tables) {}

    // Takes over an instruction. Returns false if the walk ends here.
    bool step(const std::uint8_t* bytes, const Instruction& instruction) {
        if (certain_ && is_relative_jump(instruction)) {
            const std::uint64_t target = offset_of(bytes, instruction);
            if (target < scan_limit && target > furthest_) {
                furthest_ = target;
            }
        }
        table_ = table_ || (tables_ == Tables::follow && can_use_table(bytes, instruction, mode_));
        position_ += instruction.length;
        certain_ = certain_ && (!ends_flow(instruction) || furthest_ >= position_);
        return certain_ || table_;
    }

    // Does the code at the position certainly belong to the function?
    bool certain() const { return certain_; }

    // The distance of the destination from the beginning of the function.
    std::uint64_t offset_of(const std::uint8_t* bytes, const Instruction& instruction) const {
        const std::uint64_t target = destination(bytes, instruction, address_ + position_, mode_) - address_;
        return mode_ == Mode::x64 ? target : target & 0xffffffffU;
    }

    std::size_t position() const { return position_; }

private:
    std::uint64_t address_;
    Mode mode_;
    Tables tables_;
    std::size_t position_ = 0;
    std::uint64_t furthest_ = 0;
    bool certain_ = true;
    bool table_ = false;
};

class Writer {
public:
    Writer(std::uint8_t* out, std::uint64_t place, Mode mode) : out_(out), place_(place), mode_(mode) {}

    void byte(unsigned value) { out_[size_++] = static_cast<std::uint8_t>(value); }
    void number(std::uint64_t value, int bytes) {
        for (int i = 0; i < bytes; ++i) {
            byte(static_cast<unsigned>(value >> (8 * i) & 0xff));
        }
    }
    void copy(const std::uint8_t* bytes, std::size_t count) {
        for (std::size_t i = 0; i < count; ++i) {
            byte(bytes[i]);
        }
    }

    // The distance from the end of an instruction that is "length" bytes behind the current position.
    bool distance(std::uint64_t to, std::size_t length, std::uint64_t& result) const {
        result = to - (place_ + size_ + length);
        return mode_ == Mode::x86 || result + 0x80000000U <= 0xffffffffU;
    }

    void jump(std::uint64_t to) {
        std::uint64_t far = 0;
        if (distance(to, jump_size, far)) {
            byte(0xe9);
            number(far, 4);
        } else {
            far_jump(to);
        }
    }
    void far_jump(std::uint64_t to) {  // jmp [rip + 0], and the address behind it
        byte(0xff);
        byte(0x25);
        number(0, 4);
        number(to, 8);
    }

    std::size_t size() const { return size_; }
    std::uint8_t* data() { return out_; }

private:
    std::uint8_t* out_;
    std::uint64_t place_;
    Mode mode_;
    std::size_t size_ = 0;
};

// An instruction that is copied, with its offset to the instruction pointer corrected.
bool copy_corrected(Writer& writer, const std::uint8_t* bytes, const Instruction& instruction, std::uint64_t address) {
    const std::size_t begin = writer.size();
    std::uint64_t offset = 0;
    if (instruction.rip_offset != 0) {
        std::uint32_t old = 0;
        for (int i = 3; i >= 0; --i) {
            old = old << 8 | bytes[instruction.rip_offset + i];
        }
        const std::uint64_t data = address + instruction.length + static_cast<std::uint64_t>(std::int64_t{static_cast<std::int32_t>(old)});
        if (!writer.distance(data, instruction.length, offset)) {
            return false;
        }
    }
    writer.copy(bytes, instruction.length);
    if (instruction.rip_offset != 0) {
        for (std::size_t i = 0; i < 4; ++i) {
            writer.data()[begin + instruction.rip_offset + i] = static_cast<std::uint8_t>(offset >> (8 * i));
        }
    }
    return true;
}

// Jumps to the function, but with the address behind the old call as return address. So the
// function returns to the place where it would have returned without the hook.
bool write_call(Writer& writer, const std::uint8_t* bytes, const Instruction& instruction, std::uint64_t address, Mode mode) {
    const std::uint64_t return_address = address + instruction.length;
    std::size_t push = 0;
    if (mode == Mode::x86) {
        writer.byte(0x68);  // push imm32
        writer.number(return_address, 4);
    } else {
        writer.byte(0xff);  // push [rip + ...]
        writer.byte(0x35);
        push = writer.size();
        writer.number(0, 4);
    }
    const std::size_t begin = writer.size();
    if (instruction.flow == Flow::call) {
        writer.jump(destination(bytes, instruction, address, mode));
    } else {
        if (!copy_corrected(writer, bytes, instruction, address)) {
            return false;
        }
        std::uint8_t& modrm = writer.data()[begin + instruction.modrm];
        modrm = static_cast<std::uint8_t>((modrm & 0xc7) | 0x20);  // FF /2 is a call, FF /4 a jump
    }
    if (mode == Mode::x64) {
        writer.data()[push] = static_cast<std::uint8_t>(writer.size() - begin);
        writer.number(return_address, 8);
    }
    return true;
}

void write_conditional(Writer& writer, const std::uint8_t* bytes, const Instruction& instruction, std::uint64_t to) {
    std::uint8_t opcode = bytes[instruction.opcode];
    if ((opcode & 0xfc) == 0xe0) {
        // LOOP and JECXZ exist only with a distance of one byte.
        writer.copy(bytes, instruction.opcode + std::size_t{1});
        writer.byte(2);
        writer.byte(0xeb);
        const std::size_t distance = writer.size();
        writer.byte(0);
        writer.jump(to);
        writer.data()[distance] = static_cast<std::uint8_t>(writer.size() - distance - 1);
        return;
    }
    opcode &= 0x0f;
    std::uint64_t offset = 0;
    if (writer.distance(to, 6, offset)) {
        writer.byte(0x0f);
        writer.byte(0x80U | opcode);
        writer.number(offset, 4);
        return;
    }
    writer.byte(0x70U | (opcode ^ 1U));  // the opposite condition jumps over the far jump
    writer.byte(14);
    writer.far_jump(to);
}

}  // namespace

Beginning examine(const std::uint8_t* code, std::size_t available, std::uint64_t address, Mode mode, bool move) noexcept {
    Beginning result;
    result.mode = mode;
    Walk walk(address, mode, Walk::Tables::follow);
    const auto stop = [&](Obstacle obstacle, std::size_t offset) {
        result.obstacle = obstacle;
        result.obstacle_offset = offset;
        return result;
    };

    bool complete = false;
    bool goes_on = true;
    while (walk.position() < jump_size) {
        const std::size_t position = walk.position();
        if (complete) {
            return stop(Obstacle::too_short, position);
        }
        const Instruction instruction = decode(code + position, available - position, mode);
        if (instruction.length == 0) {
            return stop(instruction.truncated ? Obstacle::not_readable : Obstacle::unknown, position);
        }
        if (position == 0 && code[0] == 0xcc) {
            return stop(Obstacle::breakpoint, 0);
        }
        result.instructions[result.count] = instruction;
        result.offsets[result.count] = static_cast<std::uint8_t>(position);
        ++result.count;
        // Bytes behind a jump can belong to another function, even if the jump goes over them.
        goes_on = walk.step(code + position, instruction);
        complete = ends_flow(instruction);
        result.size = static_cast<std::uint8_t>(walk.position());
    }
    if (!move) {
        return result;
    }

    for (std::size_t i = 0; i < result.count; ++i) {
        const Instruction& instruction = result.instructions[i];
        const std::uint8_t* bytes = code + result.offsets[i];
        if (instruction.fixed) {
            return stop(Obstacle::fixed, result.offsets[i]);
        }
        if (instruction.flow == Flow::call_indirect) {
            if (i + 1 < result.count) {
                return stop(Obstacle::call_inside, result.offsets[i]);
            }
            if (uses_stack_pointer(bytes, instruction, mode)) {
                return stop(Obstacle::fixed, result.offsets[i]);
            }
        }
        if (is_relative_jump(instruction) &&
            destination(bytes, instruction, address + result.offsets[i], mode) - address < result.size) {
            return stop(Obstacle::jump_inside, result.offsets[i]);
        }
    }

    // A loop in the rest of the function can lead back as well. Another function can only jump to the
    // first instruction, to call this one; that is no obstacle.
    while (goes_on && walk.position() < scan_limit) {
        const std::size_t position = walk.position();
        const Instruction instruction = decode(code + position, available - position, mode);
        if (instruction.length == 0) {
            break;
        }
        if (is_relative_jump(instruction)) {
            const std::uint64_t to = walk.offset_of(code + position, instruction);
            if (to < result.size && (to > 0 || walk.certain())) {
                return stop(Obstacle::jump_inside, position);
            }
        }
        goes_on = walk.step(code + position, instruction);
    }
    return result;
}

bool jumps_back(const std::uint8_t* code, std::size_t available, std::uint64_t address, std::uint64_t low, Mode mode) noexcept {
    Walk walk(address, mode, Walk::Tables::ignore);
    for (bool goes_on = true; goes_on && walk.position() < scan_limit;) {
        const std::size_t position = walk.position();
        const Instruction instruction = decode(code + position, available - position, mode);
        if (instruction.length == 0) {
            return false;
        }
        if (is_relative_jump(instruction)) {
            const std::uint64_t to = destination(code + position, instruction, address + position, mode);
            if (to >= low && to < address) {
                return true;
            }
        }
        goes_on = walk.step(code + position, instruction);
    }
    return false;
}

void limit_place(const std::uint8_t* code, const Beginning& beginning, std::uint64_t address, std::uint64_t& low,
                 std::uint64_t& high) noexcept {
    const auto near_to = [&](std::uint64_t place) {
        const std::uint64_t first = place > reach ? place - reach : 0;
        const std::uint64_t last = place < ~std::uint64_t{0} - reach ? place + reach : ~std::uint64_t{0};
        low = low > first ? low : first;
        high = high < last ? high : last;
    };
    if (beginning.mode == Mode::x86) {
        return;
    }
    near_to(address);
    for (std::size_t i = 0; i < beginning.count; ++i) {
        const Instruction& instruction = beginning.instructions[i];
        if (instruction.rip_offset == 0) {
            continue;
        }
        const std::uint8_t* offset = code + beginning.offsets[i] + instruction.rip_offset;
        const std::uint32_t value = offset[0] | std::uint32_t{offset[1]} << 8 | std::uint32_t{offset[2]} << 16 | std::uint32_t{offset[3]} << 24;
        near_to(address + beginning.offsets[i] + instruction.length +
                static_cast<std::uint64_t>(std::int64_t{static_cast<std::int32_t>(value)}));
    }
}

Moved move(const std::uint8_t* code, const Beginning& beginning, std::uint64_t address, std::uint8_t* out,
           std::uint64_t place) noexcept {
    Moved result;
    Writer writer(out, place, beginning.mode);
    for (std::size_t i = 0; i < beginning.count; ++i) {
        const Instruction& instruction = beginning.instructions[i];
        const std::uint8_t* bytes = code + beginning.offsets[i];
        const std::uint64_t old_place = address + beginning.offsets[i];
        result.offsets[i] = static_cast<std::uint8_t>(writer.size());
        bool possible = true;
        switch (instruction.flow) {
        case Flow::jump:
            writer.jump(destination(bytes, instruction, old_place, beginning.mode));
            break;
        case Flow::conditional:
            write_conditional(writer, bytes, instruction, destination(bytes, instruction, old_place, beginning.mode));
            break;
        case Flow::call:
        case Flow::call_indirect:
            possible = write_call(writer, bytes, instruction, old_place, beginning.mode);
            break;
        default:
            possible = copy_corrected(writer, bytes, instruction, old_place);
            break;
        }
        if (!possible) {
            return {};
        }
    }
    writer.jump(address + beginning.size);
    result.size = static_cast<std::uint8_t>(writer.size());
    return result;
}

void write_relay(std::uint8_t* out, std::uint64_t place, std::uint64_t to, Mode mode) noexcept {
    Writer writer(out, place, mode);
    if (mode == Mode::x86) {
        writer.jump(to);
    } else {
        writer.far_jump(to);
    }
    while (writer.size() < relay_size) {
        writer.byte(0xcc);
    }
}

bool write_jump(std::uint8_t* out, std::uint64_t place, std::uint64_t to, Mode mode) noexcept {
    Writer writer(out, place, mode);
    std::uint64_t offset = 0;
    if (!writer.distance(to, jump_size, offset)) {
        return false;
    }
    writer.jump(to);
    return true;
}

}  // namespace hook::detail
