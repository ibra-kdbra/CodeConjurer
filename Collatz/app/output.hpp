#pragma once

#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>

namespace app {

// Reading or writing failed; the program ends with exit code 4.
class FileError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// The reader of a pipe has gone away, as in `hailstone seq 27 | head -3`. The program ends quietly.
class ReaderGone {};

// Gives every standard descriptor that the caller left closed a use in which reading or writing it fails as before.
// Otherwise the next file that is opened would take its number, and messages for standard error would end up in it.
void occupy_standard_descriptors() noexcept;

// Block-buffered output to a file or to standard output. Every failure is reported by an exception, also the ones
// that only show when the last block is written.
class Output {
public:
    explicit Output(const std::string& path);  // empty: standard output
    ~Output();
    Output(const Output&) = delete;
    Output& operator=(const Output&) = delete;

    // At least `size` writable characters; follow with advance_to(end of what was written).
    char* room_for(std::size_t size) {
        if (capacity_ - used_ < size) make_room(size);
        return buffer_ + used_;
    }
    void advance_to(const char* end) { used_ = static_cast<std::size_t>(end - buffer_); }

    Output& operator<<(std::string_view text);
    Output& operator<<(char c);
    Output& operator<<(std::uint64_t number);

    void flush();
    void finish();  // flushes and closes

private:
    void make_room(std::size_t size);

    std::string name_;
    int descriptor_;
    bool owned_;
    std::string storage_;
    char* buffer_;
    std::size_t capacity_;
    std::size_t used_ = 0;
};

// Lines of standard input. next() returns false at the end of the input and after Ctrl-C.
class InputLines {
public:
    bool next(std::string& line);
    std::uint64_t number() const { return number_; }  // of the line returned last, counted from 1
    bool interrupted() const { return interrupted_; }  // Ctrl-C ended the input

private:
    std::string buffer_;
    std::size_t position_ = 0;
    std::uint64_t number_ = 0;
    bool at_end_ = false;
    bool interrupted_ = false;
};

}  // namespace app
