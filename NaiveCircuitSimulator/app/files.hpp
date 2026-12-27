#pragma once

#include <cstddef>
#include <stdexcept>
#include <string>
#include <string_view>

namespace app {

// Reading or writing failed.
class FileError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// The content of a file, or of standard input for "-". Reading stops after `most` + 1 bytes, which is enough for the
// caller to see that there is too much.
std::string read_input(const std::string& path, std::size_t most);

// Output in large blocks to standard output (empty path) or to a file. A file is written under a temporary name in the
// same directory and gets its real name in finish(), so that nobody ever sees half of it and a failed run leaves an
// existing file alone. Every failure is thrown as FileError.
class Output {
public:
    explicit Output(const std::string& path);
    ~Output();
    Output(const Output&) = delete;
    Output& operator=(const Output&) = delete;

    void write(std::string_view text);
    void flush();
    void finish();

private:
    [[noreturn]] void fail(int reason) const;

    std::string name_;       // for messages
    std::string target_;     // the real name; empty when the output is written in place
    std::string temporary_;
    int descriptor_ = -1;
    bool owned_ = false;
    std::string buffer_;
};

// Ctrl-C removes the temporary file of an unfinished Output. Writing into a closed pipe or beyond the allowed file size
// becomes an error instead of the end of the program.
void install_signal_handlers();

}  // namespace app
