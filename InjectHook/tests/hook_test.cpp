// The interface: hooks, errors, several hooks at once, and what must not change after an error.
#include <hook/hook.hpp>

#include <cstdlib>
#include <new>
#include <type_traits>
#include <utility>

#include "HookLib.h"
#include "support.hpp"

#if defined(__linux__)
#include <fcntl.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <unistd.h>
#endif

using hook::Code;
using hook::Hook;
using hook::Options;

#if !defined(WITH_THREAD_SANITIZER)  // which has its own functions

extern bool memory_is_full;  // see allocation.cpp

#endif

static volatile int zero = 0;

NOINLINE int add(int a, int b) {
    const int sum = a + zero;
    return sum + b + zero;
}

NOINLINE int subtract(int a, int b) {
    const int difference = a + zero;
    return difference - b - zero;
}

namespace {

int multiply(int a, int b) { return a * b; }

Hook<int(int, int)> guard;

int add_and_double(int a, int b) { return 2 * guard.original(a, b); }

// add eax twice: a function int(int) with exactly known instructions.
Bytes doubling() { return load_argument(0) + Bytes{0x01, 0xc0} + nops(5) + Bytes{0xc3}; }
int minus_one(int) { return -1; }

template <typename Function>
void* address(Function* function) {
    return reinterpret_cast<void*>(function);
}

}  // namespace

TEST(Hook, RedirectsCalls) {
    const Snapshot before(address(&add));
    EXPECT_EQ(add(3, 4), 7);
    ASSERT_TRUE(succeeded(guard.install(&add, &multiply)));
    EXPECT_TRUE(guard.installed());
    EXPECT_TRUE(guard.enabled());
    EXPECT_EQ(hook::count(), 1U);
    EXPECT_EQ(add(3, 4), 12);
    ASSERT_TRUE(succeeded(guard.remove()));
    EXPECT_FALSE(guard.installed());
    EXPECT_FALSE(guard.enabled());
    EXPECT_EQ(add(3, 4), 7);
    EXPECT_TRUE(before.same());
}

TEST(Hook, KeepsAWayToTheOriginal) {
    ASSERT_TRUE(succeeded(guard.install(&add, &add_and_double)));
    EXPECT_EQ(add(3, 4), 14);
    EXPECT_EQ(guard.original(3, 4), 7);
    ASSERT_TRUE(succeeded(guard.disable()));
    EXPECT_TRUE(guard.installed());
    EXPECT_FALSE(guard.enabled());
    EXPECT_EQ(add(3, 4), 7);
    EXPECT_EQ(guard.original(3, 4), 7);
    ASSERT_TRUE(succeeded(guard.disable()));
    ASSERT_TRUE(succeeded(guard.enable()));
    ASSERT_TRUE(succeeded(guard.enable()));
    EXPECT_EQ(add(3, 4), 14);
    ASSERT_TRUE(succeeded(guard.remove()));
    EXPECT_EQ(guard.original(3, 4), 7);
    EXPECT_EQ(guard.original_function(), &add);
}

TEST(Hook, IsRemovedWithItsOwner) {
    const Snapshot before(address(&add));
    {
        Hook<int(int, int)> local;
        ASSERT_TRUE(succeeded(local.install(&add, &multiply)));
        EXPECT_EQ(add(3, 4), 12);
    }
    EXPECT_EQ(add(3, 4), 7);
    EXPECT_TRUE(before.same());
}

TEST(Hook, CanBeMoved) {
    static_assert(!std::is_copy_constructible<Hook<int()>>::value, "");
    static_assert(!std::is_copy_assignable<Hook<int()>>::value, "");
    const Snapshot before(address(&add));
    {
        Hook<int(int, int)> first;
        ASSERT_TRUE(succeeded(first.install(&add, &multiply)));
        Hook<int(int, int)> second(std::move(first));
        EXPECT_FALSE(first.installed());
        EXPECT_TRUE(second.installed());
        EXPECT_EQ(add(3, 4), 12);
        Hook<int(int, int)> third;
        ASSERT_TRUE(succeeded(third.install(&subtract, &multiply)));
        EXPECT_EQ(subtract(3, 4), 12);
        third = std::move(second);
        EXPECT_EQ(subtract(3, 4), -1) << "the old hook of the object must be removed";
        EXPECT_EQ(add(3, 4), 12);
        EXPECT_EQ(third.original(3, 4), 7);
    }
    EXPECT_TRUE(before.same());
}

TEST(Hook, StaysAfterRelease) {
    {
        Hook<int(int, int)> local;
        ASSERT_TRUE(succeeded(local.install(&add, &multiply)));
        local.release();
        EXPECT_TRUE(local.installed());
    }
    EXPECT_EQ(add(3, 4), 12);
    EXPECT_EQ(hook::count(), 1U);
    ASSERT_TRUE(succeeded(hook::remove_all()));
    EXPECT_EQ(add(3, 4), 7);
    EXPECT_EQ(hook::count(), 0U);
}

TEST(Hook, CanBeRemovedAfterRelease) {
    Hook<int(int, int)> local;
    local.release();  // nothing happens without a hook
    ASSERT_TRUE(succeeded(local.install(&add, &multiply)));
    local.release();
    ASSERT_TRUE(succeeded(local.remove()));
    EXPECT_EQ(add(3, 4), 7);
    ASSERT_TRUE(succeeded(local.install(&add, &multiply)));  // the release belongs to the old hook
}

TEST(Hook, CanBeInstalledAgainAndSomewhereElse) {
    Hook<int(int, int)> local;
    for (int i = 0; i < 3; ++i) {
        ASSERT_TRUE(succeeded(local.install(&add, &multiply)));
        EXPECT_EQ(add(3, 4), 12);
        EXPECT_EQ(local.original(3, 4), 7);
        ASSERT_TRUE(succeeded(local.remove()));
        ASSERT_TRUE(succeeded(local.install(&subtract, &multiply)));
        EXPECT_EQ(subtract(3, 4), 12);
        EXPECT_EQ(local.original(3, 4), -1);
        ASSERT_TRUE(succeeded(local.remove()));
    }
}

// Is there a function install() for these types?
template <typename Function, typename Target, typename Replacement, typename = void>
struct CanInstall : std::false_type {};
template <typename Function, typename Target, typename Replacement>
struct CanInstall<Function, Target, Replacement,
                  std::void_t<decltype(std::declval<Hook<Function>&>().install(std::declval<Target>(), std::declval<Replacement>()))>>
    : std::true_type {};

TEST(Hook, NeedsFittingTypes) {
    using Int = int (*)(int, int);
    using Long = long (*)(int, int);
    using Short = int (*)(int);
    static_assert(CanInstall<int(int, int), Int, Int>::value, "");
    static_assert(!CanInstall<int(int, int), Long, Int>::value, "");
    static_assert(!CanInstall<int(int, int), Int, Long>::value, "");
    static_assert(!CanInstall<int(int, int), Int, Short>::value, "");
    static_assert(!CanInstall<int(int, int), void*, Int>::value, "");
#if defined(_WIN32) && !defined(_WIN64)
    using Cdecl = int(__cdecl*)(int);
    using Stdcall = int(__stdcall*)(int);
    using Fastcall = int(__fastcall*)(int);
    static_assert(CanInstall<int __stdcall(int), Stdcall, Stdcall>::value, "");
    static_assert(!CanInstall<int __stdcall(int), Stdcall, Cdecl>::value, "");
    static_assert(!CanInstall<int __stdcall(int), Stdcall, Fastcall>::value, "");
    static_assert(!CanInstall<int(int), Stdcall, Cdecl>::value, "");
#endif
}

TEST(Hook, WorksWithoutTypes) {
    hook::UntypedHook untyped;
    EXPECT_EQ(untyped.original(), nullptr);
    ASSERT_TRUE(succeeded(untyped.install(address(&add), address(&multiply))));
    EXPECT_EQ(add(3, 4), 12);
    EXPECT_EQ(reinterpret_cast<int (*)(int, int)>(untyped.original())(3, 4), 7);
    ASSERT_TRUE(succeeded(untyped.remove()));

    Hook<int(int, int)> typed;
    ASSERT_TRUE(succeeded(typed.install_address(address(&add), &multiply)));
    EXPECT_EQ(add(3, 4), 12);
}

// Errors

namespace {

// Tries to install a hook that must be refused, and checks that nothing has changed.
template <typename... Arguments>
void expect_refusal(Code code, const void* target, Arguments... arguments) {
    const Snapshot before(target);
    Hook<int(int)> local;
    const hook::Error error = local.install_address(arguments...);
    EXPECT_TRUE(has_code(error, code));
    EXPECT_TRUE(before.same());
    EXPECT_FALSE(local.installed());
    EXPECT_EQ(local.original_function(), nullptr);
}

}  // namespace

TEST(Errors, NoError) {
    const hook::Error error;
    EXPECT_FALSE(error);
    EXPECT_EQ(error.code(), Code::none);
    EXPECT_STREQ(error.message(), "no error");
    EXPECT_EQ(error.address(), nullptr);
}

TEST(Errors, NullAddress) {
    const Memory function(doubling());
    Hook<int(int)> local;
    EXPECT_TRUE(has_code(local.install_address(nullptr, &minus_one), Code::null_address));
    expect_refusal(Code::null_address, function.data(), function.data(), nullptr);
    EXPECT_TRUE(has_code(local.install("libc.so.6", nullptr, &minus_one), Code::null_address));
    EXPECT_EQ(hook::count(), 0U);
}

TEST(Errors, SameAddress) {
    const Memory function(doubling());
    expect_refusal(Code::same_address, function.data(), function.data(), function.function());
}

TEST(Errors, AlreadyHooked) {
    const Memory function(doubling());
    Hook<int(int)> first;
    Hook<int(int)> second;
    ASSERT_TRUE(succeeded(first.install(function.function(), &minus_one)));
    const Snapshot hooked(function.data());
    EXPECT_TRUE(has_code(first.install(function.function(), &minus_one), Code::already_hooked));
    EXPECT_TRUE(has_code(second.install(function.function(), &minus_one), Code::already_hooked));
    EXPECT_FALSE(second.installed());
    // A hook that is switched off still owns the function.
    ASSERT_TRUE(succeeded(first.disable()));
    EXPECT_TRUE(has_code(second.install(function.function(), &minus_one), Code::already_hooked));
    ASSERT_TRUE(succeeded(first.enable()));
    EXPECT_TRUE(hooked.same());
    EXPECT_EQ(function.function()(4), -1);
    ASSERT_TRUE(succeeded(first.remove()));
    EXPECT_EQ(function.function()(4), 8);
    ASSERT_TRUE(succeeded(second.install(function.function(), &minus_one)));
}

TEST(Errors, AlreadyHookedInTheMiddle) {
    const Memory function(nops(20) + doubling());
    Hook<int(int)> first;
    Hook<int(int)> second;
    ASSERT_TRUE(succeeded(first.install(function.function(8), &minus_one)));
    for (const std::size_t offset : {4U, 7U, 9U, 12U}) {
        EXPECT_TRUE(has_code(second.install(function.function(offset), &minus_one), Code::already_hooked)) << offset;
    }
    ASSERT_TRUE(succeeded(second.install(function.function(3), &minus_one)));
    ASSERT_TRUE(succeeded(second.remove()));
    ASSERT_TRUE(succeeded(second.install(function.function(13), &minus_one)));
    EXPECT_EQ(hook::count(), 2U);
}

TEST(Errors, NotHooked) {
    Hook<int(int, int)> local;
    EXPECT_TRUE(has_code(local.remove(), Code::not_hooked));
    EXPECT_TRUE(has_code(local.enable(), Code::not_hooked));
    EXPECT_TRUE(has_code(local.disable(), Code::not_hooked));
    ASSERT_TRUE(succeeded(local.install(&add, &multiply)));
    ASSERT_TRUE(succeeded(local.remove()));
    EXPECT_TRUE(has_code(local.remove(), Code::not_hooked));
    EXPECT_TRUE(has_code(local.enable(), Code::not_hooked));
    EXPECT_EQ(add(3, 4), 7);
}

TEST(Errors, NotAccessible) {
    Memory memory(3 * 4096);
    memory.write(0, doubling());
    for (const Protection protection : {Protection::read, Protection::read_write}) {
        memory.protect(protection);
        expect_refusal(Code::not_accessible, memory.data(), memory.data(), &minus_one);
    }
    const Memory function(doubling());
    expect_refusal(Code::not_accessible, function.data(), function.data(), memory.function());

    memory.protect(Protection::none);
    Hook<int(int)> local;
    EXPECT_TRUE(has_code(local.install(memory.function(), &minus_one), Code::not_accessible));
    std::uint8_t* const old_place = memory.data();
    memory.free();
    EXPECT_TRUE(has_code(local.install_address(old_place, &minus_one), Code::not_accessible));
    EXPECT_TRUE(has_code(local.install_address(reinterpret_cast<void*>(16), &minus_one), Code::not_accessible));
    EXPECT_TRUE(has_code(local.install_address(reinterpret_cast<void*>(~std::uintptr_t{0}), &minus_one), Code::not_accessible));
    EXPECT_TRUE(has_code(local.install_address(reinterpret_cast<void*>(~std::uintptr_t{0} / 2 + 100), &minus_one), Code::not_accessible));
    EXPECT_EQ(hook::count(), 0U);
}

TEST(Errors, NotAccessibleBehindTheFirstBytes) {
    Memory memory(2 * 4096);
    memory.write(4096 - 3, nops(3) + doubling());
    memory.protect(Protection::read_execute, 0, 4096);
    // The function goes on in memory that is not executable.
    const Snapshot before(memory.data() + 4096 - 3);
    Hook<int(int)> local;
    EXPECT_TRUE(has_code(local.install(memory.function(4096 - 3), &minus_one), Code::not_accessible));
    EXPECT_TRUE(before.same());
}

TEST(Errors, TooShort) {
    const Memory function(Bytes{0x31, 0xc0, 0xc3} + nops(20));
    expect_refusal(Code::too_short, function.data(), function.data(), &minus_one);
    Options options;
    options.original = false;
    expect_refusal(Code::too_short, function.data(), function.data(), &minus_one, options);
    Hook<int(int)> local;
    EXPECT_NE(std::string(local.install(function.function(), &minus_one).message()).find(": 31 c0 c3)"), std::string::npos);
}

TEST(Errors, CannotMove) {
    // The loop leads back to the second instruction.
    const Memory loop(load_argument(1) + Bytes{0x31, 0xc0, 0x01, 0xc8, 0x90, 0x90, 0x90, 0xff, 0xc9, 0x75, 0xf7, 0xc3});
    EXPECT_EQ(loop.function()(4), 10);
    expect_refusal(Code::cannot_move, loop.data(), loop.data(), &minus_one);
    // Without a way to the original it does not matter.
    Options options;
    options.original = false;
    Hook<int(int)> local;
    ASSERT_TRUE(succeeded(local.install(loop.function(), &minus_one, options)));
    EXPECT_EQ(loop.function()(4), -1);
    EXPECT_EQ(local.original_function(), nullptr);
    ASSERT_TRUE(succeeded(local.remove()));
    EXPECT_EQ(loop.function()(4), 10);
    EXPECT_EQ(local.original_function(), nullptr);

    const Memory unknown(Bytes{0x90, 0x0f, 0x04} + nops(20));
    expect_refusal(Code::cannot_move, unknown.data(), unknown.data(), &minus_one);
    expect_refusal(Code::cannot_move, unknown.data(), unknown.data(), &minus_one, options);
    const hook::Error error = local.install(unknown.function(), &minus_one);
    EXPECT_EQ(error.address(), unknown.data() + 1);
    EXPECT_NE(std::string(error.message()).find("not known"), std::string::npos);
    EXPECT_NE(std::string(error.message()).find(": 0f 04 90"), std::string::npos);

    const Memory breakpoint(Bytes{0xcc} + nops(20));
    expect_refusal(Code::cannot_move, breakpoint.data(), breakpoint.data(), &minus_one);
    EXPECT_NE(std::string(local.install(breakpoint.function(), &minus_one).message()).find("breakpoint"), std::string::npos);
}

#if !defined(WITH_THREAD_SANITIZER)
TEST(Errors, OutOfMemory) {
    const Memory function(doubling());
    const Snapshot before(function.data());
    Hook<int(int)> local;
    hook::Transaction transaction;
    memory_is_full = true;
    const hook::Error error = local.install(function.function(), &minus_one);
    transaction.install(local, function.function(), &minus_one);
    const hook::Error second_error = transaction.commit();
    memory_is_full = false;
    EXPECT_TRUE(has_code(error, Code::out_of_memory));
    EXPECT_TRUE(has_code(second_error, Code::out_of_memory));
    EXPECT_TRUE(before.same());
    ASSERT_TRUE(succeeded(transaction.commit()));  // empty
    EXPECT_FALSE(local.installed());
    ASSERT_TRUE(succeeded(local.install(function.function(), &minus_one)));
}
#endif

TEST(Errors, NameNotFound) {
#if defined(_WIN32)
    constexpr const char* library = "kernel32.dll";
#else
    constexpr const char* library = "libc.so.6";
#endif
    Hook<int(int)> local;
    EXPECT_TRUE(has_code(local.install("no such library", "getpid", &minus_one), Code::name_not_found));
    EXPECT_TRUE(has_code(local.install(library, "no such function", &minus_one), Code::name_not_found));
    EXPECT_TRUE(has_code(local.install(nullptr, "no such function", &minus_one), Code::name_not_found));
    EXPECT_FALSE(local.installed());
}

TEST(Errors, ChangedByOthers) {
    Memory function(doubling());
    Hook<int(int)> local;
    ASSERT_TRUE(succeeded(local.install(function.function(), &minus_one)));
    function.protect(Protection::everything);
    const std::uint8_t old_byte = function.data()[1];
    function.data()[1] ^= 1;
    const Snapshot changed(function.data());
    EXPECT_TRUE(has_code(local.remove(), Code::changed_by_others));
    EXPECT_TRUE(has_code(local.disable(), Code::changed_by_others));
    EXPECT_TRUE(has_code(hook::remove_all(), Code::changed_by_others));
    EXPECT_TRUE(changed.same());
    EXPECT_TRUE(local.installed());
    EXPECT_EQ(local.original(4), 8);
    function.data()[1] = old_byte;
    ASSERT_TRUE(succeeded(local.remove()));
    EXPECT_EQ(function.function()(4), 8);
}

TEST(Errors, RestoredByOthers) {
    Memory function(doubling());
    Hook<int(int)> local;
    ASSERT_TRUE(succeeded(local.install(function.function(), &minus_one)));
    function.protect(Protection::everything);
    function.write(0, doubling());
    // There is nothing left to remove, and the function can be hooked again.
    EXPECT_TRUE(has_code(local.remove(), Code::changed_by_others));
    EXPECT_FALSE(local.installed());
    EXPECT_EQ(hook::count(), 0U);
    EXPECT_EQ(function.function()(4), 8);
    ASSERT_TRUE(succeeded(local.install(function.function(), &minus_one)));
    function.write(0, doubling());
    Hook<int(int)> other;
    ASSERT_TRUE(succeeded(other.install(function.function(), &minus_one)));
    EXPECT_FALSE(local.installed());
    EXPECT_EQ(function.function()(4), -1);
    EXPECT_EQ(hook::count(), 1U);
}

TEST(Errors, ChangedWhileSwitchedOff) {
    Memory function(doubling());
    Hook<int(int)> local;
    ASSERT_TRUE(succeeded(local.install(function.function(), &minus_one)));
    ASSERT_TRUE(succeeded(local.disable()));
    function.protect(Protection::everything);
    function.data()[0] = 0x90;
    const Snapshot changed(function.data());
    EXPECT_TRUE(has_code(local.enable(), Code::changed_by_others));
    EXPECT_TRUE(changed.same());
    ASSERT_TRUE(succeeded(local.remove()));  // the hook is not in the function, so nothing is written
    EXPECT_EQ(function.data()[0], 0x90);
}

TEST(Errors, ModuleGone) {
    for (const bool enabled : {true, false}) {
        Memory function(doubling());
        Hook<int(int)> local;
        ASSERT_TRUE(succeeded(local.install(function.function(), &minus_one)));
        if (!enabled) {
            ASSERT_TRUE(succeeded(local.disable()));
        }
        function.free();
        EXPECT_TRUE(has_code(local.remove(), Code::module_gone));
        EXPECT_FALSE(local.installed());
        EXPECT_EQ(hook::count(), 0U);
        EXPECT_TRUE(has_code(local.remove(), Code::not_hooked));
    }
}

#if defined(_WIN32)

TEST(Errors, NeededByLibrary) {
    Hook<BOOL WINAPI(void*, SIZE_T, DWORD, DWORD*)> local;
    struct Replacement {
        static BOOL WINAPI protect(void*, SIZE_T, DWORD, DWORD*) { return FALSE; }
    };
    EXPECT_TRUE(has_code(local.install("kernel32.dll", "VirtualProtect", &Replacement::protect), Code::needed_by_library));
    EXPECT_TRUE(has_code(local.install(&VirtualProtect, &Replacement::protect), Code::needed_by_library));
}

#endif

#if defined(__linux__)

TEST(Errors, ProtectionCannotBeChanged) {
    const Memory function(doubling());
    const Memory other(doubling());
    constexpr long mseal = 462;  // forbids changes of the memory for ever
    if (syscall(mseal, function.data(), function.size(), 0) != 0) {
        GTEST_SKIP() << "the system cannot seal memory";
    }
    const Snapshot before(function.data());
    const Snapshot before_other(other.data());
    Hook<int(int)> local;
    const hook::Error error = local.install(function.function(), &minus_one);
    EXPECT_TRUE(has_code(error, Code::protection));
    EXPECT_EQ(error.system_code(), static_cast<unsigned long>(EPERM));
    EXPECT_NE(std::string(error.message()).find("system error 1"), std::string::npos);
    EXPECT_TRUE(before.same());

    // The first hook of the transaction is possible and must be taken back.
    Hook<int(int)> first;
    hook::Transaction transaction;
    transaction.install(first, other.function(), &minus_one);
    transaction.install(local, function.function(), &minus_one);
    EXPECT_TRUE(has_code(transaction.commit(), Code::protection));
    EXPECT_TRUE(before.same());
    EXPECT_TRUE(before_other.same());
    EXPECT_FALSE(first.installed());
    EXPECT_EQ(other.function()(4), 8);
}

TEST(Errors, SharedMemory) {
    const int file = memfd_create("shared", MFD_CLOEXEC);
    ASSERT_GE(file, 0);
    const Bytes code = doubling();
    ASSERT_EQ(write(file, code.data(), code.size()), static_cast<ssize_t>(code.size()));
    void* const memory = mmap(nullptr, code.size(), PROT_READ | PROT_EXEC, MAP_SHARED, file, 0);
    ASSERT_NE(memory, MAP_FAILED);
    expect_refusal(Code::not_accessible, memory, memory, &minus_one);
    munmap(memory, code.size());
    close(file);
}

TEST(Errors, NotSupportedWithoutProc) {
    const Memory function(doubling());
    const Snapshot before(function.data());
    Hook<int(int)> local;
    Hook<int(int)> installed;
    ASSERT_TRUE(succeeded(installed.install(&minus_one, function.function())));
    rlimit old = {};
    ASSERT_EQ(getrlimit(RLIMIT_NOFILE, &old), 0);
    const rlimit none = {0, old.rlim_max};
    ASSERT_EQ(setrlimit(RLIMIT_NOFILE, &none), 0);
    const hook::Error error = local.install(function.function(), &minus_one);
    const hook::Error second_error = installed.remove();
    ASSERT_EQ(setrlimit(RLIMIT_NOFILE, &old), 0);
    EXPECT_TRUE(has_code(error, Code::not_supported));
    EXPECT_TRUE(has_code(second_error, Code::not_supported));
    EXPECT_TRUE(installed.installed());
    ASSERT_TRUE(succeeded(installed.remove()));
    EXPECT_TRUE(before.same());
}

#endif

#if !defined(_WIN32) || defined(_WIN64)

namespace {

// A function in the middle of 8 GiB in which no other memory can be allocated.
class Desert {
public:
    static constexpr std::size_t size = std::size_t{8} << 30;

    explicit Desert(const Bytes& code) {
#if defined(_WIN32)
        begin_ = static_cast<std::uint8_t*>(VirtualAlloc(nullptr, size, MEM_RESERVE, PAGE_NOACCESS));
        if (begin_ != nullptr) {
            DWORD old = 0;
            VirtualAlloc(function(), 4096, MEM_COMMIT, PAGE_READWRITE);
            std::memcpy(function(), code.data(), code.size());
            VirtualProtect(function(), 4096, PAGE_EXECUTE_READ, &old);
        }
#else
        void* memory = mmap(nullptr, size, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
        if (memory != MAP_FAILED) {
            begin_ = static_cast<std::uint8_t*>(memory);
            mprotect(function(), 4096, PROT_READ | PROT_WRITE);
            std::memcpy(function(), code.data(), code.size());
            mprotect(function(), 4096, PROT_READ | PROT_EXEC);
        }
#endif
    }
    Desert(const Desert&) = delete;
    Desert& operator=(const Desert&) = delete;
    ~Desert() {
#if defined(_WIN32)
        VirtualFree(begin_, 0, MEM_RELEASE);
#else
        munmap(begin_, size);
#endif
    }

    bool exists() const { return begin_ != nullptr; }
    void* function() const { return begin_ + size / 2; }

private:
    std::uint8_t* begin_ = nullptr;
};

}  // namespace

TEST(Errors, NoNearMemory) {
    const Desert desert(doubling());
    if (!desert.exists()) {
        GTEST_SKIP() << "the system does not give 8 GiB of addresses";
    }
    expect_refusal(Code::no_near_memory, desert.function(), desert.function(), &minus_one);
}

#endif

// Transactions

TEST(Transaction, InstallsAndRemovesAll) {
    const Memory first(doubling());
    const Memory second(doubling());
    Hook<int(int)> first_hook;
    Hook<int(int)> second_hook;
    hook::Transaction transaction;
    transaction.install(first_hook, first.function(), &minus_one);
    transaction.install(second_hook, second.function(), minus_one);
    EXPECT_EQ(first.function()(4), 8) << "nothing happens before the commit";
    ASSERT_TRUE(succeeded(transaction.commit()));
    EXPECT_EQ(first.function()(4), -1);
    EXPECT_EQ(second.function()(4), -1);
    EXPECT_EQ(hook::count(), 2U);
    ASSERT_TRUE(succeeded(transaction.commit()));  // empty now
    transaction.remove(first_hook);
    transaction.remove(second_hook);
    ASSERT_TRUE(succeeded(transaction.commit()));
    EXPECT_EQ(first.function()(4), 8);
    EXPECT_EQ(second.function()(4), 8);
    EXPECT_EQ(hook::count(), 0U);
}

TEST(Transaction, DoesNothingIfOnePartIsImpossible) {
    const Memory first(doubling());
    const Memory second(doubling());
    const Memory bad(Bytes{0xc3} + nops(10));
    Hook<int(int)> installed;
    ASSERT_TRUE(succeeded(installed.install(second.function(), &minus_one)));
    const Snapshot before_first(first.data());
    const Snapshot before_second(second.data());
    const Snapshot before_bad(bad.data());
    for (int order = 0; order < 3; ++order) {
        Hook<int(int)> hooks[2];
        hook::Transaction transaction;
        for (int step = 0; step < 3; ++step) {
            switch ((order + step) % 3) {
            case 0:
                transaction.install(hooks[0], first.function(), &minus_one);
                break;
            case 1:
                transaction.install(hooks[1], bad.function(), &minus_one);
                break;
            default:
                transaction.remove(installed);
                break;
            }
        }
        EXPECT_TRUE(has_code(transaction.commit(), Code::too_short));
        EXPECT_TRUE(before_first.same());
        EXPECT_TRUE(before_second.same());
        EXPECT_TRUE(before_bad.same());
        EXPECT_FALSE(hooks[0].installed());
        EXPECT_FALSE(hooks[1].installed());
        EXPECT_TRUE(installed.installed());
    }
}

TEST(Transaction, RefusesTheSameFunctionTwice) {
    const Memory function(doubling());
    const Snapshot before(function.data());
    Hook<int(int)> hooks[2];
    hook::Transaction transaction;
    transaction.install(hooks[0], function.function(), &minus_one);
    transaction.install(hooks[1], function.function(), &minus_one);
    EXPECT_TRUE(has_code(transaction.commit(), Code::already_hooked));
    EXPECT_TRUE(before.same());
    transaction.install(hooks[0], function.function(), &minus_one);
    transaction.install(hooks[0], function.function(), &minus_one);
    EXPECT_TRUE(has_code(transaction.commit(), Code::already_hooked));
    EXPECT_TRUE(before.same());
}

TEST(Transaction, RemovingTwiceIsAnErrorWithoutEffect) {
    const Memory function(doubling());
    Hook<int(int)> local;
    ASSERT_TRUE(succeeded(local.install(function.function(), &minus_one)));
    const Snapshot before(function.data());
    hook::Transaction transaction;
    transaction.remove(local);
    transaction.remove(local);
    EXPECT_TRUE(has_code(transaction.commit(), Code::not_hooked));
    EXPECT_TRUE(before.same());
    EXPECT_TRUE(local.installed());
    ASSERT_TRUE(succeeded(local.remove()));
}

TEST(RemoveAll, RemovesEverything) {
    const Memory first(doubling());
    const Memory second(doubling());
    Hook<int(int)> hooks[2];
    ASSERT_TRUE(succeeded(hook::remove_all()));
    ASSERT_TRUE(succeeded(hooks[0].install(first.function(), &minus_one)));
    ASSERT_TRUE(succeeded(hooks[1].install(second.function(), &minus_one)));
    ASSERT_TRUE(HookLib::InstallHook(address(&add), address(&multiply), HookLib::JMP_LONG));
    EXPECT_EQ(hook::count(), 3U);
    ASSERT_TRUE(succeeded(hook::remove_all()));
    EXPECT_EQ(hook::count(), 0U);
    EXPECT_FALSE(hooks[0].installed());
    EXPECT_EQ(first.function()(4), 8);
    EXPECT_EQ(second.function()(4), 8);
    EXPECT_EQ(add(3, 4), 7);
}

// The old interface

TEST(OldInterface, InstallsAndRemoves) {
    const Snapshot before(address(&add));
    ASSERT_TRUE(HookLib::InstallHook(address(&add), address(&multiply), HookLib::JMP_LONG));
    EXPECT_EQ(add(3, 4), 12);
    ASSERT_TRUE(HookLib::RemoveHook(address(&add)));
    EXPECT_EQ(add(3, 4), 7);
    EXPECT_FALSE(HookLib::RemoveHook(address(&add)));
    EXPECT_TRUE(before.same());
}

TEST(OldInterface, RefusesWhatCannotWork) {
    const Memory function(doubling());
    const Memory too_short(Bytes{0x31, 0xc0, 0xc3} + nops(20));
    Memory data(4096);
    const Snapshot before(function.data());
    EXPECT_FALSE(HookLib::InstallHook(nullptr, address(&minus_one), HookLib::JMP_LONG));
    EXPECT_FALSE(HookLib::InstallHook(function.data(), nullptr, HookLib::JMP_LONG));
    EXPECT_FALSE(HookLib::InstallHook(function.data(), function.data(), HookLib::JMP_LONG));
    EXPECT_FALSE(HookLib::InstallHook(function.data(), address(&minus_one), static_cast<HookLib::HookType>(1)));
    EXPECT_FALSE(HookLib::InstallHook(too_short.data(), address(&minus_one), HookLib::JMP_LONG));
    EXPECT_FALSE(HookLib::InstallHook(data.data(), address(&minus_one), HookLib::JMP_LONG));
    EXPECT_FALSE(HookLib::RemoveHook(nullptr));
    EXPECT_FALSE(HookLib::RemoveHook(function.data()));
    EXPECT_TRUE(before.same());
}

TEST(OldInterface, AcceptsInstructionsThatCannotBeMoved) {
    const Memory loop(load_argument(1) + Bytes{0x31, 0xc0, 0x01, 0xc8, 0x90, 0x90, 0x90, 0xff, 0xc9, 0x75, 0xf7, 0xc3});
    ASSERT_TRUE(HookLib::InstallHook(loop.data(), address(&minus_one), HookLib::JMP_LONG));
    EXPECT_EQ(loop.function()(4), -1);
    ASSERT_TRUE(HookLib::RemoveHook(loop.data()));
    EXPECT_EQ(loop.function()(4), 10);
}

TEST(OldInterface, RefusesASecondHook) {
    const Memory function(doubling());
    ASSERT_TRUE(HookLib::InstallHook(function.data(), address(&minus_one), HookLib::JMP_LONG));
    EXPECT_FALSE(HookLib::InstallHook(function.data(), address(&minus_one), HookLib::JMP_LONG));
    ASSERT_TRUE(HookLib::RemoveHook(function.data()));
    EXPECT_EQ(function.function()(4), 8);
    EXPECT_FALSE(HookLib::RemoveHook(function.data()));
}

TEST(OldInterface, DoesNotRemoveChangesOfOthers) {
    Memory function(doubling());
    ASSERT_TRUE(HookLib::InstallHook(function.data(), address(&minus_one), HookLib::JMP_LONG));
    function.protect(Protection::everything);
    const std::uint8_t old_byte = function.data()[2];
    function.data()[2] ^= 0x10;
    EXPECT_FALSE(HookLib::RemoveHook(function.data()));
    function.data()[2] = old_byte;
    EXPECT_TRUE(HookLib::RemoveHook(function.data()));
}

TEST(OldInterface, DoesNotTouchHooksOfObjects) {
    const Memory function(doubling());
    Hook<int(int)> local;
    ASSERT_TRUE(succeeded(local.install(function.function(), &minus_one)));
    EXPECT_FALSE(HookLib::RemoveHook(function.data()));
    EXPECT_FALSE(HookLib::InstallHook(function.data(), address(&minus_one), HookLib::JMP_LONG));
    EXPECT_TRUE(local.installed());
}

// Explanations

TEST(Describe, ShowsInstructionsAndTheReason) {
    const Memory good(Bytes{0x90, 0xb8, 1, 0, 0, 0, 0xc3} + nops(20));
    const std::string text = hook::describe(good.data());
    EXPECT_NE(text.find("\n  1   90\n  5   b8 01 00 00 00\n  1   c3\ncan be hooked: the first 6 bytes are moved\n"), std::string::npos) << text;
    const Memory bad(Bytes{0xc3} + nops(20));
    EXPECT_NE(hook::describe(bad.data()).find("  1   c3\ncannot be hooked: the function is too short"), std::string::npos);
    const Memory unknown(Bytes{0x0f, 0x04} + nops(20));
    EXPECT_NE(hook::describe(unknown.data()).find("  ?   not known\ncannot be hooked: "), std::string::npos);
    EXPECT_EQ(hook::describe(nullptr), "cannot be hooked: the address is a null pointer\n");
    const Memory data(4096);
    EXPECT_NE(hook::describe(data.data()).find("cannot be hooked: "), std::string::npos);
    EXPECT_EQ(hook::count(), 0U);
}
