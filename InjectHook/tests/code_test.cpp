// Generated functions: every length, borders of pages, random bytes, and many repetitions.
#include <hook/hook.hpp>

#include <memory>
#include <random>
#include <set>
#include <string>
#include <vector>

#include "support.hpp"

using hook::Code;
using hook::Hook;

namespace {

int minus_one(int) { return -1; }

constexpr std::uint8_t low_byte(std::size_t value) { return static_cast<std::uint8_t>(value); }

// A function of exactly this length that returns a number. One or two bytes are too few for that.
Bytes function_of_length(std::size_t length, int number) {
    const Bytes load = {0xb8, low_byte(static_cast<std::size_t>(number)), 0, 0, 0};
    switch (length) {
    case 1:
        return {0xc3};
    case 2:
        return {0x90, 0xc3};
    case 3:
        return {0x31, 0xc0, 0xc3};
    case 4:
        return {0x6a, low_byte(static_cast<std::size_t>(number)), 0x58, 0xc3};
    case 5:
        return {0x90, 0x6a, low_byte(static_cast<std::size_t>(number)), 0x58, 0xc3};
    default:
        return nops(length - 6) + load + Bytes{0xc3};
    }
}

}  // namespace

TEST(GeneratedCode, NeighboursOfShortFunctionsStayUntouched) {
    // The functions follow each other without a gap, three times with different neighbours.
    Bytes code;
    std::vector<std::size_t> offsets;
    std::vector<std::size_t> lengths;
    for (std::size_t round = 0; round < 3; ++round) {
        for (std::size_t i = 0; i < 16; ++i) {
            const std::size_t length = (i * (2 * round + 1)) % 16 + 1;
            offsets.push_back(code.size());
            lengths.push_back(length);
            code = code + function_of_length(length, static_cast<int>(offsets.size()));
        }
    }
    const Memory memory(code + nops(16));
    const auto call = [&](std::size_t i) { return memory.function<int()>(offsets[i])(); };
    std::vector<int> before;
    for (std::size_t i = 0; i < offsets.size(); ++i) {
        before.push_back(lengths[i] < 3 ? 0 : call(i));
    }
    const Snapshot untouched(memory.data(), code.size());
    for (std::size_t i = 0; i < offsets.size(); ++i) {
        SCOPED_TRACE("function " + std::to_string(i) + " of length " + std::to_string(lengths[i]));
        Hook<int()> hook;
        const hook::Error error = hook.install(memory.function<int()>(offsets[i]), +[]() { return -1; });
        if (lengths[i] < 5) {
            EXPECT_TRUE(has_code(error, Code::too_short));
            EXPECT_TRUE(untouched.same());
            continue;
        }
        ASSERT_TRUE(succeeded(error));
        for (std::size_t j = 0; j < offsets.size(); ++j) {
            if (lengths[j] >= 3) {
                EXPECT_EQ(call(j), i == j ? -1 : before[j]) << "function " << j;
            }
        }
        EXPECT_EQ(hook.original(), before[i]);
        ASSERT_TRUE(succeeded(hook.remove()));
        EXPECT_TRUE(untouched.same());
    }
}

TEST(GeneratedCode, EachPageKeepsItsProtection) {
    const Bytes code = load_argument(0) + Bytes{0x01, 0xc0} + nops(6) + Bytes{0xc3};
    for (std::size_t in_first_page = 0; in_first_page <= 5; ++in_first_page) {
        for (const bool swapped : {false, true}) {
            SCOPED_TRACE(in_first_page);
            Memory memory(2 * 4096);
            const std::size_t offset = 4096 - in_first_page;
            memory.write(offset, code);
            memory.protect(swapped ? Protection::everything : Protection::read_execute, 0, 4096);
            memory.protect(swapped ? Protection::read_execute : Protection::everything, 4096, 4096);
            const std::string first = protection_of(memory.data());
            const std::string second = protection_of(memory.data() + 4096);
            ASSERT_NE(first, second);
            const auto check = [&] {
                EXPECT_EQ(protection_of(memory.data()), first);
                EXPECT_EQ(protection_of(memory.data() + 4096), second);
            };
            const Snapshot before(memory.data() + offset);
            Hook<int(int)> hook;
            ASSERT_TRUE(succeeded(hook.install(memory.function(offset), &minus_one)));
            check();
            EXPECT_EQ(memory.function(offset)(21), -1);
            EXPECT_EQ(hook.original(21), 42);
            ASSERT_TRUE(succeeded(hook.disable()));
            check();
            ASSERT_TRUE(succeeded(hook.enable()));
            check();
            ASSERT_TRUE(succeeded(hook.remove()));
            check();
            EXPECT_TRUE(before.same());
            EXPECT_EQ(memory.function(offset)(21), 42);
        }
    }
}

TEST(GeneratedCode, ReplacementCanBeFarAway) {
    const Bytes code = load_argument(0) + Bytes{0x01, 0xc0} + nops(5) + Bytes{0xc3};
    const Bytes replacement = load_argument(0) + Bytes{0xf7, 0xd8} + nops(5) + Bytes{0xc3};  // neg eax
    Memory target(code);
    int far_away = 0;
    // From a few kilobytes to 64 TiB.
    for (int shift = 16; shift < 47; ++shift) {
        const std::uint64_t place = target.address() ^ std::uint64_t{1} << shift;
        if (place > UINTPTR_MAX) {
            break;
        }
        Memory memory(4096, static_cast<std::uintptr_t>(place));
        if (memory.data() == nullptr) {
            continue;
        }
        const std::uint64_t distance = memory.address() > target.address() ? memory.address() - target.address() : target.address() - memory.address();
        far_away += distance > std::uint64_t{1} << 31 ? 1 : 0;
        memory.write(0, replacement);
        memory.protect(Protection::read_execute);
        Hook<int(int)> hook;
        ASSERT_TRUE(succeeded(hook.install(target.function(), memory.function())));
        ASSERT_EQ(target.function()(21), -21);
        ASSERT_EQ(hook.original(21), 42);
    }
    if (sizeof(void*) == 8) {
        EXPECT_GE(far_away, 5);
    }
}

TEST(GeneratedCode, RandomBytesNeverCrash) {
    std::mt19937 random(20011);
    Memory memory(3 * 4096);
    memory.protect(Protection::none, 2 * 4096, 4096);
    int installed = 0;
    std::set<Code> codes;
    constexpr int attempts = 4000;
    for (int i = 0; i < attempts; ++i) {
        // Directly in front of memory that cannot be read, and sometimes across the border of a page.
        const std::size_t length = random() % 40 + 1;
        const std::size_t offset = i % 2 == 0 ? 2 * 4096 - length : 4096 - random() % 8;
        Bytes bytes(length);
        for (std::uint8_t& byte : bytes) {
            byte = low_byte(random());
        }
        if (i % 4 >= 2) {  // instructions that need special care, instead of anything
            static constexpr std::uint8_t special[] = {0xe8, 0xe9, 0xeb, 0x74, 0xe2, 0xe3, 0x0f, 0xff, 0x66, 0x67, 0xf0, 0xc4, 0xc5, 0x62, 0x05, 0x25};
            for (std::size_t j = 0; j < length; j += random() % 3 + 1) {
                bytes[j] = special[random() % sizeof special];
            }
        }
        memory.protect(Protection::read_write, 0, 2 * 4096);
        memory.write(offset, bytes);
        memory.protect(Protection::read_execute, 0, 2 * 4096);
        const Snapshot before(memory.data() + offset, length);
        hook::Options options;
        options.original = i % 3 != 0;
        options.follow_jumps = i % 5 != 0;
        Hook<int(int)> hook;
        const hook::Error error = hook.install(memory.function(offset), &minus_one, options);
        codes.insert(error.code());
        if (!error) {
            ++installed;
            ASSERT_EQ(memory.function(offset)(1), -1);
            ASSERT_TRUE(succeeded(hook.remove()));
        }
        ASSERT_TRUE(before.same());
        ASSERT_FALSE(hook::describe(memory.data() + offset).empty());
    }
    EXPECT_GT(installed, attempts / 20);
    EXPECT_GE(codes.size(), 4U);
}

namespace {

// Pages of the process, not counting how full they are.
std::size_t used_memory() {
#if defined(_WIN32)
    std::size_t result = 0;
    MEMORY_BASIC_INFORMATION memory = {};
    for (std::uintptr_t address = 0; VirtualQuery(reinterpret_cast<void*>(address), &memory, sizeof memory) != 0;) {
        result += memory.State != MEM_FREE ? memory.RegionSize : 0;
        const std::uintptr_t next = reinterpret_cast<std::uintptr_t>(memory.BaseAddress) + memory.RegionSize;
        if (next <= address) {
            break;
        }
        address = next;
    }
    return result;
#else
    std::ifstream statm("/proc/self/statm");
    std::size_t result = 0;
    statm >> result;
    return result * 4096;
#endif
}

}  // namespace

TEST(GeneratedCode, ManyCyclesDoNotLeak) {
    const Memory function(load_argument(0) + Bytes{0x01, 0xc0} + nops(5) + Bytes{0xc3});
    const auto cycles = [&](int count) {
        for (int i = 0; i < count; ++i) {
            Hook<int(int)> hook;
            ASSERT_TRUE(succeeded(hook.install(function.function(), &minus_one)));
            ASSERT_EQ(function.function()(1), -1);
            ASSERT_TRUE(succeeded(hook.remove()));
            ASSERT_EQ(function.function()(1), 2);
        }
    };
    cycles(100);
    const std::size_t before = used_memory();
#if defined(WITH_SANITIZER)
    cycles(10000);
#else
    cycles(100000);
#endif
    EXPECT_LE(used_memory(), before + 1024 * 1024);
}

TEST(GeneratedCode, ManyHooksAtTheSameTime) {
    constexpr std::size_t number = 500;
    Bytes code;
    for (std::size_t i = 0; i < number; ++i) {
        code = code + load_argument(0) + Bytes{0x05} + little_endian(i, 4) + nops(20) + Bytes{0xc3};
    }
    const std::size_t distance = code.size() / number;
    const Memory memory(code);
    const std::size_t before = used_memory();
    std::vector<Hook<int(int)>> hooks(number);
    for (std::size_t i = 0; i < number; ++i) {
        ASSERT_TRUE(succeeded(hooks[i].install(memory.function(i * distance), &minus_one)));
    }
    EXPECT_EQ(hook::count(), number);
    // Every third one is removed, in another order than it was installed.
    for (std::size_t i = number; i-- > 0;) {
        if (i % 3 == 0) {
            ASSERT_TRUE(succeeded(hooks[i].remove()));
        }
    }
    for (std::size_t i = 0; i < number; ++i) {
        ASSERT_EQ(memory.function(i * distance)(10), i % 3 == 0 ? static_cast<int>(i) + 10 : -1);
        ASSERT_EQ(hooks[i].original(10), static_cast<int>(i) + 10);
    }
    hooks.clear();
    EXPECT_EQ(hook::count(), 0U);
#if !defined(WITH_SANITIZER)  // they need memory themselves
    EXPECT_LE(used_memory(), before + 1024 * 1024);
#else
    static_cast<void>(before);
#endif
}
