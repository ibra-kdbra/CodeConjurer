// Reading the input and writing the output, with errors that can be reported.
#pragma once

#include <cstdio>
#include <stdexcept>
#include <streambuf>
#include <string>
#include <vector>

namespace abidump {

/// A file cannot be read. The text is the reason without the name of the file.
class InputError : public std::runtime_error {
public:
    explicit InputError(const std::string& what) : std::runtime_error(what) {}
};

/// The bytes of a file; `-` is standard input. Pipes work. Reading stops early if the first bytes show that the
/// file is of no interest, so that an endless input ends.
std::vector<unsigned char> read_input(const std::string& path);

/// Standard output with a memory for errors.
class OutputBuffer : public std::streambuf {
public:
    explicit OutputBuffer(std::FILE* file);

    /// Writes everything out. Returns false if any write has failed.
    bool finish();
    /// The number of the first error (errno).
    int error() const { return error_; }

protected:
    int_type overflow(int_type character) override;
    int sync() override;

private:
    bool write_out();

    std::FILE* file_;
    std::vector<char> buffer_;
    int error_ = 0;
};

}  // namespace abidump
