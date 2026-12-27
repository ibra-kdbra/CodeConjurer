#include "standard_streams.hpp"

#include <jsonconverter/error.hpp>

#include <cerrno>
#include <cstdio>
#include <system_error>

#ifdef _WIN32
#    include <fcntl.h>
#    include <io.h>
#endif

namespace jsonconv {

namespace {

std::string reason(int number) { return std::generic_category().message(number); }

}  // namespace

void use_binary_streams() {
#ifdef _WIN32
    _setmode(_fileno(stdin), _O_BINARY);
    _setmode(_fileno(stdout), _O_BINARY);
#endif
}

std::string read_standard_input() {
    std::string text;
    char buffer[65536];
    for (;;) {
        errno = 0;
        const std::size_t count = std::fread(buffer, 1, sizeof buffer, stdin);
        text.append(buffer, count);
        if (std::ferror(stdin) != 0) {
            throw jsonconverter::Error(
                {jsonconverter::ErrorCode::cannot_read, "cannot read standard input: " + reason(errno)});
        }
        if (count < sizeof buffer) {
            return text;
        }
    }
}

void write_standard_output(std::string_view text) {
    errno = 0;
    const bool written = std::fwrite(text.data(), 1, text.size(), stdout) == text.size() && std::fflush(stdout) == 0;
    // Some errors only appear when the file is closed. Nothing is written after this.
    const int error = errno;
    if (std::fclose(stdout) == 0 && written) {
        return;
    }
    const int number = written ? errno : error;
    if (number == EPIPE) {
        throw ClosedPipe();
    }
    throw jsonconverter::Error(
        {jsonconverter::ErrorCode::cannot_write, "cannot write standard output: " + reason(number)});
}

void print_message(const std::string& line) noexcept {
    // If this fails, there is no other place for the message; the exit status still tells.
    std::fputs(line.c_str(), stderr);
    std::fputc('\n', stderr);
}

}  // namespace jsonconv
