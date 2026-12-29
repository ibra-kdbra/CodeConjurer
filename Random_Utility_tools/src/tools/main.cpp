// The same program for all commands; the build gives each one its name.
#include <iostream>

#include "tools/files.hpp"
#include "tools/tools.hpp"

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#include <windows.h>
// after windows.h
#include <shellapi.h>
#else
#include <csignal>
#endif

int main(int argc, char** argv) {
    std::vector<std::string> arguments;
    std::ios::sync_with_stdio(false);
#ifdef _WIN32
    // argv has lost the characters that are not in the code page of the system.
    static_cast<void>(argc);
    static_cast<void>(argv);
    int count = 0;
    if (wchar_t** wide = CommandLineToArgvW(GetCommandLineW(), &count)) {
        for (int i = 1; i < count; ++i) {
            const int size = WideCharToMultiByte(CP_UTF8, 0, wide[i], -1, nullptr, 0, nullptr, nullptr);
            std::string text(static_cast<std::size_t>(size), '\0');
            WideCharToMultiByte(CP_UTF8, 0, wide[i], -1, &text[0], size, nullptr, nullptr);
            text.resize(text.size() - 1);
            arguments.push_back(text);
        }
        LocalFree(wide);
    }
    _setmode(_fileno(stdin), _O_BINARY);
    _setmode(_fileno(stdout), _O_BINARY);
#else
    arguments.assign(argv + (argc > 0 ? 1 : 0), argv + argc);
#ifdef SIGXFSZ
    // A file above the limit is an error with a message, not the end of the program.
    std::signal(SIGXFSZ, SIG_IGN);
#endif
#endif
    fm::removeTemporaryFilesWhenStopped();
    return fm::runTool(FM_TOOL, arguments, {std::cin, std::cout, std::cerr});
}
