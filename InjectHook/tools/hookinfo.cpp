// Shows whether functions can be hooked, and why not. Works on this process: libraries that are
// named are loaded into it.
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <hook/hook.hpp>
#include <string>

#if defined(_WIN32)
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace {

const void* find(const std::string& module, const std::string& name) {
    const char* file = module.empty() ? nullptr : module.c_str();
#if defined(_WIN32)
    const HMODULE library = file == nullptr ? GetModuleHandleA(nullptr) : LoadLibraryA(file);
    if (library == nullptr) {
        std::fprintf(stderr, "hookinfo: %s cannot be loaded, system error %lu\n", file, GetLastError());
        return nullptr;
    }
    const void* address = reinterpret_cast<const void*>(GetProcAddress(library, name.c_str()));
#else
    void* library = dlopen(file, RTLD_NOW);
    if (library == nullptr) {
        std::fprintf(stderr, "hookinfo: %s\n", dlerror());
        return nullptr;
    }
    const void* address = dlsym(library, name.c_str());
#endif
    if (address == nullptr) {
        std::fprintf(stderr, "hookinfo: there is no function %s in %s\n", name.c_str(), file == nullptr ? "this program" : file);
    }
    return address;
}

const void* parse_address(const char* text) {
    char* end = nullptr;
    errno = 0;
    const unsigned long long value = std::strtoull(text, &end, 0);
    const bool begins_with_digit = text[0] >= '0' && text[0] <= '9';
    if (!begins_with_digit || *end != '\0' || errno != 0 || value > UINTPTR_MAX) {
        std::fprintf(stderr, "hookinfo: %s is neither an address nor MODULE!NAME\n", text);
        return nullptr;
    }
    if (value == 0) {
        std::fprintf(stderr, "hookinfo: there is no function at address 0\n");
        return nullptr;
    }
    return reinterpret_cast<const void*>(static_cast<std::uintptr_t>(value));
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2 || std::strcmp(argv[1], "--help") == 0) {
        std::FILE* out = argc < 2 ? stderr : stdout;
        std::fputs(
            "Usage: hookinfo ADDRESS|MODULE!NAME...\n"
            "Shows the first instructions of functions and whether they can be hooked.\n"
            "MODULE is a library, which is loaded into this program. Without MODULE the\n"
            "function is looked up in the program itself.\n"
            "The exit status is 0 if all functions can be hooked, 1 if not, 2 after wrong arguments.\n",
            out);
        return argc < 2 ? 2 : 0;
    }
    int result = 0;
    for (int i = 1; i < argc; ++i) {
        const std::string argument = argv[i];
        const std::size_t mark = argument.rfind('!');
        const void* address =
            mark == std::string::npos ? parse_address(argv[i]) : find(argument.substr(0, mark), argument.substr(mark + 1));
        if (address == nullptr) {
            result = 2;
            continue;
        }
        const std::string text = hook::describe(address);
        std::printf("%s\n%s", argument.c_str(), text.c_str());
        if (text.find("cannot be hooked") != std::string::npos && result == 0) {
            result = 1;
        }
    }
    return std::fflush(stdout) == 0 ? result : 2;
}
