// Redirects the calls of a function to another function while the program is running.
//
//     hook::Hook<int(int, int)> guard;
//     int logged(int a, int b) { return guard.original(a, b); }
//     ...
//     if (auto error = guard.install(&add, &logged)) { std::puts(error.message()); }
//
// The library changes only the process in which it runs. x86-64 on Linux and Windows, x86 on Windows.
#pragma once

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <type_traits>
#include <utility>

// Every shared library that contains the static library has its own list of hooks. The loader of
// Linux must not replace functions of one copy by the ones of another copy.
#if defined(_WIN32)
#define HOOK_VISIBILITY
#elif defined(HOOK_SHARED)
#define HOOK_VISIBILITY __attribute__((visibility("default")))
#else
#define HOOK_VISIBILITY __attribute__((visibility("hidden")))
#endif

// The moved instructions have no description of their type, which the undefined behaviour sanitizer
// of Clang would look for.
#if defined(__clang__)
#define HOOK_UNCHECKED __attribute__((no_sanitize("function")))
#else
#define HOOK_UNCHECKED
#endif

namespace hook HOOK_VISIBILITY {

enum class Code {
    none,                  // no error
    null_address,          // target or replacement is a null pointer
    same_address,          // target and replacement are the same function
    already_hooked,        // this copy of the library has a hook there already
    not_hooked,            // there is no hook
    not_accessible,        // no memory that can be read and executed
    protection,            // the system does not permit the change, see system_code()
    too_short,             // the function ends before the jump would end
    cannot_move,           // the first instructions have no way to work at another place
    no_near_memory,        // no free memory within the reach of a jump
    out_of_memory,
    name_not_found,        // no such module, or no such function in it
    changed_by_others,     // the bytes in the function are not the ones that were written
    module_gone,           // the module with the function has been unloaded
    threads_not_stopped,   // another thread could not be stopped at a safe place
    needed_by_library,     // the library calls this function itself while the threads are stopped
    not_supported,         // the system lacks something, for example the files in /proc
};

// The result of every function that can fail. It is true if there is an error:
//     if (auto error = guard.remove()) { ... }
class [[nodiscard]] Error {
public:
    Error() noexcept = default;
    Error(Code code, const void* address, const char* detail = nullptr, unsigned long system_code = 0,
          const std::uint8_t* bytes = nullptr, std::size_t count = 0) noexcept;

    explicit operator bool() const noexcept { return code_ != Code::none; }
    Code code() const noexcept { return code_; }
    const char* message() const noexcept { return text_; }
    const void* address() const noexcept { return address_; }
    unsigned long system_code() const noexcept { return system_code_; }  // errno or GetLastError()

private:
    Code code_ = Code::none;
    unsigned long system_code_ = 0;
    const void* address_ = nullptr;
    char text_[232] = "no error";
};

struct Options {
    // A function that is nothing but a jump, as in import tables, is replaced by its destination.
    bool follow_jumps = true;
    // Without a way to call the original, functions can be hooked whose instructions cannot be moved.
    bool original = true;
};

namespace detail {
struct Record;
}

// A hook between addresses without a type. Hook<...> checks the types and is the better choice.
//
// The object may be used by several threads at the same time, except for moving and destroying it.
class UntypedHook {
public:
    UntypedHook() noexcept = default;
    UntypedHook(UntypedHook&& other) noexcept : record_(other.record_.exchange(nullptr)) {}
    UntypedHook& operator=(UntypedHook&& other) noexcept;
    ~UntypedHook();  // removes the hook; if that fails, the hook stays as after release()

    Error install(void* target, void* replacement, const Options& options = {}) noexcept;
    // The module is the name of a loaded library. A null pointer means the main program, on Linux
    // together with the libraries that it was started with.
    Error install(const char* module, const char* name, void* replacement, const Options& options = {}) noexcept;
    Error remove() noexcept;

    // Switch the hook off and on. The way to the original stays open.
    Error disable() noexcept;
    Error enable() noexcept;

    // Leaves the hook in place when this object is destroyed.
    void release() noexcept;

    bool installed() const noexcept;  // also if it is switched off
    bool enabled() const noexcept;

    // The address to call for the original function: copied instructions while there is a hook, or
    // the function itself after remove(). Null before the first successful install() and without a
    // way to the original.
    void* original() const noexcept;

private:
    friend class Transaction;
    std::atomic<detail::Record*> record_{nullptr};
};

// A hook with the type of the function, as in Hook<int(const char*)>. On 32-bit Windows the type
// includes the calling convention: Hook<int __stdcall(int)>.
template <typename Function>
class Hook {
    static_assert(std::is_function<Function>::value, "Hook needs the type of a function, for example Hook<int(int)>");

public:
    Error install(Function* target, Function* replacement, const Options& options = {}) noexcept {
        return hook_.install(address(target), address(replacement), options);
    }
    // For functions that are known by an address only. The caller vouches for the type.
    Error install_address(void* target, Function* replacement, const Options& options = {}) noexcept {
        return hook_.install(target, address(replacement), options);
    }
    Error install(const char* module, const char* name, Function* replacement, const Options& options = {}) noexcept {
        return hook_.install(module, name, address(replacement), options);
    }
    Error remove() noexcept { return hook_.remove(); }
    Error disable() noexcept { return hook_.disable(); }
    Error enable() noexcept { return hook_.enable(); }
    void release() noexcept { hook_.release(); }
    bool installed() const noexcept { return hook_.installed(); }
    bool enabled() const noexcept { return hook_.enabled(); }

    // Calls the function as it was without the hook. Needs a successful install() before.
    template <typename... Arguments>
    HOOK_UNCHECKED auto original(Arguments&&... arguments) const
        -> decltype(std::declval<Function*>()(std::forward<Arguments>(arguments)...)) {
        return original_function()(std::forward<Arguments>(arguments)...);
    }
    Function* original_function() const noexcept { return reinterpret_cast<Function*>(hook_.original()); }

private:
    friend class Transaction;
    static void* address(Function* function) noexcept { return reinterpret_cast<void*>(function); }
    UntypedHook hook_;
};

// Installs and removes several hooks: all of them or none.
class Transaction {
public:
    Transaction() noexcept;
    Transaction(const Transaction&) = delete;
    Transaction& operator=(const Transaction&) = delete;
    ~Transaction();

    template <typename Function>
    void install(Hook<Function>& hook, typename std::common_type<Function*>::type target,
                 typename std::common_type<Function*>::type replacement, const Options& options = {}) noexcept {
        install(hook.hook_, Hook<Function>::address(target), Hook<Function>::address(replacement), options);
    }
    template <typename Function>
    void remove(Hook<Function>& hook) noexcept {
        remove(hook.hook_);
    }
    void install(UntypedHook& hook, void* target, void* replacement, const Options& options = {}) noexcept;
    void remove(UntypedHook& hook) noexcept;

    // Does everything that was added since the last commit(). The hooks must still exist.
    Error commit() noexcept;

private:
    struct Plan;
    bool prepare() noexcept;
    std::unique_ptr<Plan> plan_;
    bool out_of_memory_ = false;
};

// Removes all hooks of this copy of the library, also released ones, for the moment before the
// module with the replacements is unloaded. Hooks that cannot be removed stay; the first error is returned.
Error remove_all() noexcept;

// The number of hooks of this copy of the library that are installed.
std::size_t count() noexcept;

// Counts the threads that are inside a replacement, to wait for them before its module is
// unloaded:
//
//     hook::CallCounter calls;
//     int replacement() { hook::CallCounter::Call call(calls); ... }
//     ...
//     guard.remove();
//     calls.wait_until_unused(std::chrono::seconds(1));
class CallCounter {
public:
    class Call {
    public:
        explicit Call(CallCounter& counter) noexcept : counter_(counter) { counter_.active_.fetch_add(1); }
        ~Call() { counter_.active_.fetch_sub(1); }
        Call(const Call&) = delete;
        Call& operator=(const Call&) = delete;

    private:
        CallCounter& counter_;
    };

    long active() const noexcept { return active_.load(); }

    // Waits until no call is active and no other thread is executing code of the module that this
    // global object belongs to. Returns false if that takes longer than the limit.
    // The hooks must have been removed before.
    bool wait_until_unused(std::chrono::milliseconds limit) const noexcept;

private:
    std::atomic<long> active_{0};
};

// Explains whether and how a function can be hooked: its first bytes, the length of each
// instruction, and the reason for a refusal.
std::string describe(const void* function) noexcept;

// The address of a member function that is not virtual, for install_address(). The replacement is a
// function with the object as first parameter.
template <typename Member>
void* member_address(Member member) noexcept {
    static_assert(std::is_member_function_pointer<Member>::value, "member_address needs &Class::function");
    std::uintptr_t address = 0;
    std::memcpy(&address, &member, sizeof address);
#if !defined(_MSC_VER)
    if ((address & 1) != 0) {
        return nullptr;  // the number of a virtual function
    }
#endif
    return reinterpret_cast<void*>(address);
}

// The address of the function that a call of this member function for this object reaches.
// Works also for virtual functions, but not with Visual C++.
template <typename Class, typename Member>
void* member_address(const Class& object, Member member) noexcept {
#if defined(_MSC_VER)
    static_cast<void>(object);
    return member_address(member);
#else
    std::uintptr_t parts[2] = {0, 0};
    static_assert(sizeof member == sizeof parts, "member_address needs &Class::function");
    std::memcpy(parts, &member, sizeof parts);
    if ((parts[0] & 1) == 0) {
        return reinterpret_cast<void*>(parts[0]);
    }
    const char* table = nullptr;
    std::memcpy(&table, reinterpret_cast<const char*>(std::addressof(object)) + parts[1], sizeof table);
    std::memcpy(&parts[0], table + parts[0] - 1, sizeof parts[0]);
    return reinterpret_cast<void*>(parts[0]);
#endif
}

}  // namespace hook
