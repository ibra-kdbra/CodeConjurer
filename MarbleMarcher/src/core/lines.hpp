// Text files with `key = value` lines: levels, records, settings and the head of a replay.
#pragma once

#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace marble {

// A text that cannot be used. The message contains the line number if there is one.
class TextError : public std::runtime_error {
public:
    TextError(int line, const std::string& what)
        : std::runtime_error(line > 0 ? "line " + std::to_string(line) + ": " + what : what), line_(line) {}
    int line() const { return line_; }

private:
    int line_;
};

struct KeyLine {
    int number = 0;
    std::string key;
    std::string value;
};

std::string_view trimmedText(std::string_view text);
// Splits the text at line ends; '\r' before '\n' does not count.
std::vector<std::string_view> textLines(std::string_view text);
// `key = value`, or nothing for empty lines and comments (#). Throws TextError for anything else.
std::optional<KeyLine> readKeyLine(std::string_view line, int number);

// Whole-word conversions: nothing if any character is left over or the number does not fit.
std::optional<double> readReal(std::string_view text);  // finite numbers only
std::optional<std::int64_t> readWhole(std::string_view text);
std::vector<double> readReals(std::string_view text, int line);  // separated by blanks

// Shortest text that gives the same number again.
std::string writeReal(double value);

// 64 bit FNV-1a, written as 16 hexadecimal digits.
std::string checkSum(std::string_view text);

// The file as a whole. Throws TextError if it cannot be read or is larger than `limit`.
std::string readWholeFile(const std::string& path, std::size_t limit);

}  // namespace marble
