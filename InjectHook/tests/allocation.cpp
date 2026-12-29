// The functions for the memory of hook_test.cpp. In the same file the compiler would inline a part of
// them and warn about new without the delete that belongs to it.
#include <cstdlib>
#include <new>

#include "support.hpp"

#if !defined(WITH_THREAD_SANITIZER)  // which has its own functions

bool memory_is_full = false;

void* operator new(std::size_t size) {
    void* result = memory_is_full ? nullptr : std::malloc(size);
    if (result == nullptr) {
        throw std::bad_alloc();
    }
    return result;
}

void* operator new(std::size_t size, const std::nothrow_t&) noexcept { return memory_is_full ? nullptr : std::malloc(size); }
void operator delete(void* memory) noexcept { std::free(memory); }
void operator delete(void* memory, std::size_t) noexcept { std::free(memory); }

#endif
