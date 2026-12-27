#ifndef JSONCONVERTER_SRC_NUMBERS_HPP
#define JSONCONVERTER_SRC_NUMBERS_HPP

#include <optional>
#include <string>
#include <string_view>

namespace jsonconverter {

/// Whether the whole text follows the grammar of JSON numbers.
bool is_number(std::string_view text) noexcept;

/// The nearest double for a text that follows the grammar of JSON numbers. A number too small for
/// a double gives zero with its sign, one too large gives nothing.
std::optional<double> to_double(std::string_view text);

/// Adds the shortest digits from which the same double is read again, always with a fraction or an
/// exponent. The number must be finite.
void append_double(std::string& text, double number);

}  // namespace jsonconverter

#endif
