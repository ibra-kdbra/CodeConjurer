#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>

namespace jsteps {

// Runs `work` to its end on a stack of up to `wanted` bytes and passes on any
// exception. The memory is only reserved; pages cost something once they are
// used. If the system refuses the size, smaller ones are tried and at last the
// stack of the caller. Scripts may nest thousands of calls inside deep
// expressions, which is more than the usual 8 MB can hold.
void onLargeStack(const std::function<void()>& work, std::size_t wanted = 0);

// Tells whether the native stack of the current thread comes near its end.
class StackGuard {
public:
    StackGuard();

    bool nearlyFull() const { return reinterpret_cast<std::uintptr_t>(__builtin_frame_address(0)) < limit_; }

private:
    std::uintptr_t limit_;
};

}  // namespace jsteps
