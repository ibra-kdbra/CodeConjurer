#ifndef JSONCONVERTER_ERROR_HPP
#define JSONCONVERTER_ERROR_HPP

#include <jsonconverter/export.hpp>

#include <cstddef>
#include <exception>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace jsonconverter {

/// What went wrong. The numbers are part of the interface and do not change.
enum class ErrorCode {
    // The text is not acceptable JSON.
    no_value = 1,              ///< the text is empty or holds only white space
    unexpected_end = 2,        ///< the text stops inside a value
    unexpected_character = 3,  ///< a character that cannot stand at this place
    invalid_number = 4,        ///< a number that does not follow the grammar, such as 01 or 1.
    number_out_of_range = 5,   ///< a number that no double can hold, or an integer that must stay exact
    invalid_escape = 6,        ///< an unknown escape, or \u without four hexadecimal digits
    invalid_surrogate = 7,     ///< \ud800 to \udfff without its partner
    control_character = 8,     ///< a character below U+0020 that is not written as an escape
    invalid_utf8 = 9,          ///< bytes that are not UTF-8, in a text or in a string to be written
    repeated_name = 10,        ///< a member name that occurs twice, if the options forbid it
    too_deep = 11,             ///< more levels of arrays and objects than the options allow
    text_after_value = 12,     ///< something other than white space follows the value
    input_too_large = 13,      ///< more bytes than the options allow

    // A file or a stream failed.
    cannot_read = 20,
    cannot_write = 21,

    // A value was used in a way that it does not support.
    wrong_kind = 30,       ///< for example a string where an integer is wanted
    not_an_integer = 31,   ///< a number with a fraction where an integer is wanted
    does_not_fit = 32,     ///< a number outside the range of the type asked for
    no_such_member = 33,   ///< an object has no member of that name
    no_such_item = 34,     ///< an array has no item at that place
    invalid_path = 35,     ///< a text that is no JSON Pointer
    not_finite = 36,       ///< not-a-number or infinity, for which JSON has no notation
    null_pointer = 37,     ///< a null pointer where a text is wanted

    // CSV.
    invalid_table = 40,    ///< text that is not CSV, or data that does not form a table
};

/// The name of the code as written above, for example "unexpected_end".
JSONCONVERTER_API std::string_view to_string(ErrorCode code) noexcept;

/// A place in a text. The column counts characters, not bytes; a line ends with a line feed.
struct Position {
    std::size_t offset = 0;  ///< bytes before the place
    std::size_t line = 1;
    std::size_t column = 1;
};

/// The one exception type of the library. It is also the error half of a ReadResult.
class JSONCONVERTER_API Error : public std::exception {
public:
    struct Details {
        ErrorCode code{};
        std::string message{};                ///< one line, without position, path and file
        std::optional<Position> position{};   ///< for errors in a text
        std::optional<std::string> path{};    ///< JSON Pointer to the value concerned, if it is known
        std::string file{};                   ///< the file concerned, or empty
    };

    explicit Error(Details details);
    // There is no move: a moved-from exception would have no message left.
    Error(const Error&) noexcept;
    Error& operator=(const Error&) noexcept;
    ~Error() override;

    ErrorCode code() const noexcept;
    const std::string& message() const noexcept;
    const std::optional<Position>& position() const noexcept;
    const std::optional<std::string>& path() const noexcept;
    const std::string& file() const noexcept;

    /// Everything in one line: "server.json: line 4, column 17: expected ',' or '}' but found 'x'".
    const char* what() const noexcept override;

private:
    struct State;
    std::shared_ptr<const State> state_;
};

/// The text with everything that could disturb a terminal (control characters, invisible
/// characters, bytes that are not UTF-8) replaced by a visible notation. What goes beyond
/// `max_characters` is cut off and replaced by "...".
JSONCONVERTER_API std::string printable(std::string_view text,
                                        std::size_t max_characters = std::numeric_limits<std::size_t>::max());

}  // namespace jsonconverter

#endif
