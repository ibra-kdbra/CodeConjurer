// Loads and unloads the library with the fixed clock and shows the time before, between and after.
//
//     clock LIBRARY
#include <cstdio>

#if defined(_WIN32)
#include <windows.h>
#else
#include <dlfcn.h>
#include <time.h>
#endif

namespace {

#if defined(_WIN32)

using Library = HMODULE;
Library load(const char* name) { return LoadLibraryA(name); }
bool unload(Library library) { return FreeLibrary(library) != 0; }
void* find(Library library, const char* name) { return reinterpret_cast<void*>(GetProcAddress(library, name)); }

long long now() {  // seconds since 1970
    FILETIME time = {};
    GetSystemTimeAsFileTime(&time);
    return static_cast<long long>((static_cast<unsigned long long>(time.dwHighDateTime) << 32 | time.dwLowDateTime) / 10000000) - 11644473600;
}

#else

using Library = void*;
Library load(const char* name) { return dlopen(name, RTLD_NOW); }
bool unload(Library library) { return dlclose(library) == 0; }
void* find(Library library, const char* name) { return dlsym(library, name); }

long long now() {  // seconds since 1970
    timespec time = {};
    clock_gettime(CLOCK_REALTIME, &time);
    return time.tv_sec;
}

#endif

void show(const char* when) {
    const long long seconds = now();
    std::printf("%s: %s\n", when, seconds == 1000000000 ? "2001-09-09 01:46:40 UTC" : seconds > 1000000000 ? "the current time" : "wrong");
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        std::fputs("Usage: clock LIBRARY\n", stderr);
        return 2;
    }
    show("before");
    const Library library = load(argv[1]);
    if (library == nullptr) {
        std::fprintf(stderr, "clock: %s cannot be loaded\n", argv[1]);
        return 1;
    }
    show("library loaded");
    const auto stop = reinterpret_cast<bool (*)()>(find(library, "stop_fixed_clock"));
    if (stop == nullptr || !stop()) {
        std::fputs("clock: the library is still in use\n", stderr);
        return 1;
    }
    if (!unload(library)) {
        return 1;
    }
    show("library unloaded");
}
