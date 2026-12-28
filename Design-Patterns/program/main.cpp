// The program `patterns`. Which categories it contains is decided by the build.

#include "common/cli.hpp"
#include "lessons.hpp"  // generated: all_lessons() for the categories of this build

#include <array>
#include <cerrno>
#include <cstdio>
#include <iostream>
#include <streambuf>

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#else
#include <csignal>
#endif

namespace {

/// Standard output that remembers why writing failed; std::cout only knows that it did.
class StandardOutput : public std::streambuf {
public:
    StandardOutput() { setp(buffer_.data(), buffer_.data() + buffer_.size()); }
    int error() const { return error_; }

protected:
    int_type overflow(int_type next) override {
        if (sync() != 0) return traits_type::eof();
        if (!traits_type::eq_int_type(next, traits_type::eof())) sputc(traits_type::to_char_type(next));
        return traits_type::not_eof(next);
    }

    int sync() override {
        const auto size = static_cast<std::size_t>(pptr() - pbase());
        setp(buffer_.data(), buffer_.data() + buffer_.size());
        errno = 0;
        if (std::fwrite(buffer_.data(), 1, size, stdout) == size && std::fflush(stdout) == 0) return 0;
        if (error_ == 0) error_ = errno != 0 ? errno : EIO;
        return -1;
    }

private:
    std::array<char, 1 << 15> buffer_;
    int error_ = 0;
};

}  // namespace

int main(int argc, char** argv) {
#ifdef _WIN32
    // The same bytes on every machine: no carriage returns.
    _setmode(_fileno(stdout), _O_BINARY);
#else
    // A closed pipe is reported as failed writing instead of ending the program without a status.
    std::signal(SIGPIPE, SIG_IGN);
#endif
    StandardOutput buffer;
    std::ostream out(&buffer);
    std::cin.tie(&out);

    const std::vector<std::string> arguments(argv + (argc > 0 ? 1 : 0), argv + argc);
    const int status = patterns::run_program(patterns::all_lessons(), arguments, {std::cin, out}, std::cerr);
    std::cin.tie(nullptr);
    out.flush();
    if (out) return status;
    // `patterns ... | head -1` is no reason for a message: the reader has what it wanted.
    if (buffer.error() != EPIPE) std::cerr << "patterns: the output could not be written\n";
    return status == patterns::status_ok ? patterns::status_failed : status;
}
