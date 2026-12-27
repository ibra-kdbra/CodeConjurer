#ifndef JSONCONVERTER_READ_HPP
#define JSONCONVERTER_READ_HPP

#include <jsonconverter/error.hpp>
#include <jsonconverter/export.hpp>
#include <jsonconverter/text_view.hpp>
#include <jsonconverter/value.hpp>

#include <cstddef>
#include <iosfwd>
#include <limits>
#include <utility>
#include <variant>

namespace jsonconverter {

/// What happens to {"a": 1, "a": 2}. Names are compared after their escapes are decoded.
enum class RepeatedNames {
    use_last,   ///< the last value, at the place of the first
    use_first,  ///< the first value
    refuse,     ///< an error at the second name
};

/// What happens to integers below -2^63 or above 2^64-1.
enum class HugeIntegers {
    use_nearest_double,
    refuse,
};

struct ReadOptions {
    static constexpr std::size_t no_limit = std::numeric_limits<std::size_t>::max();

    std::size_t max_depth = 1000;      ///< levels of arrays and objects inside each other
    std::size_t max_bytes = no_limit;  ///< size of the text
    RepeatedNames repeated_names = RepeatedNames::use_last;
    HugeIntegers huge_integers = HugeIntegers::use_nearest_double;

    // Extensions of JSON, all off.
    bool allow_comments = false;           ///< // to the end of the line, and /* */
    bool allow_trailing_commas = false;    ///< one comma after the last item or member
    bool replace_lone_surrogates = false;  ///< U+FFFD for a \ud800 to \udfff without its partner
};

/// Either a value or the error that prevented it.
class JSONCONVERTER_API ReadResult {
public:
    ReadResult(Value value) noexcept : content_(std::move(value)) {}
    ReadResult(Error error) noexcept : content_(std::move(error)) {}

    bool ok() const noexcept { return std::holds_alternative<Value>(content_); }
    explicit operator bool() const noexcept { return ok(); }

    /// The value. Without one, the Error is thrown.
    const Value& value() const&;
    Value& value() &;
    Value value() &&;

    /// The error. Without one, std::logic_error is thrown.
    const Error& error() const;

private:
    std::variant<Value, Error> content_;
};

/// Reads one JSON text (RFC 8259) in UTF-8. Every kind of value may be the outermost one, and a
/// byte order mark at the start is skipped. Throws an Error if the text is not acceptable.
JSONCONVERTER_API Value read(TextView text, const ReadOptions& options = {});

/// Reads a stream up to its end.
JSONCONVERTER_API Value read(std::istream& stream, const ReadOptions& options = {});

/// The same without an exception for an unacceptable text. std::bad_alloc is still thrown.
JSONCONVERTER_API ReadResult try_read(TextView text, const ReadOptions& options = {});
JSONCONVERTER_API ReadResult try_read(std::istream& stream, const ReadOptions& options = {});

}  // namespace jsonconverter

#endif
