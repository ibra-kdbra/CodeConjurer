// Everything that the library needs from the operating system.
#pragma once

#include <cstddef>
#include <cstdint>

#include "decoder.hpp"
#include "hook/hook.hpp"

namespace hook::detail {

#if defined(__x86_64__) || defined(_M_X64)
constexpr Mode native_mode = Mode::x64;
#elif defined(_WIN32) && (defined(__i386__) || defined(_M_IX86))
constexpr Mode native_mode = Mode::x86;
#else
#error "hook: only x86-64 on Linux and Windows, and x86 on Windows are supported"
#endif

#if !defined(_WIN32) && !defined(__linux__)
#error "hook: only Linux and Windows are supported"
#endif

// Memory with the same properties everywhere, or a gap between used memory.
struct Region {
    std::uintptr_t begin = 0;
    std::uintptr_t end = 0;  // behind the last byte
    bool used = false;
    bool readable = false;
    bool executable = false;
    bool shared = false;              // a change would reach other processes or a file
    unsigned long protection = 0;     // as the system names it
    std::uint64_t module = 0;         // the same number for all parts of a loaded module, 0: none
};

// Looks up functions of the system. Must be called before lock(): it can wait for the lock of the
// loader, and a thread that has this lock can be waiting for ours.
void prepare_system() noexcept;

// The region that contains this address. Returns false if the system does not tell.
bool query(std::uintptr_t address, Region& region) noexcept;

// The module that a global variable belongs to, 0: none.
std::uint64_t module_of_variable(std::uintptr_t address) noexcept;

// Every block of code memory has this size. It begins as writable memory.
constexpr std::size_t code_block_size = 4096;
std::uint8_t* allocate_code_block(std::uint64_t low, std::uint64_t high, std::uint64_t wish) noexcept;
void free_code_block(std::uint8_t* block) noexcept;

// The functions below, and query(), are used while all other threads are stopped. They call nothing
// that could be hooked or could wait for a lock.

// Writes to a place in a block of code memory, which can be executed but not written afterwards.
// Returns 0 or the error of the system.
unsigned long write_block(std::uint8_t* block, std::uint8_t* place, const std::uint8_t* bytes, std::size_t count) noexcept;

// Replaces the bytes at the beginning of a function. The protection of each page is the same
// afterwards. Returns 0 or the error of the system; then the bytes are the old ones.
unsigned long write_code(std::uintptr_t address, const std::uint8_t* bytes, std::size_t count) noexcept;

struct ThreadTable;

// Stops all other threads of the process. Between stop() and resume() only the functions above may
// be used.
class OtherThreads {
public:
    OtherThreads() noexcept = default;
    OtherThreads(const OtherThreads&) = delete;
    OtherThreads& operator=(const OtherThreads&) = delete;
    ~OtherThreads();

    // Returns false if a thread cannot be stopped or if there is no memory; then none is stopped.
    bool stop() noexcept;
    void resume() noexcept;

    std::size_t count() const noexcept { return count_; }
    // The address of the next instruction of a thread, 0 if the thread has ended.
    std::uintptr_t position(std::size_t thread) const noexcept;
    // Lets a thread continue somewhere else. Returns false if that is not possible.
    bool set_position(std::size_t thread, std::uintptr_t position) noexcept;

private:
    ThreadTable* table_ = nullptr;
    std::size_t count_ = 0;
};

// Several modules can contain a copy of the library. Only one of them changes code at a time.
class ProcessLock {
public:
    ProcessLock() noexcept;
    ProcessLock(const ProcessLock&) = delete;
    ProcessLock& operator=(const ProcessLock&) = delete;
    ~ProcessLock();

private:
    std::intptr_t handle_;
};

// The lock of this copy of the library. It works before the constructors of global objects and
// after their destructors.
void lock() noexcept;
void unlock() noexcept;

// Looks up a function in a loaded module.
Code find_symbol(const char* module, const char* name, void*& address) noexcept;

// Is this one of the functions that are called while all other threads are stopped?
bool needed_while_stopped(std::uintptr_t address) noexcept;

void sleep_shortly() noexcept;

}  // namespace hook::detail
