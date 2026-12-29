#include "decoder.hpp"

namespace hook::detail {

namespace {

// One letter for each opcode. "M" stands for the byte ModR/M with everything that belongs to it.
//
//   .  nothing           m  M               !  not known
//   b  1 byte            B  M, 1 byte       P  prefix or escape, handled elsewhere
//   z  2 or 4 bytes      Z  M, 2 or 4       x  nothing, only in 32-bit mode
//   v  2, 4 or 8 bytes                      y  1 byte, only in 32-bit mode
//   o  an address        p  far address     Y  M, 1 byte, only in 32-bit mode
//   e  enter             k  M, always a register
//   j  jump if, 1 byte   J  jump if, 4      s  jump, 1 byte    g  jump, 4 bytes    c  call, 4 bytes
//   r  return            R  return, 2       t  trap            u  trap with M
//   C D F G H I T        groups in which M selects the instruction
//   n q                  depend on a prefix
constexpr char one_byte[] =
    "mmmmbzxxmmmmbzxP"  // 00
    "mmmmbzxxmmmmbzxx"  // 10
    "mmmmbzPxmmmmbzPx"  // 20
    "mmmmbzPxmmmmbzPx"  // 30
    "................"  // 40
    "................"  // 50
    "xxPmPPPPzZbB...."  // 60
    "jjjjjjjjjjjjjjjj"  // 70
    "BZYBmmmmmmmmmmmP"  // 80
    "..........p....."  // 90
    "oooo....bz......"  // A0
    "bbbbbbbbvvvvvvvv"  // B0
    "BBRrPPCDe.Rrtbxr"  // C0
    "mmmmyy!.mmmmmmmm"  // D0
    "jjjjbbbbcgps...."  // E0
    "P.PPt.GH......FI";  // F0

constexpr char two_bytes[] =
    "mmmm!.....!t!m.B"  // 0F 00
    "mmmmmmmmmmmmmmmm"  // 0F 10
    "kkkk!!!!mmmmmmmm"  // 0F 20
    "......!.P!P!!!!!"  // 0F 30
    "mmmmmmmmmmmmmmmm"  // 0F 40
    "mmmmmmmmmmmmmmmm"  // 0F 50
    "mmmmmmmmmmmmmmmm"  // 0F 60
    "BBBBmmm.nn!!mmmm"  // 0F 70
    "JJJJJJJJJJJJJJJJ"  // 0F 80
    "mmmmmmmmmmmmmmmm"  // 0F 90
    "...mBm!!...mBmmm"  // 0F A0
    "mmmmmmmmquTmmmmm"  // 0F B0
    "mmBmBBBm........"  // 0F C0
    "mmmmmmmmmmmmmmmm"  // 0F D0
    "mmmmmmmmmmmmmmmm"  // 0F E0
    "mmmmmmmmmmmmmmmu"; // 0F F0

static_assert(sizeof one_byte == 257 && sizeof two_bytes == 257);

class Decoder {
public:
    Decoder(const std::uint8_t* bytes, std::size_t available, Mode mode)
        : bytes_(bytes), limit_(available < longest_instruction ? available : longest_instruction),
          short_input_(available < longest_instruction), mode_(mode) {}

    Instruction run() {
        if (instruction() && position_ <= limit_) {
            result_.length = static_cast<std::uint8_t>(position_);
            return result_;
        }
        Instruction failed;
        failed.truncated = position_ > limit_ && short_input_;
        return failed;
    }

private:
    bool x64() const { return mode_ == Mode::x64; }

    // Bytes behind the end read as zero; run() sees that the position is too large.
    std::uint8_t peek() const { return position_ < limit_ ? bytes_[position_] : 0; }
    std::uint8_t take() {
        const std::uint8_t byte = peek();
        ++position_;
        return byte;
    }
    void skip(std::size_t count) { position_ += count; }
    std::uint8_t here() const { return static_cast<std::uint8_t>(position_ < 255 ? position_ : 255); }

    bool prefixes() {
        for (; position_ < limit_; ++position_) {
            const std::uint8_t byte = peek();
            if (byte == 0x66) {
                operand_size_ = true;
            } else if (byte == 0x67) {
                address_size_ = true;
            } else if (byte == 0xf2 || byte == 0xf3) {
                repeat_ = byte;
            } else if (byte == 0xf0) {
                lock_ = true;
            } else if (byte != 0x26 && byte != 0x2e && byte != 0x36 && byte != 0x3e && byte != 0x64 && byte != 0x65) {
                break;
            }
        }
        if (x64() && (peek() & 0xf0) == 0x40) {
            rex_ = take();
            // Another prefix behind it makes it ineffective. No compiler does this.
            const std::uint8_t byte = peek();
            if ((byte & 0xf0) == 0x40 || byte == 0x66 || byte == 0x67 || byte == 0xf2 || byte == 0xf3 || byte == 0xf0 ||
                byte == 0x26 || byte == 0x2e || byte == 0x36 || byte == 0x3e || byte == 0x64 || byte == 0x65) {
                return false;
            }
        }
        return true;
    }

    bool wide() const { return (rex_ & 8) != 0; }
    std::size_t immediate_size() const { return operand_size_ && !wide() ? 2 : 4; }

    // The byte ModR/M, the byte SIB and the offset.
    std::uint8_t operand() {
        result_.modrm = here();
        const std::uint8_t modrm = take();
        const int mod = modrm >> 6;
        const int rm = modrm & 7;
        if (mod == 3) {
            return modrm;
        }
        if (!x64() && address_size_) {
            skip(mod == 1 ? 1 : mod == 2 || rm == 6 ? 2 : 0);
            return modrm;
        }
        int base = rm;
        if (rm == 4) {
            base = take() & 7;
        }
        if (mod == 0 && base == 5) {
            if (x64() && rm == 5) {
                result_.rip_offset = here();
                result_.fixed = address_size_;  // the sum would be cut to 32 bits
            }
            skip(4);
        } else {
            skip(mod == 1 ? 1 : mod == 2 ? 4 : 0);
        }
        return modrm;
    }

    bool relative(Flow flow, std::uint8_t size) {
        // With the prefix 66, processors of different vendors disagree or cut the address.
        if (operand_size_ && !(wide() && size == 4)) {
            return false;
        }
        result_.flow = flow;
        result_.distance = here();
        result_.distance_size = size;
        skip(size);
        return true;
    }

    // VEX and EVEX: the opcodes of map 1 are the ones of 0F, but with fewer exceptions.
    bool vector_instruction(int map, bool evex) {
        if (operand_size_ || repeat_ != 0 || lock_ || rex_ != 0) {
            return false;
        }
        result_.opcode = here();
        const std::uint8_t opcode = take();
        if (map == 1) {
            const char kind = evex && opcode >= 0x78 && opcode <= 0x7b ? 'm' : two_bytes[opcode];
            if (kind == '.') {
                return opcode == 0x77 && !evex;
            }
            if (kind != 'm' && kind != 'B') {
                return false;
            }
            operand();
            skip(kind == 'B' ? 1 : 0);
            return true;
        }
        if (map == 2 || map == 3 || (evex && (map == 5 || map == 6))) {
            operand();
            skip(map == 3 ? 1 : 0);
            return true;
        }
        return false;
    }

    bool escape(std::uint8_t opcode) {
        switch (opcode) {
        case 0x0f: {
            result_.opcode = here();
            const std::uint8_t second = take();
            if (second == 0x38 || second == 0x3a) {
                result_.opcode = here();
                take();
                operand();
                skip(second == 0x3a ? 1 : 0);
                return true;
            }
            return by_kind(two_bytes[second], second);
        }
        case 0xc4:
        case 0xc5: {
            if (!x64() && (peek() & 0xc0) != 0xc0) {
                operand();  // LES, LDS
                return true;
            }
            const int map = opcode == 0xc5 ? 1 : peek() & 0x1f;
            skip(opcode == 0xc5 ? 1 : 2);
            return vector_instruction(map, false);
        }
        case 0x62: {
            if (!x64() && (peek() & 0xc0) != 0xc0) {
                operand();  // BOUND
                return true;
            }
            const std::uint8_t first = take();
            const std::uint8_t second = take();
            take();
            return (first & 8) == 0 && (second & 4) != 0 && vector_instruction(first & 7, true);
        }
        case 0x8f:
            return (operand() & 0x38) == 0;  // POP; the others are XOP
        default:
            return false;
        }
    }

    bool by_kind(char kind, std::uint8_t opcode) {
        switch (kind) {
        case '.':
            return true;
        case 'b':
            skip(1);
            return true;
        case 'z':
            skip(immediate_size());
            return true;
        case 'v':
            skip(wide() ? 8 : immediate_size());
            return true;
        case 'o':
            skip(x64() ? (address_size_ ? 4 : 8) : (address_size_ ? 2 : 4));
            return true;
        case 'e':
            skip(3);
            return true;
        case 'm':
            operand();
            return true;
        case 'B':
            operand();
            skip(1);
            return true;
        case 'Z':
            operand();
            skip(immediate_size());
            return true;
        case 'k':
            result_.modrm = here();
            skip(1);
            return true;
        case 'x':
            return !x64();
        case 'y':
            skip(1);
            return !x64();
        case 'Y':
            operand();
            skip(1);
            return !x64();
        case 'p':
            skip(immediate_size() + 2);
            result_.fixed = true;
            result_.flow = opcode == 0xea ? Flow::end : Flow::next;
            return !x64();
        case 'j':
            return relative(Flow::conditional, 1);
        case 'J':
            return relative(Flow::conditional, 4);
        case 's':
            return relative(Flow::jump, 1);
        case 'g':
            return relative(Flow::jump, 4);
        case 'c':
            return relative(Flow::call, 4);
        case 'r':
        case 'R':
            skip(kind == 'R' ? 2 : 0);
            result_.flow = Flow::end;
            return !operand_size_;
        case 't':
            result_.flow = Flow::end;
            return true;
        case 'u':
            operand();
            result_.flow = Flow::end;
            return true;
        case 'n':  // VMREAD, VMWRITE; with a prefix other instructions with other lengths
            operand();
            return !operand_size_ && repeat_ == 0;
        case 'q':  // POPCNT
            operand();
            return repeat_ == 0xf3;
        case 'T': {  // BT, BTS, BTR, BTC with a number
            const std::uint8_t modrm = operand();
            skip(1);
            return (modrm >> 3 & 7) >= 4;
        }
        case 'C': {  // MOV, XABORT
            const std::uint8_t modrm = operand();
            skip(1);
            return (modrm & 0x38) == 0 || modrm == 0xf8;
        }
        case 'D': {  // MOV, XBEGIN
            const std::uint8_t modrm = operand();
            skip(immediate_size());
            result_.fixed = result_.fixed || modrm == 0xf8;
            return (modrm & 0x38) == 0 || modrm == 0xf8;
        }
        case 'F':  // INC, DEC
            return (operand() >> 3 & 7) <= 1;
        case 'G':  // TEST with 1 byte, NOT, NEG, ...
        case 'H':  // TEST with 2 or 4 bytes, NOT, NEG, ...
            if ((operand() >> 3 & 7) <= 1) {
                skip(kind == 'G' ? 1 : immediate_size());
            }
            return true;
        case 'I':
            return group_ff();
        default:
            return false;
        }
    }

    bool group_ff() {
        const std::uint8_t modrm = operand();
        const int kind = modrm >> 3 & 7;
        const bool far_pointer = kind == 3 || kind == 5;
        if (kind == 2 || kind == 4) {
            result_.flow = kind == 2 ? Flow::call_indirect : Flow::jump_indirect;
            return !operand_size_ || wide();
        }
        if (far_pointer) {
            result_.fixed = true;
            result_.flow = kind == 5 ? Flow::end : Flow::next;
        }
        return kind != 7 && !(far_pointer && modrm >= 0xc0);
    }

    bool instruction() {
        if (!prefixes()) {
            return false;
        }
        result_.opcode = here();
        const std::uint8_t opcode = take();
        const char kind = one_byte[opcode];
        return kind == 'P' ? escape(opcode) : by_kind(kind, opcode);
    }

    const std::uint8_t* bytes_;
    std::size_t limit_;
    bool short_input_;
    Mode mode_;
    std::size_t position_ = 0;
    bool operand_size_ = false;
    bool address_size_ = false;
    bool lock_ = false;
    std::uint8_t repeat_ = 0;
    std::uint8_t rex_ = 0;
    Instruction result_;
};

}  // namespace

Instruction decode(const std::uint8_t* bytes, std::size_t available, Mode mode) noexcept {
    return Decoder(bytes, available, mode).run();
}

std::uint64_t destination(const std::uint8_t* bytes, const Instruction& instruction, std::uint64_t address,
                          Mode mode) noexcept {
    std::int64_t distance = 0;
    if (instruction.distance_size == 1) {
        distance = static_cast<std::int8_t>(bytes[instruction.distance]);
    } else {
        std::uint32_t value = 0;
        for (int i = 3; i >= 0; --i) {
            value = value << 8 | bytes[instruction.distance + i];
        }
        distance = static_cast<std::int32_t>(value);
    }
    const std::uint64_t result = address + instruction.length + static_cast<std::uint64_t>(distance);
    return mode == Mode::x64 ? result : result & 0xffffffffU;
}

}  // namespace hook::detail
