#ifndef JSONCONVERTER_SRC_PARSER_HPP
#define JSONCONVERTER_SRC_PARSER_HPP

#include <jsonconverter/read.hpp>

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace jsonconverter {

/// Reads one JSON text. It keeps the open arrays and objects in a list instead of calling itself,
/// so that nested text cannot use up the stack.
class Parser {
public:
    /// Begins at the byte `start`. `text` and `options` must live as long as the parser.
    Parser(std::string_view text, std::size_t start, const ReadOptions& options) noexcept;

    Value run();

private:
    struct Open {
        Array* array;    // one of the two is set
        Object* object;
        Value ignored;   // takes the value of a repeated name that the options tell to ignore
    };

    [[noreturn]] void fail(ErrorCode code, const char* at, std::string message) const;
    [[noreturn]] void fail_at_end(std::string_view inside) const;
    [[noreturn]] void fail_expected(std::string_view wanted) const;
    std::string found(const char* at) const;

    bool at_end() const noexcept { return at_ == end_; }
    void skip_space();
    void skip_comment();

    /// Reads a scalar into `target`, or opens an array or an object. True if something was opened
    /// and is not closed yet.
    bool value(Value& target);
    void open(Value& target);
    /// After a value: moves on to the place for the next one, or returns null at the end.
    Value* next_place();
    Value* new_item() { return &open_.back().array->append(Value()); }
    Value* new_member();
    std::string_view open_kind() const noexcept { return open_.back().array != nullptr ? "an array" : "an object"; }
    char closing() const noexcept { return open_.back().array != nullptr ? ']' : '}'; }

    void word(std::string_view text);
    Value number();
    std::string string();
    void escape(std::string& text);
    unsigned four_hex_digits();

    const char* begin_;
    const char* at_;
    const char* end_;
    const ReadOptions& options_;
    std::vector<Open> open_;
};

}  // namespace jsonconverter

#endif
