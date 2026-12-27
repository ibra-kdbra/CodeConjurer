#ifndef JSONCONVERTER_WRITE_HPP
#define JSONCONVERTER_WRITE_HPP

#include <jsonconverter/export.hpp>
#include <jsonconverter/value.hpp>

#include <cstddef>
#include <iosfwd>
#include <limits>
#include <string>

namespace jsonconverter {

enum class Layout {
    compact,  ///< no white space at all
    spaces,   ///< one line for each item and member, indented by WriteOptions::indent_width spaces
    tabs,     ///< the same, indented by one tab for each level
};

struct WriteOptions {
    static constexpr std::size_t no_limit = std::numeric_limits<std::size_t>::max();

    Layout layout = Layout::compact;
    unsigned indent_width = 2;

    /// With an indented layout: an array without arrays and objects in it stays on one line if that
    /// line, with its indentation and name, has at most this many characters. 0 turns it off.
    std::size_t one_line_width = 0;

    bool sort_names = false;           ///< by Unicode code points, on all levels
    bool ascii_only = false;           ///< everything above U+007F as \u escapes
    bool escape_for_html = false;      ///< also <, >, &, U+2028 and U+2029 as \u escapes
    bool final_line_break = false;     ///< a line feed after the value
    bool replace_invalid_utf8 = false; ///< U+FFFD for bytes that are not UTF-8, instead of an error
    bool non_finite_as_null = false;   ///< null for not-a-number and infinity, instead of an error
    std::size_t max_depth = 1000;      ///< deeper values are an error; the default suits ReadOptions
};

/// The value as JSON text. Throws an Error that names the path of the value for which JSON has no
/// notation: a string that is not UTF-8, not-a-number, infinity, or too many levels.
JSONCONVERTER_API std::string write(const Value& value, const WriteOptions& options = {});

/// Writes to a stream. Settings of the stream such as std::hex or its locale have no effect and
/// are not changed. Nothing is written if the value cannot be; a stream that fails is an Error.
JSONCONVERTER_API void write(std::ostream& stream, const Value& value, const WriteOptions& options = {});

/// Compact text. A stream that fails is reported by its state, as usual for this operator.
JSONCONVERTER_API std::ostream& operator<<(std::ostream& stream, const Value& value);

}  // namespace jsonconverter

#endif
