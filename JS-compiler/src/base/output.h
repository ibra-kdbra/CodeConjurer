#pragma once

#include <cstddef>
#include <string>
#include <string_view>

namespace jsteps {

// Where results go. A failed write throws FileError, which no script can catch.
class Output {
public:
    virtual ~Output() = default;
    virtual void write(std::string_view text) = 0;
    virtual void flush() {}
};

class TextOutput : public Output {
public:
    void write(std::string_view text) override { text_.append(text); }
    const std::string& text() const { return text_; }

private:
    std::string text_;
};

// Whether a read or write that has just failed can be repeated: it was
// interrupted, or whoever gave us the descriptor has made it one that does not
// wait. In that case this waits. Otherwise `errno` still has the reason.
bool canRepeat(int descriptor, bool writing);

// Buffered writing to a file descriptor.
class FileOutput : public Output {
public:
    // `name` is used in messages. With `eachLine` every line is passed on at
    // once, as a person at a terminal expects it.
    FileOutput(int descriptor, std::string name, bool eachLine);

    void write(std::string_view text) override;
    void flush() override;

private:
    int descriptor_;
    std::string name_;
    bool eachLine_;
    std::string buffer_;
};

}  // namespace jsteps
