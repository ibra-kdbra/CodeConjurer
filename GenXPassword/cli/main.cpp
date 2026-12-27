#include "cli.h"
#include "secret.h"

#include <cstdio>
#include <iostream>

#if defined(_WIN32)
#include <windows.h>
#include <shellapi.h>
#include <fcntl.h>
#include <io.h>
#endif

namespace {

std::vector<std::string> utf8Arguments(int argc, char *argv[])
{
    std::vector<std::string> arguments;
#if defined(_WIN32)
    // argv has already lost every character outside the active code page.
    static_cast<void>(argc);
    static_cast<void>(argv);
    int count{ 0 };
    LPWSTR *const wide{ CommandLineToArgvW(GetCommandLineW(), &count) };
    for (int i{ 1 }; wide != nullptr && i < count; ++i) {
        const int size{ WideCharToMultiByte(CP_UTF8, 0, wide[i], -1, nullptr, 0, nullptr, nullptr) };
        std::string text(size > 0? static_cast<std::size_t>(size): 1U, '\0');
        WideCharToMultiByte(CP_UTF8, 0, wide[i], -1, &text[0], size, nullptr, nullptr);
        text.pop_back();
        arguments.push_back(std::move(text));
    }
    LocalFree(wide);
#else
    for (int i{ 1 }; i < argc; ++i)
        arguments.emplace_back(argv[i]);
#endif
    return arguments;
}

} // namespace

int main(int argc, char *argv[])
{
#if defined(_WIN32)
    SetConsoleOutputCP(CP_UTF8);
    _setmode(_fileno(stdout), _O_BINARY);
#endif
    // Our own buffer, so that the passwords in it can be erased.
    static char buffer[4096];
    std::setvbuf(stdout, buffer, _IOFBF, sizeof buffer);

    genx::SystemRandom random;
    int status{ genx::runCli(utf8Arguments(argc, argv), std::cout, std::cerr, random) };

    if (std::fflush(stdout) != 0 && status == genx::EXIT_OK) {
        std::cerr << "genxpass: cannot write to standard output\n";
        status = genx::EXIT_RUNTIME;
    }
    genx::secureWipe(buffer, sizeof buffer);
    return status;
}
