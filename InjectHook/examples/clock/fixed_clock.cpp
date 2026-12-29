// A library that stops the clock of the program that loads it: the time is always
// 2001-09-09 01:46:40 UTC, one billion seconds after the beginning of 1970.
#include <hook/hook.hpp>

#if defined(_WIN32)
#include <windows.h>
#define EXPORT extern "C" __declspec(dllexport)
#else
#include <time.h>
#define EXPORT extern "C" __attribute__((visibility("default")))
#endif

namespace {

constexpr long long billion = 1000000000;
hook::CallCounter calls;

#if defined(_WIN32)

hook::Hook<void WINAPI(FILETIME*)> guard;

void WINAPI fixed_time(FILETIME* result) {
    hook::CallCounter::Call call(calls);
    // Windows counts in units of 100 ns since 1601.
    const unsigned long long time = (billion + 11644473600) * 10000000;
    result->dwLowDateTime = static_cast<DWORD>(time);
    result->dwHighDateTime = static_cast<DWORD>(time >> 32);
}

bool install() { return !guard.install("kernel32.dll", "GetSystemTimeAsFileTime", &fixed_time); }

#else

hook::Hook<int(clockid_t, timespec*)> guard;

int fixed_time(clockid_t clock, timespec* result) {
    hook::CallCounter::Call call(calls);
    if (clock != CLOCK_REALTIME) {
        return guard.original(clock, result);
    }
    *result = {static_cast<time_t>(billion), 0};
    return 0;
}

bool install() { return !guard.install("libc.so.6", "clock_gettime", &fixed_time); }

#endif

}  // namespace

// Must be called before the library is unloaded. Returns false if it has to stay loaded.
EXPORT bool stop_fixed_clock() {
    if (hook::remove_all()) {
        return false;
    }
    return calls.wait_until_unused(std::chrono::seconds(1));
}

#if defined(_WIN32)
BOOL WINAPI DllMain(HINSTANCE, DWORD reason, void*) {
    if (reason == DLL_PROCESS_ATTACH) {
        return install() ? TRUE : FALSE;
    }
    return TRUE;
}
#else
__attribute__((constructor)) static void load() { static_cast<void>(install()); }
#endif
