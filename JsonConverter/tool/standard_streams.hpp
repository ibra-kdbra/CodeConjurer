#ifndef JSONCONV_STANDARD_STREAMS_HPP
#define JSONCONV_STANDARD_STREAMS_HPP

#include <exception>
#include <string>
#include <string_view>

namespace jsonconv {

/// The program that read the output has ended. There is nobody left to tell.
class ClosedPipe : public std::exception {
public:
    const char* what() const noexcept override { return "closed pipe"; }
};

/// Keeps the system from translating line breaks.
void use_binary_streams();

/// Everything up to the end of standard input. Throws a jsonconverter::Error (cannot_read).
std::string read_standard_input();

/// Throws a jsonconverter::Error (cannot_write) or a ClosedPipe.
void write_standard_output(std::string_view text);

/// One line on standard error.
void print_message(const std::string& line) noexcept;

}  // namespace jsonconv

#endif
