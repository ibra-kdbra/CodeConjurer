#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

/// Small helpers for text that do not depend on the locale of the machine.
namespace patterns::text {

/// Text as code points, so that one element is one character.
struct Decoded {
    std::u32string characters;
    std::size_t replaced = 0;  ///< how many bytes were not valid UTF-8
};

/// Reads UTF-8. Every byte that is not part of a valid character becomes U+FFFD.
Decoded decode(std::string_view bytes);

/// Writes UTF-8. Values that are no characters become U+FFFD.
std::string encode(std::u32string_view characters);

/// Number of characters, not bytes.
std::size_t length(std::string_view bytes);

/// The value in quotation marks for a message: one line, printable, at most `limit` characters.
std::string quoted(std::string_view value, std::size_t limit = 40);

/// Reads the whole text as a decimal number; nothing if there is anything else in it.
std::optional<long long> whole_number(std::string_view value);

/// A short text that gives exactly the same number when it is read again: "10", "0.1", "1e+100".
std::string number(double value);

/// Reads the whole text as a number in the form that number() writes.
std::optional<double> real_number(std::string_view value);

/// With one digit after the point: "21.0", "-0.5". Halves are rounded away from zero, and there is no "-0.0".
/// Throws std::invalid_argument for a number that is not finite or not below 1e17.
std::string one_decimal(double value);

/// "a,b" gives two parts, "" gives one empty part.
std::vector<std::string> split(std::string_view value, char separator);

/// "a, b, c"
std::string joined(const std::vector<std::string>& parts, std::string_view separator = ", ");

/// "1 wagon", "2 wagons"
std::string counted(std::size_t amount, std::string_view thing);

/// Breaks prose at spaces so that no line, indentation included, is wider than `width`.
std::string wrapped(std::string_view prose, std::size_t width, std::size_t indentation);

/// Fills up with spaces on the right; a longer text stays as it is.
std::string padded(std::string_view value, std::size_t width);

}  // namespace patterns::text
