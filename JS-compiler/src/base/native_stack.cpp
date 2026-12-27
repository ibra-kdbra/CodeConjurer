#include "base/native_stack.h"

#include <exception>

#if defined(__unix__) || defined(__APPLE__)
#include <pthread.h>
#define JSTEPS_HAS_PTHREAD 1
#endif

#if defined(__SANITIZE_ADDRESS__)
#define JSTEPS_ADDRESS_SANITIZER 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define JSTEPS_ADDRESS_SANITIZER 1
#endif
#endif

namespace jsteps {

namespace {

#ifdef JSTEPS_ADDRESS_SANITIZER
// When an exception ends many calls at once, the sanitizer only cleans up its
// notes about the stack up to this size. Beyond that it reports false errors.
constexpr std::size_t kUsualStack = std::size_t{64} << 20;
#else
constexpr std::size_t kUsualStack = sizeof(void*) >= 8 ? std::size_t{1024} << 20 : std::size_t{256} << 20;
#endif

// Lowest usable address of a stack made by onLargeStack.
thread_local std::uintptr_t knownLowEnd = 0;

struct Job {
    const std::function<void()>* work;
    std::size_t size;
    std::exception_ptr failure;
};

#ifdef JSTEPS_HAS_PTHREAD
extern "C" void* runJob(void* argument) {
    Job& job = *static_cast<Job*>(argument);
    knownLowEnd = reinterpret_cast<std::uintptr_t>(__builtin_frame_address(0)) - job.size;
    try {
        (*job.work)();
    } catch (...) {
        job.failure = std::current_exception();
    }
    return nullptr;
}
#endif

// Lowest address of the stack this thread was started with.
std::uintptr_t lowEnd() {
    if (knownLowEnd != 0) {
        return knownLowEnd;
    }
#if defined(__linux__)
    pthread_attr_t attributes;
    if (pthread_getattr_np(pthread_self(), &attributes) == 0) {
        void* address = nullptr;
        std::size_t size = 0;
        const bool known = pthread_attr_getstack(&attributes, &address, &size) == 0;
        pthread_attr_destroy(&attributes);
        if (known) {
            return reinterpret_cast<std::uintptr_t>(address);
        }
    }
#endif
    // Nothing is known here: assume that half a megabyte is left.
    return reinterpret_cast<std::uintptr_t>(__builtin_frame_address(0)) - 512 * 1024;
}

}  // namespace

void onLargeStack(const std::function<void()>& work, std::size_t wanted) {
#ifdef JSTEPS_HAS_PTHREAD
    if (wanted == 0) {
        wanted = kUsualStack;
    }
    for (std::size_t size = wanted; size >= (std::size_t{16} << 20); size /= 2) {
        pthread_attr_t attributes;
        if (pthread_attr_init(&attributes) != 0) {
            break;
        }
        Job job{&work, size, nullptr};
        pthread_t thread;
        const bool started = pthread_attr_setstacksize(&attributes, size) == 0 &&
                             pthread_create(&thread, &attributes, runJob, &job) == 0;
        pthread_attr_destroy(&attributes);
        if (started) {
            pthread_join(thread, nullptr);
            if (job.failure) {
                std::rethrow_exception(job.failure);
            }
            return;
        }
    }
#else
    (void)wanted;
#endif
    work();
}

StackGuard::StackGuard() {
    const std::uintptr_t here = reinterpret_cast<std::uintptr_t>(__builtin_frame_address(0));
    const std::uintptr_t low = lowEnd();
    const std::uintptr_t total = here > low ? here - low : 0;
    // The reserve covers library functions, the unwinder and signal handlers.
    const std::uintptr_t reserve = total / 4 < 1024 * 1024 ? total / 4 : 1024 * 1024;
    limit_ = low + reserve;
}

}  // namespace jsteps
