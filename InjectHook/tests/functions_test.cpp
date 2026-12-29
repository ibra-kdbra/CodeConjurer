// Which kinds of functions can be hooked: members, exceptions, structures, functions of the system.
#include <hook/hook.hpp>

#include <cstdarg>
#include <cstdio>
#include <stdexcept>

#include "../src/relocation.hpp"
#include "../src/system.hpp"
#include "support.hpp"

#if defined(__linux__)
#include <dlfcn.h>
#include <pthread.h>
#include <time.h>
#include <unistd.h>
#endif

using hook::Code;
using hook::Hook;

namespace {

template <typename Function>
void* address(Function* function) {
    return reinterpret_cast<void*>(function);
}

}  // namespace

// Members

class Account {
public:
    explicit Account(int balance) : balance_(balance) {}
    virtual ~Account() = default;

    NOINLINE int deposit(int amount) {
        balance_ += amount;
        return balance_;
    }
    NOINLINE virtual int fee(int amount) const { return amount / 10 + (balance_ < 0 ? 5 : 0); }
    NOINLINE static int round(int amount) {
        volatile int result = amount / 100;
        return result * 100;
    }

private:
    int balance_;
};

class FreeAccount : public Account {
public:
    using Account::Account;
    NOINLINE int fee(int) const override {
        volatile int nothing = 0;
        return nothing + 0;
    }
};

namespace {

// On 32-bit Windows, member functions have a calling convention of their own.
#if defined(_WIN32) && !defined(_WIN64)
#define MEMBER_CALL __thiscall
#else
#define MEMBER_CALL
#endif

Hook<int MEMBER_CALL(Account*, int)> deposit_hook;
int MEMBER_CALL deposit_twice(Account* account, int amount) {
    deposit_hook.original(account, amount);
    return deposit_hook.original(account, amount);
}

Hook<int MEMBER_CALL(const Account*, int)> fee_hook;
int MEMBER_CALL fee_plus_one(const Account* account, int amount) { return fee_hook.original(account, amount) + 1; }

int no_rounding(int amount) { return amount; }

}  // namespace

TEST(Members, CanBeHooked) {
    Account account(100);
    ASSERT_TRUE(succeeded(deposit_hook.install_address(hook::member_address(&Account::deposit), &deposit_twice)));
    EXPECT_EQ(account.deposit(10), 120);
    ASSERT_TRUE(succeeded(deposit_hook.remove()));
    EXPECT_EQ(account.deposit(10), 130);

    Hook<int(int)> round_hook;
    ASSERT_TRUE(succeeded(round_hook.install(&Account::round, &no_rounding)));
    EXPECT_EQ(Account::round(123), 123);
    ASSERT_TRUE(succeeded(round_hook.remove()));
    EXPECT_EQ(Account::round(123), 100);
}

#if !defined(_MSC_VER)

TEST(Members, VirtualFunctionsAreFoundThroughAnObject) {
    const Account account(100);
    const FreeAccount free_account(100);
    const Account* volatile base = &account;
    EXPECT_EQ(hook::member_address(&Account::fee), nullptr);
    void* const fee = hook::member_address(account, &Account::fee);
    void* const other_fee = hook::member_address(free_account, &Account::fee);
    EXPECT_NE(fee, other_fee);
    EXPECT_EQ(hook::member_address(account, &Account::deposit), hook::member_address(&Account::deposit));
    ASSERT_TRUE(succeeded(fee_hook.install_address(fee, &fee_plus_one)));
    EXPECT_EQ(base->fee(50), 6);
    base = &free_account;
    EXPECT_EQ(base->fee(50), 0) << "the function of the derived class is another one";
    ASSERT_TRUE(succeeded(fee_hook.remove()));
    base = &account;
    EXPECT_EQ(base->fee(50), 5);
}

#endif

// Structures as results

struct Large {
    long long values[5];
};
struct Small {
    float x;
    float y;
};

NOINLINE Large make_large(int value) {
    Large result = {};
    for (int i = 0; i < 5; ++i) {
        result.values[i] = value * i;
    }
    return result;
}
NOINLINE Small make_small(float value) {
    volatile float x = value;
    return {x + 1, x + 2};
}

namespace {

Hook<Large(int)> large_hook;
Large larger(int value) {
    Large result = large_hook.original(value);
    result.values[4] += 1000;
    return result;
}
Hook<Small(float)> small_hook;
Small smaller(float value) {
    Small result = small_hook.original(value);
    result.y = -result.y;
    return result;
}

}  // namespace

TEST(Functions, CanReturnStructures) {
    ASSERT_TRUE(succeeded(large_hook.install(&make_large, &larger)));
    ASSERT_TRUE(succeeded(small_hook.install(&make_small, &smaller)));
    EXPECT_EQ(make_large(3).values[4], 1012);
    EXPECT_EQ(make_large(3).values[1], 3);
    EXPECT_EQ(make_small(1).x, 2);
    EXPECT_EQ(make_small(1).y, -3);
    ASSERT_TRUE(succeeded(large_hook.remove()));
    ASSERT_TRUE(succeeded(small_hook.remove()));
    EXPECT_EQ(make_large(3).values[4], 12);
    EXPECT_EQ(make_small(1).y, 3);
}

// Many arguments: some of them are on the stack.

NOINLINE double many(int a, double b, int c, double d, int e, double f, int g, double h, int i, double j, long long k, float l) {
    return a + 2 * b + 3 * c + 4 * d + 5 * e + 6 * f + 7 * g + 8 * h + 9 * i + 10 * j + 11 * static_cast<double>(k) + 12 * l;
}

namespace {

Hook<double(int, double, int, double, int, double, int, double, int, double, long long, float)> many_hook;
double more(int a, double b, int c, double d, int e, double f, int g, double h, int i, double j, long long k, float l) {
    return many_hook.original(a, b, c, d, e, f, g, h, i, j, k, l) + 0.5;
}

}  // namespace

TEST(Functions, CanHaveManyParameters) {
    const double before = many(1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12);
    ASSERT_TRUE(succeeded(many_hook.install(&many, &more)));
    EXPECT_EQ(many(1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12), before + 0.5);
    ASSERT_TRUE(succeeded(many_hook.remove()));
    EXPECT_EQ(many(1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12), before);
}

// Variable arguments

NOINLINE int sum(int count, ...) {
    std::va_list list;
    va_start(list, count);
    int result = 0;
    for (int i = 0; i < count; ++i) {
        result += va_arg(list, int);
    }
    va_end(list);
    return result;
}

namespace {

Hook<int(int, ...)> sum_hook;
int product(int count, ...) {
    std::va_list list;
    va_start(list, count);
    int result = 1;
    for (int i = 0; i < count; ++i) {
        result *= va_arg(list, int);
    }
    va_end(list);
    return result;
}

}  // namespace

TEST(Functions, CanHaveVariableArguments) {
    ASSERT_TRUE(succeeded(sum_hook.install(&sum, &product)));
    EXPECT_EQ(sum(3, 4, 5, 6), 120);
    EXPECT_EQ(sum_hook.original(3, 4, 5, 6), 15) << "possible if the arguments are known";
    ASSERT_TRUE(succeeded(sum_hook.remove()));
    EXPECT_EQ(sum(3, 4, 5, 6), 15);
}

// Recursion

NOINLINE unsigned factorial(unsigned n) { return n < 2 ? 1 : n * factorial(n - 1); }

namespace {

int factorial_calls = 0;
Hook<unsigned(unsigned)> factorial_hook;
unsigned counted_factorial(unsigned n) {
    ++factorial_calls;
    return n < 2 ? factorial_hook.original(n) : n * counted_factorial(n - 1);
}

}  // namespace

TEST(Functions, CanBeRecursive) {
    ASSERT_TRUE(succeeded(factorial_hook.install(&factorial, &counted_factorial)));
    factorial_calls = 0;
    EXPECT_EQ(factorial(6), 720U);
    EXPECT_EQ(factorial_calls, 6);
}

// Exceptions

NOINLINE void throw_if_negative(int value) {
    if (value < 0) {
        throw std::out_of_range("negative");
    }
}

NOINLINE int check_twice(int value) {
    throw_if_negative(value);
    throw_if_negative(value - 1);
    return 1;
}

namespace {

int destroyed = 0;
struct Counted {
    ~Counted() { ++destroyed; }
};

Hook<int(int)> check_hook;
int checked(int value) {
    const Counted counted;
    return check_hook.original(value) + 1;
}

Hook<void(int)> throw_hook;
void throw_or_not(int value) {
    const Counted counted;
    throw_hook.original(value);
}

}  // namespace

TEST(Exceptions, PassThroughTheReplacement) {
    ASSERT_TRUE(succeeded(throw_hook.install(&throw_if_negative, &throw_or_not)));
    ASSERT_TRUE(succeeded(check_hook.install(&check_twice, &checked)));
    destroyed = 0;
    EXPECT_EQ(check_twice(1), 2);
    EXPECT_EQ(destroyed, 3);
    EXPECT_THROW(check_twice(-1), std::out_of_range);
    EXPECT_EQ(destroyed, 5);
    EXPECT_THROW(check_twice(0), std::out_of_range);
    EXPECT_EQ(destroyed, 8);
    ASSERT_TRUE(succeeded(throw_hook.remove()));
    ASSERT_TRUE(succeeded(check_hook.remove()));
}

#if defined(__linux__)

// A function with a call that is one of the moved instructions.
__asm__(
    ".text\n"
    ".globl begins_with_call\n"
    ".type begins_with_call, @function\n"
    "begins_with_call:\n"
    ".cfi_startproc\n"
    "    push %rbx\n"
    ".cfi_adjust_cfa_offset 8\n"
    ".cfi_rel_offset rbx, 0\n"
    "    call *call_target(%rip)\n"
    "    mov $1, %eax\n"
    "    pop %rbx\n"
    ".cfi_adjust_cfa_offset -8\n"
    "    ret\n"
    ".cfi_endproc\n"
    ".size begins_with_call, . - begins_with_call\n");
extern "C" {
int begins_with_call(int);
void (*call_target)(int) = &throw_if_negative;
}

TEST(Exceptions, PassThroughMovedCalls) {
    const auto* code = static_cast<const std::uint8_t*>(address(&begins_with_call));
    const hook::detail::Beginning beginning = hook::detail::examine(code, 16, reinterpret_cast<std::uintptr_t>(code), hook::detail::native_mode, true);
    ASSERT_EQ(beginning.instructions[beginning.count - 1].flow, hook::detail::Flow::call_indirect);
    ASSERT_TRUE(succeeded(check_hook.install(&begins_with_call, &checked)));
    destroyed = 0;
    EXPECT_EQ(begins_with_call(1), 2);
    EXPECT_THROW(begins_with_call(-1), std::out_of_range);
    EXPECT_EQ(destroyed, 2);
    ASSERT_TRUE(succeeded(check_hook.remove()));
}

#endif

// Functions of the system

#if defined(__linux__)

#if !defined(WITH_THREAD_SANITIZER)  // which needs these functions at any time

namespace {

int system_calls = 0;

template <typename Function>
struct Counting;
template <typename Result, typename... Arguments>
struct Counting<Result(Arguments...)> {
    static Hook<Result(Arguments...)> hook;
    static Result call(Arguments... arguments) {
        ++system_calls;
        return hook.original(arguments...);
    }
};
template <typename Result, typename... Arguments>
Hook<Result(Arguments...)> Counting<Result(Arguments...)>::hook;

// Installs and removes the hook several times, also while others are installed.
template <typename Function>
void check_system_function(const char* name) {
    SCOPED_TRACE(name);
    Hook<Function>& hook = Counting<Function>::hook;
    Hook<int(int)> other;
    const Memory target(load_argument(0) + nops(5) + Bytes{0xc3});
    for (int i = 0; i < 3; ++i) {
        ASSERT_TRUE(succeeded(hook.install("libc.so.6", name, &Counting<Function>::call)));
        ASSERT_TRUE(succeeded(other.install(target.function(), +[](int value) { return value + 1; })));
        EXPECT_EQ(target.function()(1), 2);
        ASSERT_TRUE(succeeded(other.remove()));
        ASSERT_TRUE(succeeded(hook.remove()));
    }
}

}  // namespace

// The library itself or its callers use these functions.
TEST(SystemFunctions, ThatTheLibraryNeedsCanBeHooked) {
    check_system_function<int(void*, std::size_t, int)>("mprotect");
    check_system_function<int(void*, std::size_t)>("munmap");
    check_system_function<void*(std::size_t)>("malloc");
    check_system_function<void(void*)>("free");
    check_system_function<int(pthread_mutex_t*)>("pthread_mutex_lock");
    check_system_function<int(pthread_mutex_t*)>("pthread_mutex_unlock");
    check_system_function<int(int, const struct sigaction*, struct sigaction*)>("sigaction");
    check_system_function<int(const timespec*, timespec*)>("nanosleep");
    check_system_function<void*(void*, int, std::size_t)>("memset");
    check_system_function<void*(void*, const void*, std::size_t)>("memcpy");
}
#endif

namespace {

Hook<ssize_t(int, void*, std::size_t)> read_hook;
ssize_t read_nothing(int, void*, std::size_t) { return 0; }

}  // namespace

TEST(SystemFunctions, AreFoundByName) {
    for (const char* library : {static_cast<const char*>("libc.so.6"), static_cast<const char*>(nullptr)}) {
        // The compiler may replace a direct call by one of a checked variant. The first call also makes
        // the system look up the address, if another library stands in for the function.
        ssize_t (*volatile call)(int, void*, std::size_t) = &read;
        char byte = 0;
        EXPECT_EQ(call(-1, &byte, 1), -1);
        ASSERT_TRUE(succeeded(read_hook.install(library, "read", &read_nothing)));
        EXPECT_EQ(call(-1, &byte, 1), 0);
        ASSERT_TRUE(succeeded(read_hook.remove()));
        EXPECT_EQ(call(-1, &byte, 1), -1);
    }
}

#else

namespace {

Hook<DWORD WINAPI()> tick_hook;
DWORD WINAPI fixed_tick() { return 12345; }

}  // namespace

TEST(SystemFunctions, AreFoundByName) {
    ASSERT_TRUE(succeeded(tick_hook.install("kernel32.dll", "GetTickCount", &fixed_tick)));
    EXPECT_EQ(GetTickCount(), 12345U);
    ASSERT_TRUE(succeeded(tick_hook.remove()));
    EXPECT_NE(GetTickCount(), 12345U);
    ASSERT_TRUE(succeeded(tick_hook.install(&GetTickCount, &fixed_tick)));
    EXPECT_EQ(GetTickCount(), 12345U);
}

// Conventions of 32-bit Windows; on 64-bit Windows there is only one.
NOINLINE int __stdcall stdcall_function(int a, int b) {
    volatile int result = a - b;
    return result;
}
NOINLINE int __fastcall fastcall_function(int a, int b, int c) {
    volatile int result = a - b;
    return result - c;
}
NOINLINE int __cdecl cdecl_function(int a, int b) {
    volatile int result = a - b;
    return result;
}

namespace {

Hook<int __stdcall(int, int)> stdcall_hook;
int __stdcall stdcall_replacement(int a, int b) { return 10 * stdcall_hook.original(a, b); }
Hook<int __fastcall(int, int, int)> fastcall_hook;
int __fastcall fastcall_replacement(int a, int b, int c) { return 10 * fastcall_hook.original(a, b, c); }
Hook<int __cdecl(int, int)> cdecl_hook;
int __cdecl cdecl_replacement(int a, int b) { return 10 * cdecl_hook.original(a, b); }

}  // namespace

TEST(SystemFunctions, CallingConventions) {
    ASSERT_TRUE(succeeded(stdcall_hook.install(&stdcall_function, &stdcall_replacement)));
    ASSERT_TRUE(succeeded(fastcall_hook.install(&fastcall_function, &fastcall_replacement)));
    ASSERT_TRUE(succeeded(cdecl_hook.install(&cdecl_function, &cdecl_replacement)));
    for (int i = 0; i < 1000; ++i) {  // a wrong convention would shift the stack
        ASSERT_EQ(stdcall_function(5, 3), 20);
        ASSERT_EQ(fastcall_function(5, 3, 1), 10);
        ASSERT_EQ(cdecl_function(5, 3), 20);
    }
}

#endif

// Functions that are only a jump

namespace {

int plus_hundred(int value) { return value + 100; }

}  // namespace

#if defined(__linux__)

// A function of another library that is called through a pointer in memory that cannot be written:
// this is how a program calls imported functions.
__asm__(
    ".text\n"
    ".globl import_stub\n"
    ".type import_stub, @function\n"
    "import_stub:\n"
    "    endbr64\n"
    "    jmp *getppid@GOTPCREL(%rip)\n"
    ".size import_stub, . - import_stub\n"
    ".globl jump_stub\n"
    ".type jump_stub, @function\n"
    "jump_stub:\n"
    "    .byte 0xe9\n"
    "    .long behind_stub - . - 4\n"
    "    .skip 40, 0xcc\n"
    ".globl behind_stub\n"
    ".type behind_stub, @function\n"
    "behind_stub:\n"
    "    lea 7(%rdi), %eax\n"
    "    nop\n"
    "    nop\n"
    "    ret\n"
    ".globl loop_with_condition_at_the_end\n"
    ".type loop_with_condition_at_the_end, @function\n"
    "loop_with_condition_at_the_end:\n"
    "    endbr64\n"
    "    jmp 2f\n"
    "1:  sub $3, %edi\n"
    "2:  cmp $10, %edi\n"
    "    jg 1b\n"
    "    mov %edi, %eax\n"
    "    ret\n"
    ".globl variable_stub\n"
    ".type variable_stub, @function\n"
    "variable_stub:\n"
    "    jmp *behind_pointer(%rip)\n"
    ".data\n"
    "behind_pointer: .quad behind_stub\n"
    ".text\n");
extern "C" {
int import_stub();
int jump_stub(int);
int behind_stub(int);
int variable_stub(int);
int loop_with_condition_at_the_end(int);
}

TEST(Stubs, AreFollowed) {
    Hook<int()> import_hook;
    ASSERT_TRUE(succeeded(import_hook.install(&import_stub, +[]() { return -5; })));
    EXPECT_EQ(getppid(), -5) << "the function itself is hooked";
    EXPECT_EQ(import_stub(), -5);
    EXPECT_GT(import_hook.original(), -1);
    ASSERT_TRUE(succeeded(import_hook.remove()));

    Hook<int(int)> hook;
    ASSERT_TRUE(succeeded(hook.install(&jump_stub, &plus_hundred)));
    EXPECT_EQ(jump_stub(1), 101);
    EXPECT_EQ(behind_stub(1), 101);
    Hook<int(int)> second;
    EXPECT_TRUE(has_code(second.install(&behind_stub, &plus_hundred), Code::already_hooked));
    ASSERT_TRUE(succeeded(hook.remove()));
    EXPECT_TRUE(has_code(hook.install(&jump_stub, &behind_stub), Code::same_address));
    EXPECT_NE(hook::describe(address(&jump_stub)).find(" is a jump to\n"), std::string::npos);
}

TEST(Stubs, AreHookedThemselvesIfWanted) {
    hook::Options options;
    options.follow_jumps = false;
    Hook<int(int)> hook;
    ASSERT_TRUE(succeeded(hook.install(&jump_stub, &plus_hundred, options)));
    EXPECT_EQ(jump_stub(1), 101);
    EXPECT_EQ(behind_stub(1), 8);
    EXPECT_EQ(hook.original(1), 8);
}

TEST(Stubs, JumpsInsideOfAFunctionAreNotFollowed) {
    Hook<int(int)> hook;
    ASSERT_TRUE(succeeded(hook.install(&loop_with_condition_at_the_end, &plus_hundred)));
    EXPECT_EQ(loop_with_condition_at_the_end(20), 120);
    EXPECT_EQ(hook.original(20), 8);
    EXPECT_EQ(hook.original(5), 5);
    ASSERT_TRUE(succeeded(hook.remove()));
    EXPECT_EQ(loop_with_condition_at_the_end(20), 8);
}

TEST(Stubs, PointersOfTheProgramAreNotFollowed) {
    Hook<int(int)> hook;
    ASSERT_TRUE(succeeded(hook.install(&variable_stub, &plus_hundred)));
    EXPECT_EQ(variable_stub(1), 101);
    EXPECT_EQ(behind_stub(1), 8);
    EXPECT_EQ(hook.original(1), 8);
}

#endif

TEST(Stubs, JumpsToGeneratedCodeAreNotFollowed) {
    // Such a jump can be the hook of somebody else.
    const Memory function(Bytes{0xe9, 11, 0, 0, 0} + nops(11) + load_argument(0) + nops(5) + Bytes{0xc3});
    Hook<int(int)> hook;
    ASSERT_TRUE(succeeded(hook.install(function.function(), &plus_hundred)));
    EXPECT_EQ(function.function()(1), 101);
    EXPECT_EQ(function.function(16)(1), 1);
    EXPECT_EQ(hook.original(1), 1);
}
