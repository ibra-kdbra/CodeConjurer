#include "../src/decoder.hpp"

#include <gtest/gtest.h>

#include <cstdint>
#include <random>
#include <sstream>
#include <string>
#include <vector>

using hook::detail::decode;
using hook::detail::destination;
using hook::detail::Flow;
using hook::detail::Instruction;
using hook::detail::longest_instruction;
using hook::detail::Mode;

namespace {

std::vector<std::uint8_t> parse(const std::string& text) {
    std::istringstream in(text);
    std::vector<std::uint8_t> result;
    for (unsigned value = 0; in >> std::hex >> value;) {
        result.push_back(static_cast<std::uint8_t>(value));
    }
    return result;
}

struct Known {
    const char* bytes;  // one complete instruction
    const char* text;
};

// Instructions that have the same length in both modes.
constexpr Known both[] = {
    {"c3", "ret"},
    {"c2 08 00", "ret 8"},
    {"c8 10 00 01", "enter 16, 1"},
    {"50", "push eax"},
    {"6a 05", "push 5"},
    {"68 01 02 03 04", "push imm32"},
    {"66 68 01 02", "push imm16"},
    {"00 c0", "add al, al"},
    {"04 01", "add al, 1"},
    {"05 01 02 03 04", "add eax, imm32"},
    {"66 05 01 02", "add ax, imm16"},
    {"8b 00", "mov eax, [eax]"},
    {"8b 40 10", "mov eax, [eax + 16]"},
    {"8b 80 01 02 03 04", "mov eax, [eax + disp32]"},
    {"8b 05 01 02 03 04", "mov eax, [disp32] or [rip + disp32]"},
    {"8b 04 08", "mov eax, [eax + ecx]"},
    {"8b 44 24 04", "mov eax, [esp + 4]"},
    {"8b 84 24 01 02 03 04", "mov eax, [esp + disp32]"},
    {"8b 04 25 01 02 03 04", "mov eax, [disp32] without base"},
    {"8b 44 25 00", "mov eax, [ebp + 0]"},
    {"b0 01", "mov al, 1"},
    {"b8 01 02 03 04", "mov eax, imm32"},
    {"66 b8 01 02", "mov ax, imm16"},
    {"c6 00 01", "mov byte [eax], 1"},
    {"c7 00 01 02 03 04", "mov dword [eax], imm32"},
    {"66 c7 00 01 02", "mov word [eax], imm16"},
    {"c7 44 24 04 01 02 03 04", "mov dword [esp + 4], imm32"},
    {"80 38 00", "cmp byte [eax], 0"},
    {"81 c1 01 02 03 04", "add ecx, imm32"},
    {"66 81 c1 01 02", "add cx, imm16"},
    {"83 ec 10", "sub esp, 16"},
    {"69 c0 01 02 03 04", "imul eax, eax, imm32"},
    {"6b c0 05", "imul eax, eax, 5"},
    {"f6 c0 01", "test al, 1"},
    {"f7 c0 01 02 03 04", "test eax, imm32"},
    {"66 f7 c0 01 02", "test ax, imm16"},
    {"f7 d8", "neg eax"},
    {"f6 d8", "neg al"},
    {"c1 e0 03", "shl eax, 3"},
    {"d1 e0", "shl eax, 1"},
    {"d9 c9", "fxch"},
    {"dd 44 24 04", "fld qword [esp + 4]"},
    {"e4 10", "in al, 16"},
    {"cd 80", "int 0x80"},
    {"f3 a4", "rep movsb"},
    {"f0 0f b1 0a", "lock cmpxchg [edx], ecx"},
    {"65 8b 00", "mov eax, gs:[eax]"},
    {"2e 8b 00", "mov eax, cs:[eax]"},
    {"0f 05", "syscall"},
    {"0f 0b", "ud2"},
    {"0f 1f 00", "nop [eax]"},
    {"0f 1f 44 00 00", "nop [eax + eax + 0]"},
    {"66 0f 1f 84 00 00 00 00 00", "nop word [eax + eax + 0]"},
    {"0f a2", "cpuid"},
    {"0f af c1", "imul eax, ecx"},
    {"0f b6 c0", "movzx eax, al"},
    {"0f ba e0 05", "bt eax, 5"},
    {"0f a4 c8 04", "shld eax, ecx, 4"},
    {"0f c8", "bswap eax"},
    {"0f 28 c1", "movaps xmm0, xmm1"},
    {"66 0f 70 c1 1b", "pshufd xmm0, xmm1, 27"},
    {"0f c6 c1 1b", "shufps xmm0, xmm1, 27"},
    {"f2 0f 10 05 01 02 03 04", "movsd xmm0, [disp32]"},
    {"66 0f 38 00 c1", "pshufb xmm0, xmm1"},
    {"66 0f 3a 0f c1 04", "palignr xmm0, xmm1, 4"},
    {"f3 0f 1e fa", "endbr64"},
    {"f3 0f 1e fb", "endbr32"},
    {"0f 1e c8", "nop eax, ecx"},
    {"c5 f8 77", "vzeroupper"},
    {"c5 f9 6f 40 10", "vmovdqa xmm0, [eax + 16]"},
    {"c4 e2 79 00 c1", "vpshufb xmm0, xmm0, xmm1"},
    {"c4 e3 79 0f c1 04", "vpalignr xmm0, xmm0, xmm1, 4"},
    {"c5 f9 70 c1 1b", "vpshufd xmm0, xmm1, 27"},
    {"62 f1 7c 48 28 c1", "vmovaps zmm0, zmm1"},
    {"62 f1 7c 48 28 40 01", "vmovaps zmm0, [eax + 64]"},
    {"62 f3 7d 48 3a c1 01", "vinserti32x8 zmm0, zmm0, ymm1, 1"},
};

constexpr Known only_x86[] = {
    {"40", "inc eax"},
    {"4f", "dec edi"},
    {"a1 01 02 03 04", "mov eax, [disp32]"},
    {"66 a1 01 02 03 04", "mov ax, [disp32]"},
    {"67 a1 01 02", "mov eax, [disp16]"},
    {"67 8b 46 02", "mov eax, [bp + 2]"},
    {"67 8b 06 01 02", "mov eax, [disp16]"},
    {"67 8b 87 01 02", "mov eax, [bx + disp16]"},
    {"9a 01 02 03 04 05 06", "call far"},
    {"ea 01 02 03 04 05 06", "jmp far"},
    {"c5 00", "lds eax, [eax]"},
    {"c4 00", "les eax, [eax]"},
    {"62 00", "bound eax, [eax]"},
    {"60", "pusha"},
    {"27", "daa"},
    {"d4 0a", "aam"},
    {"82 c0 01", "add al, 1"},
    {"64 a1 00 00 00 00", "mov eax, fs:[0]"},
    {"8b ff", "mov edi, edi"},
};

constexpr Known only_x64[] = {
    {"48 89 e5", "mov rbp, rsp"},
    {"41 57", "push r15"},
    {"48 b8 01 02 03 04 05 06 07 08", "mov rax, imm64"},
    {"48 c7 c0 01 02 03 04", "mov rax, imm32"},
    {"66 48 b8 01 02 03 04 05 06 07 08", "mov rax, imm64 with a useless prefix"},
    {"48 05 01 02 03 04", "add rax, imm32"},
    {"66 48 05 01 02 03 04", "add rax, imm32 with a useless prefix"},
    {"48 f7 c0 01 02 03 04", "test rax, imm32"},
    {"a1 01 02 03 04 05 06 07 08", "mov eax, [disp64]"},
    {"67 a1 01 02 03 04", "mov eax, [disp32]"},
    {"48 8b 05 01 02 03 04", "mov rax, [rip + disp32]"},
    {"67 8b 05 01 02 03 04", "mov eax, [eip + disp32]"},
    {"4c 8b 64 24 08", "mov r12, [rsp + 8]"},
    {"49 8b 04 24", "mov rax, [r12]"},
    {"49 8b 45 00", "mov rax, [r13 + 0]"},
    {"64 48 8b 04 25 28 00 00 00", "mov rax, fs:[40]"},
    {"48 81 ec 01 02 00 00", "sub rsp, 513"},
    {"c7 05 01 02 03 04 05 06 07 08", "mov dword [rip + disp32], imm32"},
    {"c4 62 f9 90 04 0a", "vpgatherdq"},
    {"62 f1 7c 48 28 05 01 02 03 04", "vmovaps zmm0, [rip + disp32]"},
    {"48 63 c7", "movsxd rax, edi"},
    {"66 66 2e 0f 1f 84 00 00 00 00 00", "nop with three prefixes"},
};

template <std::size_t size>
void check(const Known (&table)[size], Mode mode) {
    for (const Known& known : table) {
        const std::vector<std::uint8_t> bytes = parse(known.bytes);
        std::vector<std::uint8_t> more = bytes;
        more.resize(bytes.size() + 15, 0x90);
        EXPECT_EQ(decode(more.data(), more.size(), mode).length, bytes.size()) << known.text << ": " << known.bytes;
        EXPECT_EQ(decode(bytes.data(), bytes.size(), mode).length, bytes.size()) << known.text << " at the end of the memory";
        for (std::size_t available = 0; available < bytes.size(); ++available) {
            // The copy lets the address sanitizer find a read behind the end.
            const std::vector<std::uint8_t> part(bytes.begin(), bytes.begin() + static_cast<std::ptrdiff_t>(available));
            const Instruction instruction = decode(part.data(), part.size(), mode);
            EXPECT_EQ(instruction.length, 0) << known.text << " with only " << available << " bytes";
            EXPECT_TRUE(instruction.truncated) << known.text << " with only " << available << " bytes";
        }
    }
}

Instruction decode_text(const char* text, Mode mode) {
    const std::vector<std::uint8_t> bytes = parse(text);
    return decode(bytes.data(), bytes.size(), mode);
}

}  // namespace

TEST(Decoder, KnowsLengthsOfInstructionsForBothModes) {
    check(both, Mode::x86);
    check(both, Mode::x64);
}

TEST(Decoder, KnowsLengthsOfInstructionsFor32Bit) { check(only_x86, Mode::x86); }

TEST(Decoder, KnowsLengthsOfInstructionsFor64Bit) { check(only_x64, Mode::x64); }

TEST(Decoder, RefusesUnknownInstructions) {
    for (const char* text : {"06", "27", "60", "9a 01 02 03 04 05 06", "ea 01 02 03 04 05 06", "d4 0a", "0f 04", "0f 0a",
                             "d6", "82 c0 01"}) {
        const Instruction instruction = decode_text(text, Mode::x64);
        EXPECT_EQ(instruction.length, 0) << text;
        EXPECT_FALSE(instruction.truncated) << text;
    }
    EXPECT_EQ(decode_text("0f 04", Mode::x86).length, 0);
}

TEST(Decoder, RefusesInstructionsThatAreTooLong) {
    std::vector<std::uint8_t> bytes(longest_instruction - 1, 0x66);
    bytes.push_back(0x90);
    EXPECT_EQ(decode(bytes.data(), bytes.size(), Mode::x64).length, longest_instruction);
    bytes.insert(bytes.begin(), 0x66);
    EXPECT_EQ(decode(bytes.data(), bytes.size(), Mode::x64).length, 0);
    EXPECT_FALSE(decode(bytes.data(), bytes.size(), Mode::x64).truncated);
}

TEST(Decoder, FindsJumpsAndCalls) {
    struct Case {
        const char* bytes;
        Flow flow;
        std::uint64_t destination;  // for an instruction at 0x1000
    };
    for (const Case& c : {
             Case{"eb 10", Flow::jump, 0x1012},
             Case{"eb fe", Flow::jump, 0x1000},
             Case{"e9 00 01 00 00", Flow::jump, 0x1105},
             Case{"e9 fb ff ff ff", Flow::jump, 0x1000},
             Case{"74 80", Flow::conditional, 0xf82},
             Case{"0f 85 00 00 00 00", Flow::conditional, 0x1006},
             Case{"e3 05", Flow::conditional, 0x1007},
             Case{"e2 fe", Flow::conditional, 0x1000},
             Case{"e8 10 00 00 00", Flow::call, 0x1015},
             Case{"f2 e8 10 00 00 00", Flow::call, 0x1016},
         }) {
        for (const Mode mode : {Mode::x86, Mode::x64}) {
            const std::vector<std::uint8_t> bytes = parse(c.bytes);
            const Instruction instruction = decode(bytes.data(), bytes.size(), mode);
            EXPECT_EQ(instruction.length, bytes.size()) << c.bytes;
            EXPECT_EQ(instruction.flow, c.flow) << c.bytes;
            EXPECT_EQ(destination(bytes.data(), instruction, 0x1000, mode), c.destination) << c.bytes;
        }
    }
    EXPECT_EQ(decode_text("ff 25 00 00 00 00", Mode::x64).flow, Flow::jump_indirect);
    EXPECT_EQ(decode_text("ff e0", Mode::x64).flow, Flow::jump_indirect);
    EXPECT_EQ(decode_text("ff d0", Mode::x64).flow, Flow::call_indirect);
    EXPECT_EQ(decode_text("ff 30", Mode::x64).flow, Flow::next);  // push [rax]
    EXPECT_EQ(decode_text("c3", Mode::x64).flow, Flow::end);
    EXPECT_EQ(decode_text("0f 0b", Mode::x64).flow, Flow::end);
    EXPECT_EQ(decode_text("90", Mode::x64).flow, Flow::next);
}

TEST(Decoder, WrapsAddressesAroundIn32BitMode) {
    const std::vector<std::uint8_t> bytes = parse("e9 00 00 00 80");
    const Instruction instruction = decode(bytes.data(), bytes.size(), Mode::x86);
    EXPECT_EQ(destination(bytes.data(), instruction, 0xf0000000, Mode::x86), 0x70000005U);
}

TEST(Decoder, FindsAddressesRelativeToTheInstructionPointer) {
    EXPECT_EQ(decode_text("8b 05 01 02 03 04", Mode::x64).rip_offset, 2);
    EXPECT_EQ(decode_text("8b 05 01 02 03 04", Mode::x86).rip_offset, 0);
    EXPECT_EQ(decode_text("8b 85 01 02 03 04", Mode::x64).rip_offset, 0);
    EXPECT_EQ(decode_text("8b 04 25 01 02 03 04", Mode::x64).rip_offset, 0);
    EXPECT_EQ(decode_text("c7 05 01 02 03 04 05 06 07 08", Mode::x64).rip_offset, 2);
    EXPECT_EQ(decode_text("c5 f9 6f 05 01 02 03 04", Mode::x64).rip_offset, 4);
    EXPECT_EQ(decode_text("62 f1 7c 48 28 05 01 02 03 04", Mode::x64).rip_offset, 6);
    EXPECT_EQ(decode_text("c5 f8 77", Mode::x64).rip_offset, 0);
}

TEST(Decoder, NeverReadsBehindTheEnd) {
    std::mt19937 random(1);
    for (int i = 0; i < 200000; ++i) {
        std::vector<std::uint8_t> bytes(random() % 20);
        for (std::uint8_t& byte : bytes) {
            byte = static_cast<std::uint8_t>(random());
        }
        for (const Mode mode : {Mode::x86, Mode::x64}) {
            const Instruction instruction = decode(bytes.data(), bytes.size(), mode);
            ASSERT_LE(instruction.length, bytes.size());
            ASSERT_LE(instruction.length, longest_instruction);
            if (bytes.size() >= longest_instruction) {
                ASSERT_FALSE(instruction.truncated);
            }
        }
    }
}
