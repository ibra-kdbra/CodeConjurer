// The parts of the tracer that work without a process: expressions, single instructions, active calls.
#include "dwarf/constants.h"
#include "dwarf/expression.h"
#include "support/fake.h"
#include "trace/call_stack.h"
#include "trace/instruction.h"

#include <gtest/gtest.h>
#include <initializer_list>

using namespace calltrace;
using namespace testing_support;

namespace {

class Expressions : public ::testing::Test {
protected:
    void SetUp() override {
        registers.general[Registers::rdi] = 0x5000;
        registers.general[Registers::rsp] = 0x7000;
        context.memory = &memory;
        context.registers = &registers;
        context.loadBias = 0x100000;
        context.frameAddress = 0x7008;
        context.frameBase = 0x7010;
        memory.putValue(0x5000, std::uint64_t{0x1122334455667788});
    }
    std::optional<std::uint64_t> number(std::vector<std::uint8_t> code, std::optional<std::uint64_t> start = {}) {
        return evaluateNumber({code.data(), code.size()}, context, start);
    }
    std::optional<std::vector<LocationPiece>> location(std::vector<std::uint8_t> code) {
        return evaluateLocation({code.data(), code.size()}, context);
    }

    FakeMemory memory;
    Registers registers;
    ExpressionContext context;
};

TEST_F(Expressions, Arithmetic) {
    EXPECT_EQ(number({0x35}), 5u);                                  // lit5
    EXPECT_EQ(number({0x09, 0xff}), ~std::uint64_t{0});             // const1s -1
    EXPECT_EQ(number({0x08, 0xff}), 255u);                          // const1u
    EXPECT_EQ(number({0x10, 0xe5, 0x8e, 0x26}), 624485u);           // constu
    EXPECT_EQ(number({0x11, 0x80, 0x7f}), std::uint64_t(-128));     // consts
    EXPECT_EQ(number({0x37, 0x33, 0x1c}), 4u);                      // 7 - 3
    EXPECT_EQ(number({0x37, 0x33, 0x1e}), 21u);                     // 7 * 3
    EXPECT_EQ(number({0x09, 0xf9, 0x32, 0x1b}), std::uint64_t(-3));  // -7 / 2, signed
    EXPECT_EQ(number({0x37, 0x33, 0x1d}), 1u);                      // 7 mod 3
    EXPECT_EQ(number({0x31, 0x34, 0x24}), 16u);                     // 1 << 4
    EXPECT_EQ(number({0x09, 0xf0, 0x32, 0x26}), std::uint64_t(-4));  // -16 >> 2 with sign
    EXPECT_EQ(number({0x09, 0xff, 0x31, 0x2d}), 1u);                // -1 < 1
    EXPECT_EQ(number({0x31, 0x32, 0x16}), 1u);                      // swap
    EXPECT_EQ(number({0x23, 0x04}, 38), 42u);                       // plus_uconst on the start value
    EXPECT_EQ(number({0x31, 0x28, 0x01, 0x00, 0x32, 0x33}), 3u);    // bra
    EXPECT_EQ(number({0x75, 0x08, 0x23, 0x01}), 0x5009u);           // breg5 8, plus_uconst 1
    EXPECT_EQ(number({0x75, 0x00, 0x06}), 0x1122334455667788u);     // deref
    EXPECT_EQ(number({0x75, 0x00, 0x94, 0x02}), 0x7788u);           // deref_size 2
    EXPECT_EQ(number({0x9c}), 0x7008u);                             // call_frame_cfa
}

TEST_F(Expressions, Locations) {
    using Kind = LocationPiece::Kind;
    auto pieces = location({0x91, 0x70});  // fbreg -16
    ASSERT_TRUE(pieces && pieces->size() == 1);
    EXPECT_EQ(pieces->front().kind, Kind::Memory);
    EXPECT_EQ(pieces->front().place, 0x7000u);
    pieces = location({0x55});  // reg5
    ASSERT_TRUE(pieces && pieces->size() == 1);
    EXPECT_EQ(pieces->front().kind, Kind::Register);
    EXPECT_EQ(pieces->front().place, 5u);
    pieces = location({0x03, 0x00, 0x10, 0, 0, 0, 0, 0, 0});  // addr
    ASSERT_TRUE(pieces);
    EXPECT_EQ(pieces->front().place, 0x101000u);
    pieces = location({0x37, 0x9f});  // lit7, stack_value
    ASSERT_TRUE(pieces);
    EXPECT_EQ(pieces->front().kind, Kind::Bytes);
    EXPECT_EQ(pieces->front().bytes[0], 7);
    pieces = location({0x9e, 0x02, 0xaa, 0xbb});  // implicit_value
    ASSERT_TRUE(pieces);
    EXPECT_EQ(pieces->front().bytes, (std::vector<std::uint8_t>{0xaa, 0xbb}));
    pieces = location({0x55, 0x93, 0x04, 0x93, 0x04});  // reg5 piece 4, nothing piece 4
    ASSERT_TRUE(pieces && pieces->size() == 2);
    EXPECT_EQ((*pieces)[0].size, 4u);
    EXPECT_EQ((*pieces)[1].kind, Kind::Lost);
}

TEST_F(Expressions, DamagedOnesGiveNothing) {
    EXPECT_FALSE(number({}));
    EXPECT_FALSE(number({0x22}));                    // plus without numbers
    EXPECT_FALSE(number({0x31, 0x30, 0x1b}));        // division by zero
    EXPECT_FALSE(number({0x08}));                    // the number is missing
    EXPECT_FALSE(number({0xff}));                    // unknown
    EXPECT_FALSE(number({0x2f, 0xfd, 0xff}));        // an endless loop
    EXPECT_FALSE(number({0x31, 0x2f, 0xfc, 0xff}));  // a loop that fills the stack
    EXPECT_FALSE(number({0x2f, 0xff, 0x7f}));        // a jump out of the expression
    EXPECT_FALSE(number({0x08, 0x10, 0x06}));        // memory that cannot be read
}

class Instructions : public ::testing::Test {
protected:
    Instructions() {
        registers.rax = 1;
        registers.rbx = 2;
        registers.rcx = 3;
        registers.rdx = 4;
        registers.rsi = 5;
        registers.rdi = 6;
        registers.rbp = 0x7100;
        registers.rsp = 0x7000;
        registers.r8 = 8;
        registers.r15 = 15;
        registers.rip = 0x401000;
        registers.eflags = 0x202;
    }
    bool run(std::initializer_list<std::uint8_t> bytes) {
        CodeBytes code{};
        code.fill(0x90);
        std::copy(bytes.begin(), bytes.end(), code.begin());
        DataAccess access;
        access.write = [this](std::uint64_t address, std::uint64_t value, std::size_t size) {
            written = {address, value};
            writtenSize = size;
            return stackIsWritable;
        };
        access.read = [](std::uint64_t address, std::size_t size) -> std::optional<std::uint64_t> {
            if (address == 0x7000) return size == 8 ? 0xffff000000401234 : 0x401234;
            return std::nullopt;
        };
        return emulateInstruction(code, 0x401000, registers, access);
    }
    static std::optional<Relocation> analyze(std::initializer_list<std::uint8_t> bytes) {
        CodeBytes code{};
        std::copy(bytes.begin(), bytes.end(), code.begin());
        return analyzeForCopy(code);
    }

    user_regs_struct registers{};
    std::pair<std::uint64_t, std::uint64_t> written;
    std::size_t writtenSize = 0;
    bool stackIsWritable = true;
};

TEST_F(Instructions, CommonFirstInstructionsAreEmulated) {
    ASSERT_TRUE(run({0xf3, 0x0f, 0x1e, 0xfa}));  // endbr64
    EXPECT_EQ(registers.rip, 0x401004u);
    EXPECT_EQ(registers.rsp, 0x7000u);
    ASSERT_TRUE(run({0x55}));  // push %rbp
    EXPECT_EQ(registers.rip, 0x401001u);
    EXPECT_EQ(registers.rsp, 0x6ff8u);
    EXPECT_EQ(written, std::make_pair(std::uint64_t{0x6ff8}, std::uint64_t{0x7100}));
    registers.rsp = 0x7000;
    ASSERT_TRUE(run({0x41, 0x57}));  // push %r15
    EXPECT_EQ(registers.rip, 0x401002u);
    EXPECT_EQ(written.second, 15u);
    registers.rsp = 0x7000;
    ASSERT_TRUE(run({0x54}));  // push %rsp: the old value is stored
    EXPECT_EQ(written.second, 0x7000u);
    registers.rsp = 0x7000;
    registers.eflags = 0x10a02;
    ASSERT_TRUE(run({0x9c}));  // pushf: the processor never stores the bits 16 and 17
    EXPECT_EQ(written, std::make_pair(std::uint64_t{0x6ff8}, std::uint64_t{0xa02}));
    EXPECT_EQ(registers.rsp, 0x6ff8u);
    EXPECT_EQ(registers.rip, 0x401001u);
}

TEST_F(Instructions, MovesAfterACallAreEmulated) {
    registers.rax = 0x1111222233334444;
    ASSERT_TRUE(run({0x89, 0x45, 0xfc}));  // mov %eax,-4(%rbp)
    EXPECT_EQ(written, std::make_pair(std::uint64_t{0x70fc}, std::uint64_t{0x33334444}));
    EXPECT_EQ(writtenSize, 4u);
    EXPECT_EQ(registers.rip, 0x401003u);
    ASSERT_TRUE(run({0x48, 0x89, 0x85, 0x00, 0xff, 0xff, 0xff}));  // mov %rax,-256(%rbp)
    EXPECT_EQ(written, std::make_pair(std::uint64_t{0x7000}, std::uint64_t{0x1111222233334444}));
    EXPECT_EQ(writtenSize, 8u);
    EXPECT_EQ(registers.rip, 0x401007u);
    ASSERT_TRUE(run({0x4c, 0x89, 0x7c, 0x24, 0x10}));  // mov %r15,16(%rsp)
    EXPECT_EQ(written, std::make_pair(std::uint64_t{0x7010}, std::uint64_t{15}));
    EXPECT_EQ(registers.rip, 0x401005u);
    registers.rbp = 0x7008;
    registers.rdx = ~std::uint64_t{0};
    ASSERT_TRUE(run({0x8b, 0x55, 0xf8}));  // mov -8(%rbp),%edx
    EXPECT_EQ(registers.rdx, 0x401234u);
    ASSERT_TRUE(run({0x48, 0x8b, 0x55, 0xf8}));  // mov -8(%rbp),%rdx
    EXPECT_EQ(registers.rdx, 0xffff000000401234u);
    ASSERT_TRUE(run({0x89, 0xc2}));  // mov %eax,%edx
    EXPECT_EQ(registers.rdx, 0x33334444u);
    ASSERT_TRUE(run({0x49, 0x89, 0xc0}));  // mov %rax,%r8
    EXPECT_EQ(registers.r8, 0x1111222233334444u);
    ASSERT_TRUE(run({0x44, 0x8b, 0xc3}));  // mov %ebx,%r8d
    EXPECT_EQ(registers.r8, 2u);
}

TEST_F(Instructions, MovesWithOtherAddressesAreNot) {
    const user_regs_struct before = registers;
    EXPECT_FALSE(run({0x89, 0x05, 1, 0, 0, 0}));        // relative to the instruction pointer
    EXPECT_FALSE(run({0x89, 0x47, 0x08}));              // 8(%rdi)
    EXPECT_FALSE(run({0x89, 0x44, 0x04, 0x08}));        // 8(%rsp,%rax)
    EXPECT_FALSE(run({0x41, 0x89, 0x44, 0x24, 0x08}));  // 8(%r12)
    EXPECT_FALSE(run({0x42, 0x89, 0x44, 0x24, 0x08}));  // 8(%rsp,%r12)
    EXPECT_FALSE(run({0x4a, 0x8b, 0x44, 0x24, 0x00}));  // 0(%rsp,%r12)
    EXPECT_FALSE(run({0x8b, 0x45, 0x10}));              // memory that cannot be read
    EXPECT_FALSE(run({0x66, 0x89, 0x45, 0x10}));        // 16 bits
    EXPECT_EQ(std::memcmp(&before, &registers, sizeof registers), 0);
}

TEST_F(Instructions, NothingChangesIfTheStackCannotBeWritten) {
    stackIsWritable = false;
    EXPECT_FALSE(run({0x55}));
    EXPECT_FALSE(run({0x89, 0x45, 0xfc}));
    EXPECT_EQ(registers.rip, 0x401000u);
    EXPECT_EQ(registers.rsp, 0x7000u);
}

TEST_F(Instructions, UnknownOnesAreLeftAlone) {
    const user_regs_struct before = registers;
    EXPECT_FALSE(run({0x0f, 0xa2}));  // cpuid
    EXPECT_EQ(std::memcmp(&before, &registers, sizeof registers), 0);
}

TEST_F(Instructions, WhatCanRunElsewhere) {
    auto found = analyze({0x48, 0x83, 0xec, 0x18});  // sub $24,%rsp
    ASSERT_TRUE(found);
    EXPECT_FALSE(found->distanceAt);
    found = analyze({0x48, 0x8b, 0x05, 1, 2, 3, 4});  // mov 0x4030201(%rip),%rax
    ASSERT_TRUE(found);
    EXPECT_EQ(found->distanceAt, 3u);
    found = analyze({0xc7, 0x05, 1, 2, 3, 4, 5, 6, 7, 8});  // movl $...,0x4030201(%rip)
    ASSERT_TRUE(found);
    EXPECT_EQ(found->distanceAt, 2u);
    EXPECT_FALSE(analyze({0xe8, 1, 2, 3, 4}));   // call, relative
    EXPECT_FALSE(analyze({0x0f, 0x84, 1, 2, 3, 4}));  // je
    EXPECT_FALSE(analyze({0xeb, 0x10}));         // jmp
}

// A made-up chain of callers.
class Chain : public CallStack::Walker {
public:
    explicit Chain(std::vector<CallerStep> steps, CallStack::WalkEnd end = CallStack::WalkEnd::Outermost)
        : steps_(std::move(steps)), end_(end) {}
    std::optional<CallerStep> next() override {
        ++used;
        return position_ < steps_.size() ? std::optional<CallerStep>(steps_[position_++]) : std::nullopt;
    }
    CallStack::WalkEnd end() const override { return end_; }
    int used = 0;

private:
    std::vector<CallerStep> steps_;
    CallStack::WalkEnd end_;
    std::size_t position_ = 0;
};

class ActiveCalls : public ::testing::Test {
protected:
    static Function function(std::uint64_t entry, std::uint64_t size = 0x100) {
        Function result;
        result.entry = entry;
        result.ranges.push_back({entry, entry + size});
        return result;
    }
    int enter(const Function& called, std::uint64_t slot, std::uint64_t returnAddress, std::vector<CallerStep> steps) {
        Chain chain(std::move(steps));
        left.clear();
        ActiveCall call;
        call.depth = stack.settle(slot, returnAddress, called, true, chain, left);
        call.slot = slot;
        call.returnAddress = returnAddress;
        call.function = &called;
        stack.push(call);
        return call.depth;
    }

    Function outer = function(0x1000);
    Function middle = function(0x2000);
    Function inner = function(0x3000);
    CallStack stack;
    std::vector<ActiveCall> left;
};

TEST_F(ActiveCalls, NestedCallsAndReturns) {
    EXPECT_EQ(enter(outer, 0x7ff8, 0x9000, {{0x8100, 0x9000}}), 0);
    EXPECT_EQ(enter(middle, 0x7f08, 0x1010, {{0x7ff8, 0x100f}, {0x8100, 0x9000}}), 1);
    EXPECT_EQ(enter(inner, 0x7e08, 0x2010, {{0x7f08, 0x200f}, {0x7ff8, 0x100f}}), 2);
    EXPECT_TRUE(stack.isExpecting(0x2010));
    auto done = stack.returned(0x2010, 0x7e10, left);
    ASSERT_EQ(done.size(), 1u);
    EXPECT_EQ(done[0].function, &inner);
    EXPECT_TRUE(left.empty());
    done = stack.returned(0x1010, 0x7f10, left);
    ASSERT_EQ(done.size(), 1u);
    EXPECT_EQ(done[0].function, &middle);
    EXPECT_FALSE(stack.empty());
}

TEST_F(ActiveCalls, ReturnPointOfAnotherLevelIsNoReturn) {
    // A function that calls itself: the same return address, but another place on the stack.
    enter(outer, 0x7ff8, 0x9000, {});
    enter(outer, 0x7f08, 0x1010, {{0x7ff8, 0x100f}});
    enter(outer, 0x7e08, 0x1010, {{0x7f08, 0x100f}, {0x7ff8, 0x100f}});
    EXPECT_EQ(stack.returned(0x1010, 0x7e10, left).size(), 1u);
    EXPECT_EQ(stack.returned(0x1010, 0x7f10, left).size(), 1u);
    EXPECT_TRUE(left.empty());
    EXPECT_EQ(stack.calls().size(), 1u);
}

TEST_F(ActiveCalls, CallsLeftByAnException) {
    enter(outer, 0x7ff8, 0x9000, {});
    enter(middle, 0x7f08, 0x1010, {{0x7ff8, 0x100f}});
    enter(inner, 0x7e08, 0x2010, {{0x7f08, 0x200f}, {0x7ff8, 0x100f}});
    // The next call comes from `outer`, so the other two are over.
    EXPECT_EQ(enter(inner, 0x7f08, 0x1050, {{0x7ff8, 0x104f}}), 1);
    ASSERT_EQ(left.size(), 2u);
    EXPECT_EQ(left[0].function, &inner);
    EXPECT_EQ(left[1].function, &middle);
}

TEST_F(ActiveCalls, JumpInsteadOfACallAndAReturn) {
    enter(outer, 0x7ff8, 0x9000, {});
    enter(middle, 0x7f08, 0x1010, {{0x7ff8, 0x100f}});
    // `middle` ends with a jump to `inner`, which finds the same return address.
    enter(inner, 0x7f08, 0x1010, {{0x7ff8, 0x100f}});
    const auto done = stack.returned(0x1010, 0x7f10, left);
    ASSERT_EQ(done.size(), 2u);
    EXPECT_EQ(done[0].function, &inner);
    EXPECT_EQ(done[1].function, &middle);
}

}  // namespace
