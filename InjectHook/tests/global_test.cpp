// Hooks in constructors and destructors of global objects. The program is linked twice, with this
// file in front of the files of the library and behind them.
#include <hook/hook.hpp>

#include <cstdio>
#include <cstdlib>

#if defined(_MSC_VER)
#define NOINLINE __declspec(noinline)
#elif defined(__clang__)
#define NOINLINE __attribute__((noinline, weak))
#else
#define NOINLINE __attribute__((noipa))
#endif

NOINLINE int add(int a, int b) {
    volatile int sum = a;
    sum = sum + b;
    return sum;
}

namespace {

int multiply(int a, int b) { return a * b; }

void check(bool good, const char* what) {
    std::printf("%s: %s\n", what, good ? "good" : "WRONG");
    std::fflush(stdout);
    if (!good) {
        std::_Exit(1);
    }
}

// Constructed first, so its destructor runs last, when the hook below is gone.
struct Observer {
    ~Observer() {
        check(add(3, 4) == 7, "after the destructor of the hook");
        hook::Hook<int(int, int)> late;
        check(!late.install(&add, &multiply) && add(3, 4) == 12, "a hook in a destructor");
        check(!late.remove() && add(3, 4) == 7 && hook::count() == 0, "removed in a destructor");
    }
} observer;

hook::Hook<int(int, int)> guard;

struct Installer {
    Installer() {
        check(!guard.install(&add, &multiply), "a hook in a constructor");
        check(add(3, 4) == 12, "the hook works in the constructor");
    }
} installer;

}  // namespace

int main() {
    check(hook::count() == 1 && add(3, 4) == 12, "the hook works in main");
    check(guard.original(3, 4) == 7, "the original works in main");
}
