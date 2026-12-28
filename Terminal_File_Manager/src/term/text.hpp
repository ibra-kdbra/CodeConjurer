// Text that comes from outside (file names, command lines, file contents) and has to appear in a terminal.
//
// Everything here takes arbitrary bytes. What comes back is valid UTF-8 without control characters, and its width in
// columns is known. The functions can be applied to their own results without changing them again.
#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

namespace term {

struct CodePoint {
    char32_t value = 0;      // U+FFFD for a byte that does not belong to valid UTF-8
    std::size_t length = 0;  // number of bytes, at least 1
    bool valid = false;
};

// Decodes the character that starts at `at`, which must be smaller than the size of `bytes`.
CodePoint decode(std::string_view bytes, std::size_t at);
void append_utf8(std::string& out, char32_t value);
bool is_valid_utf8(std::string_view bytes);

// The smallest unit that is shown as a whole: a letter with its combining marks, or the replacement of one character
// that must not reach the terminal.
struct Unit {
    std::string shown;      // safe bytes
    int width = 0;          // columns, at least 1
    std::size_t begin = 0;  // where it comes from in the original bytes
    std::size_t end = 0;
};

class UnitReader {
public:
    explicit UnitReader(std::string_view bytes) : bytes_(bytes) {}
    std::optional<Unit> next();

private:
    std::string_view bytes_;
    std::size_t at_ = 0;
};

// Control characters appear as their picture (a line break as ␊), invalid bytes as U+FFFD, characters that change the
// direction of writing or that would be invisible as their number, for example <U+202E>.
std::string visible(std::string_view bytes);
int width_of(std::string_view bytes);

// The longest beginning that fits into the columns.
std::string clip(std::string_view bytes, int columns);
// The same, but a text that does not fit ends with `mark`.
std::string shorten(std::string_view bytes, int columns, std::string_view mark);
// Shortens a file name so that its ending remains: a-very-long-na….txt
std::string shorten_name(std::string_view name, int columns, std::string_view mark);

std::string pad_right(std::string_view bytes, int columns);
std::string pad_left(std::string_view bytes, int columns);

// Everything outside ASCII becomes one question mark per column, so that an arrangement stays as it was.
std::string to_ascii(std::string_view bytes);

// Letters without regard to case, also outside ASCII. Invalid bytes stay as they are.
std::string fold_case(std::string_view bytes);
bool contains_ignoring_case(std::string_view text, std::string_view part);

// True if the locale of the user says UTF-8. A locale that is not installed on this computer is judged by its name.
bool locale_is_utf8();

}  // namespace term
