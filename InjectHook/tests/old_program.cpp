// An older program that uses the name "hook" for itself: HookLib.h must leave it free.
#include <HookLib.h>

#include <cstdio>

#if defined(_MSC_VER)
#define NOT_INLINE __declspec(noinline)
#elif defined(__clang__)
#define NOT_INLINE __attribute__((noinline, weak))
#else
#define NOT_INLINE __attribute__((noipa))
#endif

NOT_INLINE int number() {
    std::puts("the function itself");
    return 1;
}

int hook() {
    return 2;
}

int main() {
    if (number() != 1 || !HookLib::InstallHook(reinterpret_cast<void*>(&number), reinterpret_cast<void*>(&hook), HookLib::JMP_LONG)) {
        return 1;
    }
    if (number() != 2 || !HookLib::RemoveHook(reinterpret_cast<void*>(&number))) {
        return 2;
    }
    return number() == 1 ? 0 : 3;
}
