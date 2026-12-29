// A library that contains its own copy of the hook library and hooks a function of the program.
#include <hook/hook.hpp>

#if defined(_WIN32)
#define EXPORT extern "C" __declspec(dllexport)
#else
#define EXPORT extern "C" __attribute__((visibility("default")))
#endif

namespace {

hook::Hook<int(int, int)> guard;
hook::CallCounter calls;

int replacement(int a, int b) {
    const hook::CallCounter::Call call(calls);
    return guard.original(a, b) + ADDEND;
}

}  // namespace

EXPORT hook::Code user_install(int (*target)(int, int)) { return guard.install(target, &replacement).code(); }
EXPORT hook::Code user_remove() { return guard.remove().code(); }
EXPORT int user_count() { return static_cast<int>(hook::count()); }

// Must be called before the library is unloaded while other threads run.
EXPORT bool user_stop() { return !hook::remove_all() && calls.wait_until_unused(std::chrono::seconds(20)); }
