#ifndef JSONCONVERTER_SRC_POSITION_HPP
#define JSONCONVERTER_SRC_POSITION_HPP

#include <jsonconverter/error.hpp>

#include <string>
#include <string_view>

namespace jsonconverter {

inline constexpr std::string_view byte_order_mark = "\xEF\xBB\xBF";

/// Line and column of a byte in a text. Everything in front of it must be UTF-8. Positions are only
/// worked out for errors, so reading does not have to count lines.
Position position_at(std::string_view text, std::size_t offset) noexcept;

/// The character at a place in a text, in words for a message: 'x', U+00E9, "end of text".
std::string describe(std::string_view text, std::size_t offset);

}  // namespace jsonconverter

#endif
