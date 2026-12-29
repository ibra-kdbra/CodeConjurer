// Watches the calls of a function of this program.
#include <cstdio>
#include <hook/hook.hpp>

#if defined(_MSC_VER)
#define NOINLINE __declspec(noinline)
#elif defined(__clang__)
#define NOINLINE __attribute__((noinline, weak))
#else
#define NOINLINE __attribute__((noipa))
#endif

// The compiler must not put the function into its callers or make a special copy for them: such
// calls cannot be redirected.
NOINLINE int add(int a, int b) {
    volatile int sum = a;
    sum = sum + b;
    return sum;
}

hook::Hook<int(int, int)> guard;

int logged(int a, int b) {
    const int result = guard.original(a, b);  // the function as it was
    std::printf("  add(%d, %d) = %d\n", a, b, result);
    return result;
}

int main() {
    std::printf("before: %d\n", add(3, 4));
    if (auto error = guard.install(&add, &logged)) {
        std::puts(error.message());
        return 1;
    }
    std::printf("with the hook: %d\n", add(3, 4));
    if (auto error = guard.remove()) {
        std::puts(error.message());
        return 1;
    }
    std::printf("after: %d\n", add(3, 4));
}
