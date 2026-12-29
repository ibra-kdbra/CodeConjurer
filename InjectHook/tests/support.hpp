// Helpers of the tests: generated functions, memory with a chosen protection, and snapshots.
#pragma once

#include <gtest/gtest.h>

#include <cstdint>
#include <cstring>
#include <hook/hook.hpp>
#include <initializer_list>
#include <string>
#include <vector>

#if defined(_WIN32)
#include <windows.h>
#undef min
#undef max
#else
#include <sys/mman.h>

#include <cstdio>
#include <fstream>
#include <sstream>
#endif

// The compiler must neither put such a function into its callers nor make copies of it for them.
#if defined(_MSC_VER)
#define NOINLINE __declspec(noinline)
#elif defined(__clang__)
#define NOINLINE __attribute__((noinline, weak))
#else
#define NOINLINE __attribute__((noipa))
#endif

#if defined(__SANITIZE_THREAD__)
#define WITH_THREAD_SANITIZER 1
#elif defined(__SANITIZE_ADDRESS__)
#define WITH_SANITIZER 1
#elif defined(__has_feature)
#if __has_feature(thread_sanitizer)
#define WITH_THREAD_SANITIZER 1
#elif __has_feature(address_sanitizer)
#define WITH_SANITIZER 1
#endif
#endif
#if defined(WITH_THREAD_SANITIZER)
#define WITH_SANITIZER 1
#endif

using Bytes = std::vector<std::uint8_t>;

inline Bytes operator+(Bytes a, const Bytes& b) {
    a.insert(a.end(), b.begin(), b.end());
    return a;
}

inline Bytes little_endian(std::uint64_t value, int size) {
    Bytes result;
    for (int i = 0; i < size; ++i) {
        result.push_back(static_cast<std::uint8_t>(value >> (8 * i)));
    }
    return result;
}

inline Bytes nops(std::size_t count) { return Bytes(count, 0x90); }

// How a function int(int) gets its argument.
enum class Convention { sysv64, win64, cdecl32 };
#if defined(_WIN64)
constexpr Convention native_convention = Convention::win64;
#elif defined(_WIN32)
constexpr Convention native_convention = Convention::cdecl32;
#else
constexpr Convention native_convention = Convention::sysv64;
#endif

// mov REGISTER, argument. The register is 0 (eax), 1 (ecx) or 2 (edx).
inline Bytes load_argument(int reg, Convention convention = native_convention) {
    const auto low = static_cast<std::uint8_t>(reg);
    switch (convention) {
    case Convention::sysv64:
        return {0x89, static_cast<std::uint8_t>(0xf8 | low)};  // edi
    case Convention::win64:
        return {0x89, static_cast<std::uint8_t>(0xc8 | low)};  // ecx
    default:
        return {0x8b, static_cast<std::uint8_t>(0x44 | low << 3), 0x24, 0x04};  // [esp + 4]
    }
}

enum class Protection { none, read, read_write, read_execute, everything };

// Pages of memory outside of all modules.
class Memory {
public:
    explicit Memory(std::size_t size, std::uintptr_t wish = 0) : size_((size + 4095) / 4096 * 4096) {
#if defined(_WIN32)
        void* result = VirtualAlloc(reinterpret_cast<void*>(wish), size_, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
        data_ = static_cast<std::uint8_t*>(result);
#else
        void* result = mmap(reinterpret_cast<void*>(wish), size_, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        data_ = result == MAP_FAILED ? nullptr : static_cast<std::uint8_t*>(result);
#endif
    }
    // The bytes of a function, ready to be called.
    explicit Memory(const Bytes& code, std::size_t offset = 0) : Memory(code.size() + offset) {
        write(offset, code);
        protect(Protection::read_execute);
    }
    Memory(const Memory&) = delete;
    Memory& operator=(const Memory&) = delete;
    ~Memory() { free(); }

    void free() {
        if (data_ != nullptr) {
#if defined(_WIN32)
            VirtualFree(data_, 0, MEM_RELEASE);
#else
            munmap(data_, size_);
#endif
            data_ = nullptr;
        }
    }

    std::uint8_t* data() const { return data_; }
    std::uintptr_t address() const { return reinterpret_cast<std::uintptr_t>(data_); }
    std::size_t size() const { return size_; }

    void write(std::size_t offset, const Bytes& bytes) { std::memcpy(data_ + offset, bytes.data(), bytes.size()); }

    void protect(Protection protection) { protect(protection, 0, size_); }
    void protect(Protection protection, std::size_t offset, std::size_t size) {
#if defined(_WIN32)
        static constexpr DWORD values[] = {PAGE_NOACCESS, PAGE_READONLY, PAGE_READWRITE, PAGE_EXECUTE_READ, PAGE_EXECUTE_READWRITE};
        DWORD old = 0;
        VirtualProtect(data_ + offset, size, values[static_cast<int>(protection)], &old);
        FlushInstructionCache(GetCurrentProcess(), data_ + offset, size);
#else
        static constexpr int values[] = {PROT_NONE, PROT_READ, PROT_READ | PROT_WRITE, PROT_READ | PROT_EXEC, PROT_READ | PROT_WRITE | PROT_EXEC};
        mprotect(data_ + offset, size, values[static_cast<int>(protection)]);
#endif
    }

    template <typename Function = int(int)>
    Function* function(std::size_t offset = 0) const {
        return reinterpret_cast<Function*>(data_ + offset);
    }

private:
    std::uint8_t* data_ = nullptr;
    std::size_t size_;
};

// The protection of a page, as the system describes it.
inline std::string protection_of(const void* address) {
#if defined(_WIN32)
    MEMORY_BASIC_INFORMATION memory = {};
    VirtualQuery(address, &memory, sizeof memory);
    return std::to_string(memory.State) + "/" + std::to_string(memory.Protect);
#else
    std::ifstream maps("/proc/self/maps");
    const auto wanted = reinterpret_cast<std::uintptr_t>(address);
    for (std::string line; std::getline(maps, line);) {
        std::istringstream in(line);
        std::uintptr_t begin = 0;
        std::uintptr_t end = 0;
        char dash = 0;
        std::string protection;
        in >> std::hex >> begin >> dash >> end >> protection;
        if (wanted >= begin && wanted < end) {
            return protection;
        }
    }
    return "not mapped";
#endif
}

// Everything that must be the same after an error.
class Snapshot {
public:
    explicit Snapshot(const void* target, std::size_t size = 16)
        : target_(static_cast<const std::uint8_t*>(target)), bytes_(target_, target_ + size), protection_(protection_of(target)), count_(hook::count()) {}

    ::testing::AssertionResult same() const {
        if (Bytes(target_, target_ + bytes_.size()) != bytes_) {
            return ::testing::AssertionFailure() << "the bytes of the function are different";
        }
        if (protection_of(target_) != protection_) {
            return ::testing::AssertionFailure() << "the protection was " << protection_ << " and is " << protection_of(target_);
        }
        if (hook::count() != count_) {
            return ::testing::AssertionFailure() << "there were " << count_ << " hooks and now there are " << hook::count();
        }
        return ::testing::AssertionSuccess();
    }

private:
    const std::uint8_t* target_;
    Bytes bytes_;
    std::string protection_;
    std::size_t count_;
};

inline ::testing::AssertionResult succeeded(const hook::Error& error) {
    if (error) {
        return ::testing::AssertionFailure() << error.message();
    }
    return ::testing::AssertionSuccess();
}

inline ::testing::AssertionResult has_code(const hook::Error& error, hook::Code code) {
    if (error.code() == code) {
        return ::testing::AssertionSuccess();
    }
    return ::testing::AssertionFailure() << "code " << static_cast<int>(error.code()) << " (" << error.message() << ") instead of " << static_cast<int>(code);
}
