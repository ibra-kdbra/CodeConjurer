#include "../src/relocation.hpp"

#include <gtest/gtest.h>

#include <functional>
#include <memory>
#include <string>

#include "../src/system.hpp"
#include "support.hpp"

using hook::detail::Beginning;
using hook::detail::examine;
using hook::detail::limit_place;
using hook::detail::Mode;
using hook::detail::Moved;
using hook::detail::moved_limit;
using hook::detail::native_mode;
using hook::detail::Obstacle;
using hook::detail::write_jump;
using hook::detail::write_relay;

namespace {

constexpr std::uint64_t gibibyte = std::uint64_t{1} << 30;

// A function int(int) that begins with an instruction that depends on its place.
struct Case {
    std::string name;
    Bytes code;
};

Bytes mov_eax(std::uint32_t value) { return Bytes{0xb8} + little_endian(value, 4); }

// Instructions that jump or not, and return 1 or 2.
Bytes two_ways(const Bytes& jump, int size_of_distance) {
    return jump + little_endian(6, size_of_distance) + mov_eax(1) + Bytes{0xc3} + mov_eax(2) + Bytes{0xc3};
}

std::vector<Case> cases(Mode mode, Convention convention) {
    std::vector<Case> result;
    const auto add = [&](const std::string& name, const Bytes& code) { result.push_back({name, code}); };
    const Bytes to_eax = load_argument(0, convention);
    const Bytes to_ecx = load_argument(1, convention);
    const Bytes test_eax = {0x85, 0xc0};
    const Bytes ret = {0xc3};
    const Bytes twice = {0x01, 0xc0};

    add("nothing special", Bytes{0x90, 0x90, 0x90, 0x90, 0x90} + to_eax + ret);
    add("jump of one byte", Bytes{0x90, 0x90, 0x90, 0xeb, 0x03, 0xcc, 0xcc, 0xcc} + to_eax + ret);
    add("jump of four bytes", Bytes{0xe9, 0x03, 0, 0, 0, 0xcc, 0xcc, 0xcc} + to_eax + ret);
    for (int condition = 0; condition < 16; ++condition) {
        const auto low = static_cast<std::uint8_t>(condition);
        add("condition " + std::to_string(condition) + " with one byte",
            two_ways(to_eax + test_eax + Bytes{static_cast<std::uint8_t>(0x70 | low)}, 1));
        add("condition " + std::to_string(condition) + " with four bytes",
            two_ways(to_eax + test_eax + Bytes{0x0f, static_cast<std::uint8_t>(0x80 | low)}, 4));
        // Compares with 5, so that more combinations of the flags appear.
        add("comparison " + std::to_string(condition),
            two_ways(to_eax + Bytes{0x3c, 0x05, static_cast<std::uint8_t>(0x70 | low)}, 1));
    }
    for (const int opcode : {0xe0, 0xe1, 0xe2, 0xe3}) {
        // The zero flag is set or not, depending on the argument.
        const Bytes jump = {static_cast<std::uint8_t>(opcode)};
        add("loop or jecxz " + std::to_string(opcode), two_ways(to_ecx + jump, 1));
        add("loop or jecxz with the small register " + std::to_string(opcode), two_ways(to_ecx + Bytes{0x67} + jump, 1));
    }
    add("call", Bytes{0xe8, 0x01, 0, 0, 0} + ret + to_eax + twice + ret);
    // The called function gives back its return address: position-independent code finds itself so.
    add("call that uses the return address", mode == Mode::x64 ? Bytes{0xe8, 0x03, 0, 0, 0, 0xff, 0xc0, 0xc3, 0x48, 0x8b, 0x04, 0x24, 0xc3}
                                                               : Bytes{0xe8, 0x02, 0, 0, 0, 0x40, 0xc3, 0x8b, 0x04, 0x24, 0xc3});
    add("call behind other instructions", to_eax + Bytes{0xe8, 0x01, 0, 0, 0} + ret + twice + ret);
    // mov edi, edi; in 64-bit code mov rdi, rdi, because edi belongs to the caller on Windows.
    const Bytes filler = mode == Mode::x64 ? Bytes{0x48, 0x8b, 0xff} : Bytes{0x8b, 0xff};
    add("filler for patches", filler + Bytes{0x66, 0x90} + to_eax + ret);
    add("endbr", Bytes{0xf3, 0x0f, 0x1e, static_cast<std::uint8_t>(mode == Mode::x64 ? 0xfa : 0xfb)} + to_eax + twice + ret);
    if (mode == Mode::x64) {
        // Each function has its data behind the return instruction.
        const Bytes number = little_endian(0x12345678, 4);
        add("load relative to rip", Bytes{0x8b, 0x05, 1, 0, 0, 0} + ret + number);
        add("address relative to rip", Bytes{0x48, 0x8d, 0x05, 1, 0, 0, 0} + ret + number);
        add("comparison relative to rip", two_ways(Bytes{0x81, 0x3d, 14, 0, 0, 0} + number + Bytes{0x74}, 1) + number);
        add("multiplication relative to rip", Bytes{0x69, 0x05, 1, 0, 0, 0, 3, 0, 0, 0} + ret + number);
        add("call through a register", Bytes{0x48, 0x8d, 0x05, 3, 0, 0, 0, 0xff, 0xd0} + ret + to_eax + twice + ret);
        add("call through memory", Bytes{0x48, 0x8d, 0x05, 9, 0, 0, 0, 0x50, 0xff, 0x14, 0x24, 0x5a, 0xc3} + nops(3) + to_eax + twice + ret);
    }
    return result;
}

const std::vector<int>& arguments() {
    static const std::vector<int> values = [] {
        std::vector<int> result = {0, 1, 2, -1, -2, 0x7fffffff, -0x7fffffff - 1, 255, 256, 65535, 65536, 5, 0x105};
        for (int i = 0; i < 300; ++i) {
            result.push_back(i * 7919 - 1000000);
        }
        return result;
    }();
    return values;
}

// Copies the beginning of each function to another place and calls the copy.
void compare(Mode mode, Convention convention, std::int64_t distance, const std::function<int(std::uintptr_t, int)>& call,
             const std::function<std::unique_ptr<Memory>(std::uintptr_t)>& allocate) {
    int moved_cases = 0;
    for (const Case& c : cases(mode, convention)) {
        SCOPED_TRACE(c.name);
        const std::unique_ptr<Memory> function = allocate(0);
        ASSERT_NE(function->data(), nullptr);
        function->write(0, c.code);
        function->protect(Protection::read_execute);
        const Beginning beginning = examine(function->data(), function->size(), function->address(), mode, true);
        ASSERT_EQ(beginning.obstacle, Obstacle::none);
        ASSERT_GE(beginning.size, 5);

        const std::unique_ptr<Memory> copy = allocate(function->address() + static_cast<std::uintptr_t>(distance));
        if (copy->data() == nullptr) {
            GTEST_SKIP() << "no memory at this distance";
        }
        std::uint64_t low = 0;
        std::uint64_t high = ~std::uint64_t{0};
        limit_place(function->data(), beginning, function->address(), low, high);
        std::uint8_t out[moved_limit];
        const Moved moved = move(function->data(), beginning, function->address(), out, copy->address());
        const bool is_far = distance > static_cast<std::int64_t>(2 * gibibyte) || distance < -static_cast<std::int64_t>(2 * gibibyte);
        if (is_far && c.name.find("relative to rip") != std::string::npos) {
            EXPECT_TRUE(copy->address() < low || copy->address() > high);
            EXPECT_EQ(moved.size, 0) << "the data is out of reach";
            continue;
        }
        if (moved.size == 0) {
            EXPECT_TRUE(copy->address() < low || copy->address() > high);
            continue;
        }
        ASSERT_LE(moved.size, moved_limit);
        copy->write(0, Bytes(out, out + moved.size));
        copy->protect(Protection::read_execute);
        ++moved_cases;
        for (const int argument : arguments()) {
            ASSERT_EQ(call(copy->address(), argument), call(function->address(), argument)) << "with the argument " << argument;
        }
    }
    EXPECT_GT(moved_cases, 60);
}

int call_native(std::uintptr_t function, int argument) { return reinterpret_cast<int (*)(int)>(function)(argument); }

std::unique_ptr<Memory> allocate_native(std::uintptr_t wish) { return std::make_unique<Memory>(4096, wish); }

}  // namespace

TEST(Relocation, CopyNearTheFunctionHasTheSameEffect) {
    compare(native_mode, native_convention, 0x100000, call_native, allocate_native);
}

#if !defined(_WIN32)

TEST(Relocation, CopyMoreThan2GiBAwayHasTheSameEffect) {
    compare(native_mode, native_convention, -5 * static_cast<std::int64_t>(gibibyte), call_native, allocate_native);
}

// 32-bit code can be executed in a 64-bit program with a jump to another code segment.
class Code32 {
public:
    Code32() : code_(allocate(0)), stack_(allocate(0)) {
        const auto place = static_cast<std::uint32_t>(code_->address());
        const Bytes enter = Bytes{0x53, 0x55, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57}  // push the registers that belong to the caller
                            + Bytes{0x48, 0x89, 0x22, 0x48, 0x89, 0xd4}                       // mov [rdx], rsp; mov rsp, rdx
                            + Bytes{0x6a, 0x23, 0x68} + little_endian(place + 64, 4) + Bytes{0x48, 0xcb};  // far return to 32-bit code
        const Bytes call = Bytes{0x56, 0xff, 0xd7, 0x83, 0xc4, 0x04}                          // push esi; call edi; add esp, 4
                           + Bytes{0xea} + little_endian(place + 128, 4) + Bytes{0x33, 0x00};  // far jump to 64-bit code
        const Bytes leave = {0x48, 0x8b, 0x24, 0x24, 0x41, 0x5f, 0x41, 0x5e, 0x41, 0x5d, 0x41, 0x5c, 0x5d, 0x5b, 0xc3};
        code_->write(0, enter);
        code_->write(64, call);
        code_->write(128, leave);
        code_->protect(Protection::read_execute);
    }

    int operator()(std::uintptr_t function, int argument) const {
        const auto enter = reinterpret_cast<int (*)(std::uintptr_t, int, std::uint8_t*)>(code_->address());
        return enter(function, argument, stack_->data() + 4096 - 64);
    }

    static std::unique_ptr<Memory> allocate(std::uintptr_t wish) {
        static std::uintptr_t next = 0x20000000;
        next += 0x100000;
        return std::make_unique<Memory>(4096, wish != 0 ? wish : next);
    }

private:
    std::unique_ptr<Memory> code_;
    std::unique_ptr<Memory> stack_;
};

TEST(Relocation, CopyOf32BitCodeHasTheSameEffect) {
    const Code32 code;
    compare(Mode::x86, Convention::cdecl32, 0x40000000, std::cref(code), Code32::allocate);
}

#endif

namespace {

Beginning examine_bytes(const Bytes& code, Mode mode = Mode::x64, bool move = true) {
    return examine(code.data(), code.size(), 0x10000, mode, move);
}

}  // namespace

TEST(Relocation, RefusesFunctionsThatAreTooShort) {
    const Beginning ret = examine_bytes(Bytes{0x31, 0xc0, 0xc3} + nops(20));
    EXPECT_EQ(ret.obstacle, Obstacle::too_short);
    EXPECT_EQ(ret.obstacle_offset, 3U);
    EXPECT_EQ(examine_bytes(Bytes{0xeb, 0x10} + nops(40)).obstacle, Obstacle::too_short);
    EXPECT_EQ(examine_bytes(Bytes{0xff, 0xe0} + nops(20)).obstacle, Obstacle::too_short);
    EXPECT_EQ(examine_bytes(Bytes{0x31, 0xc0, 0xc3} + nops(20), Mode::x64, false).obstacle, Obstacle::too_short);
    // The jump can go over another short function to a third one.
    EXPECT_EQ(examine_bytes(Bytes{0x74, 0x03, 0xc3, 0x31, 0xc0, 0xc3} + nops(20)).obstacle, Obstacle::too_short);
    EXPECT_EQ(examine_bytes(Bytes{0x85, 0xff, 0x74, 0x01, 0xc3} + nops(20)).obstacle, Obstacle::none);
}

TEST(Relocation, RefusesJumpsIntoTheMovedInstructions) {
    // xor eax, eax; nop...; dec ecx; jne to the second instruction
    const Bytes loop = Bytes{0x31, 0xc0} + nops(10) + Bytes{0xff, 0xc9, 0x75};
    const auto back_to = [&](int offset) { return Bytes{static_cast<std::uint8_t>(offset - static_cast<int>(loop.size()) - 1), 0xc3}; };
    const Beginning beginning = examine_bytes(loop + back_to(2));
    EXPECT_EQ(beginning.obstacle, Obstacle::jump_inside);
    EXPECT_EQ(beginning.obstacle_offset, loop.size() - 1);
    EXPECT_EQ(examine_bytes(loop + back_to(4)).obstacle, Obstacle::jump_inside);
    EXPECT_EQ(examine_bytes(loop + back_to(5)).obstacle, Obstacle::none);
    // A jump to the first instruction calls the replacement again and loses the loop.
    EXPECT_EQ(examine_bytes(loop + back_to(0)).obstacle, Obstacle::jump_inside);
    EXPECT_EQ(examine_bytes(loop + back_to(2), Mode::x64, false).obstacle, Obstacle::none);
}

TEST(Relocation, RefusesJumpsBackBehindATable) {
    const std::vector<std::pair<std::string, Bytes>> tables = {
        {"jmp rax", {0xff, 0xe0}},
        {"jmp r10", {0x41, 0xff, 0xe2}},
        {"jmp [rdx+rcx*8]", {0xff, 0x24, 0xca}},
        {"jmp [table+rax*8]", {0xff, 0x24, 0xc5, 0, 0, 0, 0}},
        {"jmp [rdx+r12*8]", {0x42, 0xff, 0x24, 0xe2}},
    };
    const std::vector<std::pair<std::string, Bytes>> others = {
        {"jmp [rip]", {0xff, 0x25, 0, 0, 0, 0}},
        {"jmp [rax+16]", {0xff, 0x60, 0x10}},
        {"jmp [rsp+8]", {0xff, 0x64, 0x24, 0x08}},
        {"ret", {0xc3}},
    };
    // xor eax, eax; nop...; the jump; the cases: nop; jmp to an instruction at the beginning
    const auto code = [](const Bytes& jump, int to) {
        const Bytes start = Bytes{0x31, 0xc0} + nops(10) + jump + Bytes{0x90, 0xeb};
        return start + Bytes{static_cast<std::uint8_t>(to - static_cast<int>(start.size()) - 1)} + nops(20);
    };
    for (const auto& [name, jump] : tables) {
        for (int to : {2, 3, 4}) {
            const Beginning beginning = examine_bytes(code(jump, to));
            EXPECT_EQ(beginning.obstacle, Obstacle::jump_inside) << name << " to " << to;
            EXPECT_EQ(beginning.obstacle_offset, 13 + jump.size()) << name;
        }
        EXPECT_EQ(examine_bytes(code(jump, 5)).obstacle, Obstacle::none) << name;
        // That can as well be the next function, which calls this one at its end.
        EXPECT_EQ(examine_bytes(code(jump, 0)).obstacle, Obstacle::none) << name;
    }
    for (const auto& [name, jump] : others) {
        EXPECT_EQ(examine_bytes(code(jump, 2)).obstacle, Obstacle::none) << name;
    }
    // A jump over the table shows that the code behind it belongs to the function.
    const Bytes known = Bytes{0x31, 0xc0, 0x90, 0x90, 0x90, 0x74, 0x03, 0xff, 0xe0, 0x90};
    EXPECT_EQ(examine_bytes(known + Bytes{0xeb, static_cast<std::uint8_t>(-12)} + nops(9)).obstacle, Obstacle::jump_inside);
}

TEST(Relocation, RefusesInstructionsThatCannotBeMoved) {
    EXPECT_EQ(examine_bytes(Bytes{0x0f, 0x04} + nops(20)).obstacle, Obstacle::unknown);
    EXPECT_EQ(examine_bytes(Bytes{0xcc} + nops(20)).obstacle, Obstacle::breakpoint);
    EXPECT_EQ(examine_bytes(Bytes{0xff, 0xd0} + nops(20)).obstacle, Obstacle::call_inside);
    EXPECT_EQ(examine_bytes(nops(3) + Bytes{0xff, 0x14, 0x24} + nops(20)).obstacle, Obstacle::fixed);  // call [rsp]
    EXPECT_EQ(examine_bytes(nops(4) + Bytes{0xff, 0xd4} + nops(20)).obstacle, Obstacle::fixed);        // call rsp
    EXPECT_EQ(examine_bytes(nops(4) + Bytes{0x41, 0xff, 0xd4} + nops(20)).obstacle, Obstacle::none);   // call r12
    EXPECT_EQ(examine_bytes(nops(3)).obstacle, Obstacle::not_readable);
    EXPECT_EQ(examine_bytes(nops(5)).obstacle, Obstacle::none);
    EXPECT_EQ(examine_bytes({}).obstacle, Obstacle::not_readable);
    // xbegin contains the distance to the code that runs after an abort.
    EXPECT_EQ(examine_bytes(Bytes{0xc7, 0xf8, 0, 0, 0, 0} + nops(20)).obstacle, Obstacle::fixed);
}

TEST(Relocation, RecognisesLoops) {
    // dec ecx; jne back; ret
    const auto code = [](int distance) { return Bytes{0xff, 0xc9, 0x75, static_cast<std::uint8_t>(distance), 0xc3}; };
    const auto jumps = [](const Bytes& bytes, std::uint64_t low) {
        return hook::detail::jumps_back(bytes.data(), bytes.size(), 0x10010, low, Mode::x64);
    };
    EXPECT_TRUE(jumps(code(-5), 0x10000));     // to 0x1000f
    EXPECT_TRUE(jumps(code(-0x14), 0x10000));  // to 0x10000
    EXPECT_FALSE(jumps(code(-0x15), 0x10000));
    EXPECT_FALSE(jumps(code(-4), 0x10000));  // a loop of the function itself
    EXPECT_FALSE(jumps(Bytes{0xc3} + code(-5), 0x10000));
    EXPECT_FALSE(jumps(Bytes{0x0f, 0x04} + code(-5), 0x10000));
    EXPECT_FALSE(jumps({}, 0x10000));
}

TEST(Relocation, WritesJumps) {
    std::uint8_t out[16];
    ASSERT_TRUE(write_jump(out, 0x1000, 0x2000, Mode::x64));
    EXPECT_EQ(Bytes(out, out + 5), (Bytes{0xe9, 0xfb, 0x0f, 0, 0}));
    EXPECT_TRUE(write_jump(out, 0x100000000, 0x100000000 + 5 + 0x7fffffff, Mode::x64));
    EXPECT_FALSE(write_jump(out, 0x100000000, 0x100000000 + 5 + 0x80000000, Mode::x64));
    EXPECT_TRUE(write_jump(out, 0x100000000, 0x100000005 - 0x80000000, Mode::x64));
    EXPECT_FALSE(write_jump(out, 0x100000000, 0x100000004 - 0x80000000, Mode::x64));
    ASSERT_TRUE(write_jump(out, 0x10, 0xf0000000, Mode::x86));
    EXPECT_EQ(Bytes(out, out + 5), (Bytes{0xe9, 0xeb, 0xff, 0xff, 0xef}));

    write_relay(out, 0x1000, 0x123456789abcdef0, Mode::x64);
    EXPECT_EQ(Bytes(out, out + 14), (Bytes{0xff, 0x25, 0, 0, 0, 0, 0xf0, 0xde, 0xbc, 0x9a, 0x78, 0x56, 0x34, 0x12}));
    write_relay(out, 0x1000, 0x2000, Mode::x86);
    EXPECT_EQ(Bytes(out, out + 5), (Bytes{0xe9, 0xfb, 0x0f, 0, 0}));
}

TEST(Relocation, LimitsThePlaceToTheReachOfTheData) {
    const std::uint64_t address = 0x500000000000;
    std::uint64_t low = 0;
    std::uint64_t high = ~std::uint64_t{0};
    const Bytes plain = nops(8);
    limit_place(plain.data(), examine(plain.data(), plain.size(), address, Mode::x64, true), address, low, high);
    EXPECT_GT(low, address - 2 * gibibyte);
    EXPECT_LT(high, address + 2 * gibibyte);

    // Data 1 GiB above the function: the copy must not be more than about 1 GiB below it.
    const Bytes load = Bytes{0x8b, 0x05} + little_endian(gibibyte, 4) + nops(8);
    low = 0;
    high = ~std::uint64_t{0};
    limit_place(load.data(), examine(load.data(), load.size(), address, Mode::x64, true), address, low, high);
    EXPECT_GT(low, address - gibibyte);
    EXPECT_LT(low, address - gibibyte + 4096);
    EXPECT_LT(high, address + 2 * gibibyte);

    low = 0;
    high = 0xffffffff;
    limit_place(plain.data(), examine(plain.data(), plain.size(), 0x1000, Mode::x86, true), 0x1000, low, high);
    EXPECT_EQ(low, 0U);
    EXPECT_EQ(high, 0xffffffffU);
}
