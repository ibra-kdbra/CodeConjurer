#if defined(_WIN32)

#if !defined(WIN32_LEAN_AND_MEAN)
#define WIN32_LEAN_AND_MEAN
#endif
#if !defined(NOMINMAX)
#define NOMINMAX
#endif
#if !defined(_WIN32_WINNT)
#define _WIN32_WINNT 0x0601
#endif
#include <windows.h>

#include <atomic>

#include "system.hpp"

namespace hook::detail {

namespace {

constexpr std::uintptr_t page_size = 4096;
constexpr std::uintptr_t granularity = 65536;

using NextThread = LONG(NTAPI*)(HANDLE process, HANDLE thread, ACCESS_MASK access, ULONG attributes, ULONG flags, HANDLE* next);
using QueryThread = LONG(NTAPI*)(HANDLE thread, int kind, void* result, ULONG size, ULONG* used);

// Functions that are called while the other threads are stopped, and what they call.
constexpr const char* needed_names[] = {
    "CloseHandle",          "FlushInstructionCache",    "GetCurrentProcess",      "GetCurrentThreadId",
    "GetExitCodeThread",    "GetLastError",             "GetThreadContext",         "GetThreadId",            "ResumeThread",
    "SetLastError",         "SetThreadContext",         "SuspendThread",          "VirtualProtect",
    "VirtualProtectEx",     "VirtualQuery",             "VirtualQueryEx",         "NtClose",
    "NtFlushInstructionCache", "NtGetContextThread",    "NtGetNextThread",        "NtProtectVirtualMemory",
    "NtQueryInformationThread", "NtQueryVirtualMemory", "NtResumeThread",         "NtSetContextThread",
    "NtSuspendThread",      "RtlGetLastWin32Error",     "RtlNtStatusToDosError",  "RtlSetLastWin32Error",
};
constexpr const wchar_t* system_modules[] = {L"kernel32.dll", L"kernelbase.dll", L"ntdll.dll"};
constexpr std::size_t needed_count = sizeof needed_names / sizeof needed_names[0] * (sizeof system_modules / sizeof system_modules[0]);

std::atomic<std::uintptr_t> needed[needed_count];
std::atomic<NextThread> next_thread{nullptr};
std::atomic<QueryThread> query_thread{nullptr};
std::atomic<bool> prepared{false};

template <typename Function>
Function function_cast(FARPROC address) noexcept {
    return reinterpret_cast<Function>(reinterpret_cast<void*>(address));
}

bool is_readable(DWORD protection) noexcept {
    return (protection & (PAGE_GUARD | PAGE_NOACCESS)) == 0 && (protection & 0xff) != PAGE_EXECUTE;
}

bool is_executable(DWORD protection) noexcept {
    return (protection & PAGE_GUARD) == 0 &&
           (protection & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY)) != 0;
}

unsigned long protect(void* address, std::size_t size, DWORD protection, DWORD& old) noexcept {
    return VirtualProtect(address, size, protection, &old) != 0 ? 0 : GetLastError();
}

}  // namespace

void prepare_system() noexcept {
    if (prepared.load()) {
        return;
    }
    std::size_t index = 0;
    for (const wchar_t* module_name : system_modules) {
        const HMODULE module = GetModuleHandleW(module_name);
        for (const char* name : needed_names) {
            const FARPROC address = module != nullptr ? GetProcAddress(module, name) : nullptr;
            needed[index++].store(reinterpret_cast<std::uintptr_t>(reinterpret_cast<void*>(address)));
        }
    }
    if (const HMODULE ntdll = GetModuleHandleW(L"ntdll.dll")) {
        next_thread.store(function_cast<NextThread>(GetProcAddress(ntdll, "NtGetNextThread")));
        query_thread.store(function_cast<QueryThread>(GetProcAddress(ntdll, "NtQueryInformationThread")));
    }
    prepared.store(true);
}

bool query(std::uintptr_t address, Region& region) noexcept {
    region = Region();
    MEMORY_BASIC_INFORMATION memory = {};
    if (VirtualQuery(reinterpret_cast<const void*>(address), &memory, sizeof memory) == 0) {
        region.begin = address;  // memory of the system
        region.end = address + 1;
        return true;
    }
    region.begin = reinterpret_cast<std::uintptr_t>(memory.BaseAddress);
    region.end = region.begin + memory.RegionSize;
    region.used = memory.State != MEM_FREE;
    if (memory.State == MEM_COMMIT) {
        region.readable = is_readable(memory.Protect);
        region.executable = is_executable(memory.Protect);
        region.shared = memory.Type == MEM_MAPPED;
        region.protection = memory.Protect;
        region.module = memory.Type == MEM_IMAGE ? reinterpret_cast<std::uintptr_t>(memory.AllocationBase) : 0;
    }
    return true;
}

std::uint64_t module_of_variable(std::uintptr_t address) noexcept {
    Region region;
    return query(address, region) ? region.module : 0;
}

std::uint8_t* allocate_code_block(std::uint64_t low, std::uint64_t high, std::uint64_t wish) noexcept {
    const auto allocate = [](std::uintptr_t place) {
        return static_cast<std::uint8_t*>(
            VirtualAlloc(reinterpret_cast<void*>(place), code_block_size, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    };
    if (native_mode == Mode::x86) {
        return allocate(0);  // every address is within reach
    }
    // Free memory below the wish, then above it.
    const auto start = static_cast<std::uintptr_t>(wish);
    MEMORY_BASIC_INFORMATION memory = {};
    for (std::uintptr_t place = start & ~(granularity - 1); place >= granularity && place >= low;) {
        if (VirtualQuery(reinterpret_cast<void*>(place), &memory, sizeof memory) == 0) {
            break;
        }
        if (memory.State == MEM_FREE) {
            if (place + code_block_size <= high) {
                if (std::uint8_t* block = allocate(place)) {
                    return block;
                }
            }
            place -= granularity;
        } else {
            place = (reinterpret_cast<std::uintptr_t>(memory.AllocationBase) - 1) & ~(granularity - 1);
        }
    }
    for (std::uintptr_t place = (start + granularity) & ~(granularity - 1); place + code_block_size <= high;) {
        if (VirtualQuery(reinterpret_cast<void*>(place), &memory, sizeof memory) == 0) {
            break;
        }
        if (memory.State == MEM_FREE) {
            if (place >= low) {
                if (std::uint8_t* block = allocate(place)) {
                    return block;
                }
            }
            place += granularity;
        } else {
            place = (reinterpret_cast<std::uintptr_t>(memory.BaseAddress) + memory.RegionSize + granularity - 1) & ~(granularity - 1);
        }
    }
    return nullptr;
}

void free_code_block(std::uint8_t* block) noexcept { VirtualFree(block, 0, MEM_RELEASE); }

unsigned long write_block(std::uint8_t* block, std::uint8_t* place, const std::uint8_t* bytes, std::size_t count) noexcept {
    DWORD old = 0;
    if (const unsigned long error = protect(block, code_block_size, PAGE_READWRITE, old)) {
        return error;
    }
    for (std::size_t i = 0; i < count; ++i) {
        static_cast<volatile std::uint8_t*>(place)[i] = bytes[i];
    }
    const unsigned long error = protect(block, code_block_size, PAGE_EXECUTE_READ, old);
    FlushInstructionCache(GetCurrentProcess(), place, count);
    return error;
}

unsigned long write_code(std::uintptr_t address, const std::uint8_t* bytes, std::size_t count) noexcept {
    // The bytes can lie on two pages with different protection.
    auto* first = reinterpret_cast<void*>(address & ~(page_size - 1));
    auto* second = reinterpret_cast<void*>((address + count - 1) & ~(page_size - 1));
    DWORD first_protection = 0;
    DWORD second_protection = 0;
    DWORD ignored = 0;
    if (const unsigned long error = protect(first, page_size, PAGE_EXECUTE_READWRITE, first_protection)) {
        return error;
    }
    if (second != first) {
        if (const unsigned long error = protect(second, page_size, PAGE_EXECUTE_READWRITE, second_protection)) {
            protect(first, page_size, first_protection, ignored);
            return error;
        }
    }
    const std::uintptr_t word = address & ~std::uintptr_t{7};
    if (address + count <= word + 8) {
        // One write: a processor sees all bytes or none.
        auto* place = reinterpret_cast<volatile LONG64*>(word);
        LONG64 old = InterlockedCompareExchange64(place, 0, 0);
        std::uint64_t value = static_cast<std::uint64_t>(old);
        for (std::size_t i = 0; i < count; ++i) {
            const auto shift = static_cast<unsigned>(8 * (address - word + i));
            value = (value & ~(std::uint64_t{0xff} << shift)) | std::uint64_t{bytes[i]} << shift;
        }
        InterlockedCompareExchange64(place, static_cast<LONG64>(value), old);
    } else {
        for (std::size_t i = 0; i < count; ++i) {
            reinterpret_cast<volatile std::uint8_t*>(address)[i] = bytes[i];
        }
    }
    FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void*>(address), count);
    protect(first, page_size, first_protection, ignored);
    if (second != first) {
        protect(second, page_size, second_protection, ignored);
    }
    return 0;
}

// Threads
//
// Every other thread is suspended with the function of the system for debuggers.

struct ThreadEntry {
    HANDLE thread;
    DWORD id;
    std::uintptr_t position;  // 0: the thread has ended or not begun
    bool suspended;
};

struct ThreadTable {
    std::size_t capacity;
    ThreadEntry threads[1];
};

namespace {

constexpr DWORD thread_access = THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_SET_CONTEXT | THREAD_QUERY_INFORMATION;

#if defined(_WIN64)
constexpr auto instruction_pointer = &CONTEXT::Rip;
#else
constexpr auto instruction_pointer = &CONTEXT::Eip;
#endif

// While a thread creates another one, the new one can be in the list although it does not run yet. In
// Wine it begins only when its creator goes on, and waiting for its context would last for ever.
bool has_begun(HANDLE thread) noexcept {
    struct {
        LONG exit_code;
        void* block;  // of the thread; it exists as soon as the thread runs
        HANDLE process_id;
        HANDLE thread_id;
        ULONG_PTR processors;
        LONG priority;
        LONG base_priority;
    } information = {};
    const QueryThread query = query_thread.load();
    return query == nullptr || query(thread, 0, &information, sizeof information, nullptr) != 0 || information.block != nullptr;
}

enum class Listing { complete, failed, too_many };

// Suspends all threads that are not in the table yet.
Listing suspend_new_threads(ThreadTable& table, std::size_t& count, std::size_t& found) noexcept {
    const DWORD self = GetCurrentThreadId();
    const NextThread next = next_thread.load();
    HANDLE previous = nullptr;
    bool keep_previous = true;  // handles in the table stay open
    Listing result = Listing::complete;
    HANDLE thread = nullptr;
    while (result == Listing::complete && next(GetCurrentProcess(), previous, thread_access, 0, 0, &thread) == 0) {
        if (!keep_previous) {
            CloseHandle(previous);
        }
        previous = thread;
        keep_previous = false;
        const DWORD id = GetThreadId(thread);
        bool known = id == self;
        for (std::size_t i = 0; i < count && !known; ++i) {
            known = table.threads[i].id == id;
        }
        if (known) {
            continue;
        }
        if (count == table.capacity) {
            result = Listing::too_many;
            break;
        }
        ++found;
        keep_previous = true;
        ThreadEntry& entry = table.threads[count++];
        entry.thread = thread;
        entry.id = id;
        entry.position = 0;
        entry.suspended = SuspendThread(thread) != static_cast<DWORD>(-1);
        if (!entry.suspended) {
            continue;  // it has ended
        }
        if (!has_begun(thread)) {
            continue;  // it will not execute anything before it is resumed
        }
        // The thread is really suspended when its context can be read.
        CONTEXT context = {};
        context.ContextFlags = CONTEXT_CONTROL;
        if (GetThreadContext(thread, &context) == 0) {
            DWORD state = 0;
            if (GetExitCodeThread(thread, &state) != 0 && state == STILL_ACTIVE) {
                result = Listing::failed;
            }
            ResumeThread(thread);
            entry.suspended = false;
            continue;
        }
        entry.position = static_cast<std::uintptr_t>(context.*instruction_pointer);
    }
    if (!keep_previous) {
        CloseHandle(previous);
    }
    return result;
}

}  // namespace

bool OtherThreads::stop() noexcept {
    if (next_thread.load() == nullptr) {
        return false;
    }
    for (std::size_t capacity = 64; capacity < 1000000; capacity *= 4) {
        table_ = static_cast<ThreadTable*>(
            VirtualAlloc(nullptr, sizeof(ThreadTable) + capacity * sizeof(ThreadEntry), MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
        if (table_ == nullptr) {
            return false;
        }
        table_->capacity = capacity;
        Listing listing = Listing::complete;
        // Threads that still run can create new ones, so the list is read until nothing is new.
        for (std::size_t found = 1; found != 0 && listing == Listing::complete;) {
            found = 0;
            listing = suspend_new_threads(*table_, count_, found);
        }
        if (listing == Listing::complete) {
            return true;
        }
        resume();
        if (listing == Listing::failed) {
            return false;
        }
    }
    return false;
}

void OtherThreads::resume() noexcept {
    if (table_ == nullptr) {
        return;
    }
    for (std::size_t i = 0; i < count_; ++i) {
        if (table_->threads[i].suspended) {
            ResumeThread(table_->threads[i].thread);
        }
    }
    for (std::size_t i = 0; i < count_; ++i) {
        CloseHandle(table_->threads[i].thread);
    }
    VirtualFree(table_, 0, MEM_RELEASE);
    table_ = nullptr;
    count_ = 0;
}

OtherThreads::~OtherThreads() { resume(); }

std::uintptr_t OtherThreads::position(std::size_t thread) const noexcept { return table_->threads[thread].position; }

bool OtherThreads::set_position(std::size_t thread, std::uintptr_t position) noexcept {
    CONTEXT context = {};
    context.ContextFlags = CONTEXT_CONTROL;
    if (GetThreadContext(table_->threads[thread].thread, &context) == 0) {
        return false;
    }
    context.*instruction_pointer = position;
    if (SetThreadContext(table_->threads[thread].thread, &context) == 0) {
        return false;
    }
    table_->threads[thread].position = position;
    return true;
}

// All copies of the library in this process use a mutex with the same name.
ProcessLock::ProcessLock() noexcept : handle_(0) {
    char name[] = "Local\\hook-library-00000000";
    DWORD process = GetCurrentProcessId();
    for (char* digit = name + sizeof name - 2; process != 0; --digit, process /= 16) {
        *digit = "0123456789abcdef"[process % 16];
    }
    if (const HANDLE mutex = CreateMutexA(nullptr, FALSE, name)) {
        WaitForSingleObject(mutex, INFINITE);
        handle_ = reinterpret_cast<std::intptr_t>(mutex);
    }
}

ProcessLock::~ProcessLock() {
    if (handle_ != 0) {
        const HANDLE mutex = reinterpret_cast<HANDLE>(handle_);
        ReleaseMutex(mutex);
        CloseHandle(mutex);
    }
}

namespace {
SRWLOCK library_lock = SRWLOCK_INIT;
}

void lock() noexcept { AcquireSRWLockExclusive(&library_lock); }
void unlock() noexcept { ReleaseSRWLockExclusive(&library_lock); }

Code find_symbol(const char* module, const char* name, void*& address) noexcept {
    const HMODULE handle = GetModuleHandleA(module);
    if (handle == nullptr) {
        return Code::name_not_found;
    }
    address = reinterpret_cast<void*>(GetProcAddress(handle, name));
    return address == nullptr ? Code::name_not_found : Code::none;
}

bool needed_while_stopped(std::uintptr_t address) noexcept {
    for (const auto& function : needed) {
        if (address != 0 && function.load() == address) {
            return true;
        }
    }
    return false;
}

void sleep_shortly() noexcept { Sleep(1); }

}  // namespace hook::detail

#endif
