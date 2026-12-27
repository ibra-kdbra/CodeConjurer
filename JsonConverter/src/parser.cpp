#include "parser.hpp"

#include "numbers.hpp"
#include "position.hpp"
#include "utf8.hpp"

#include <cstdint>
#include <limits>
#include <utility>

namespace jsonconverter {

namespace {

bool is_digit(char character) noexcept { return character >= '0' && character <= '9'; }

// Bytes that stand for themselves inside a string and need no further check.
bool is_plain(char character) noexcept {
    const auto byte = static_cast<unsigned char>(character);
    return byte >= 0x20 && byte < 0x80 && byte != '"' && byte != '\\';
}

}  // namespace

Parser::Parser(std::string_view text, std::size_t start, const ReadOptions& options) noexcept
    : begin_(text.data()), at_(text.data() + start), end_(text.data() + text.size()), options_(options) {}

// ---- Errors

void Parser::fail(ErrorCode code, const char* at, std::string message) const {
    const std::string_view text(begin_, static_cast<std::size_t>(end_ - begin_));
    Error::Details details;
    details.code = code;
    details.message = std::move(message);
    details.position = position_at(text, static_cast<std::size_t>(at - begin_));
    throw Error(std::move(details));
}

void Parser::fail_at_end(std::string_view inside) const {
    fail(ErrorCode::unexpected_end, end_, "end of text inside " + std::string(inside));
}

void Parser::fail_expected(std::string_view wanted) const {
    fail(ErrorCode::unexpected_character, at_, "expected " + std::string(wanted) + " but found " + found(at_));
}

std::string Parser::found(const char* at) const {
    return describe({begin_, static_cast<std::size_t>(end_ - begin_)}, static_cast<std::size_t>(at - begin_));
}

// ---- Structure

Value Parser::run() {
    skip_space();
    if (at_end()) {
        fail(ErrorCode::no_value, end_, "the text has no value");
    }
    Value result;
    for (Value* place = &result; place != nullptr;) {
        if (!value(*place)) {
            place = next_place();
        } else {
            place = open_.back().array != nullptr ? new_item() : new_member();
        }
    }
    return result;
}

bool Parser::value(Value& target) {
    if (at_end()) {
        fail_at_end(open_kind());  // the outermost value was checked by run()
    }
    switch (*at_) {
        case '{':
        case '[':
            open(target);
            skip_space();
            if (at_end()) {
                fail_at_end(open_kind());
            }
            if (*at_ == closing()) {
                ++at_;
                open_.pop_back();
                return false;
            }
            return true;
        case '"': target = string(); return false;
        case 't': word("true"); target = true; return false;
        case 'f': word("false"); target = false; return false;
        case 'n': word("null"); target = nullptr; return false;
        case '+':
        case '.': fail(ErrorCode::invalid_number, at_, "a number must not start with " + found(at_));
        case '/': fail(ErrorCode::unexpected_character, at_, "expected a value but found '/'; comments are not allowed");
        default:
            if (*at_ == '-' || is_digit(*at_)) {
                target = number();
                return false;
            }
            fail_expected("a value");
    }
}

void Parser::open(Value& target) {
    if (open_.size() >= options_.max_depth) {
        fail(ErrorCode::too_deep, at_,
             "more than " + std::to_string(options_.max_depth) + " levels of arrays and objects");
    }
    if (*at_ == '[') {
        target = Array();
        open_.push_back({&target.as_array(), nullptr, {}});
    } else {
        target = Object();
        open_.push_back({nullptr, &target.as_object(), {}});
    }
    ++at_;
}

Value* Parser::next_place() {
    for (;;) {
        skip_space();
        if (open_.empty()) {
            if (!at_end()) {
                fail(ErrorCode::text_after_value, at_, "expected the end of the text but found " + found(at_));
            }
            return nullptr;
        }
        if (at_end()) {
            fail_at_end(open_kind());
        }
        const bool comma = *at_ == ',';
        if (comma) {
            ++at_;
            skip_space();
            if (at_end()) {
                fail_at_end(open_kind());
            }
        }
        if (*at_ == closing() && (!comma || options_.allow_trailing_commas)) {
            ++at_;
            open_.pop_back();
            continue;
        }
        if (!comma) {
            fail_expected(open_.back().array != nullptr ? "',' or ']'" : "',' or '}'");
        }
        return open_.back().array != nullptr ? new_item() : new_member();
    }
}

Value* Parser::new_member() {
    if (*at_ != '"') {
        fail_expected("a member name in double quotes");
    }
    const char* const quote = at_;
    std::string name = string();
    skip_space();
    if (at_end()) {
        fail_at_end("an object");
    }
    if (*at_ != ':') {
        fail_expected("':'");
    }
    ++at_;
    skip_space();

    Object& object = *open_.back().object;
    Member* const present = object.find_member(name);
    if (present == nullptr) {
        return &object.add_member(std::move(name)).value();
    }
    switch (options_.repeated_names) {
        case RepeatedNames::use_last: return &present->value();
        case RepeatedNames::use_first: return &open_.back().ignored;
        case RepeatedNames::refuse: break;
    }
    fail(ErrorCode::repeated_name, quote, "the member name \"" + printable(name, 40) + "\" is repeated");
}

void Parser::skip_space() {
    for (;;) {
        while (!at_end() && (*at_ == ' ' || *at_ == '\n' || *at_ == '\r' || *at_ == '\t')) {
            ++at_;
        }
        if (at_end() || *at_ != '/' || !options_.allow_comments) {
            return;
        }
        skip_comment();
    }
}

void Parser::skip_comment() {
    const char* const start = at_;
    ++at_;
    if (at_end()) {
        fail_at_end("a comment");
    }
    const bool one_line = *at_ == '/';
    if (!one_line && *at_ != '*') {
        fail(ErrorCode::unexpected_character, start, "expected a comment, which begins with // or /*");
    }
    ++at_;
    while (!at_end()) {
        if (one_line && *at_ == '\n') {
            return;
        }
        if (!one_line && *at_ == '*' && at_ + 1 != end_ && at_[1] == '/') {
            at_ += 2;
            return;
        }
        const utf8::Decoded next = utf8::decode(at_, end_);
        if (!next.valid) {
            fail(ErrorCode::invalid_utf8, at_, "the text is not UTF-8: " + found(at_));
        }
        at_ += next.length;
    }
    if (!one_line) {
        fail_at_end("a comment");
    }
}

// ---- Scalars

void Parser::word(std::string_view text) {
    for (const char character : text) {
        if (at_end()) {
            fail_at_end("the word '" + std::string(text) + "'");
        }
        if (*at_ != character) {
            fail_expected("the word '" + std::string(text) + "'");
        }
        ++at_;
    }
}

Value Parser::number() {
    const char* const start = at_;
    const auto expect_digit = [this] {
        if (at_end()) {
            fail_at_end("a number");
        }
        if (!is_digit(*at_)) {
            fail(ErrorCode::invalid_number, at_, "expected a digit but found " + found(at_));
        }
    };
    const auto skip_digits = [this] {
        while (!at_end() && is_digit(*at_)) {
            ++at_;
        }
    };

    const bool negative = *at_ == '-';
    if (negative) {
        ++at_;
        expect_digit();
    }

    // The digits in front of the point, as long as they fit into 64 bits.
    constexpr std::uint64_t largest = std::numeric_limits<std::uint64_t>::max();
    std::uint64_t magnitude = 0;
    bool fits = true;
    if (*at_ == '0') {
        ++at_;
        if (!at_end() && is_digit(*at_)) {
            fail(ErrorCode::invalid_number, at_, "a number must not have a leading zero");
        }
    }
    for (; !at_end() && is_digit(*at_); ++at_) {
        const auto digit = static_cast<std::uint64_t>(*at_ - '0');
        fits = fits && magnitude <= (largest - digit) / 10;
        magnitude = fits ? magnitude * 10 + digit : magnitude;
    }

    bool integer = true;
    if (!at_end() && *at_ == '.') {
        integer = false;
        ++at_;
        expect_digit();
        skip_digits();
    }
    if (!at_end() && (*at_ == 'e' || *at_ == 'E')) {
        integer = false;
        ++at_;
        if (!at_end() && (*at_ == '+' || *at_ == '-')) {
            ++at_;
        }
        expect_digit();
        skip_digits();
    }

    if (integer && fits) {
        constexpr std::uint64_t lowest = std::uint64_t{1} << 63U;  // of -2^63
        if (!negative) {
            return magnitude;
        }
        if (magnitude == 0) {
            return -0.0;  // no integer has this sign
        }
        if (magnitude < lowest) {
            return -static_cast<std::int64_t>(magnitude);
        }
        if (magnitude == lowest) {
            return std::numeric_limits<std::int64_t>::min();
        }
    }
    if (integer && options_.huge_integers == HugeIntegers::refuse) {
        fail(ErrorCode::number_out_of_range, start, "number out of range: the integer needs more than 64 bits");
    }
    const std::optional<double> number = to_double({start, static_cast<std::size_t>(at_ - start)});
    if (!number) {
        fail(ErrorCode::number_out_of_range, start, "number out of range: it is too large for a double");
    }
    return *number;
}

std::string Parser::string() {
    ++at_;
    std::string text;
    for (;;) {
        const char* const start = at_;
        while (!at_end() && is_plain(*at_)) {
            ++at_;
        }
        text.append(start, at_);
        if (at_end()) {
            fail_at_end("a string");
        }
        if (*at_ == '"') {
            ++at_;
            return text;
        }
        if (*at_ == '\\') {
            escape(text);
        } else if (static_cast<unsigned char>(*at_) < 0x20) {
            fail(ErrorCode::control_character, at_, found(at_) + " inside a string must be written as an escape");
        } else {
            const utf8::Decoded next = utf8::decode(at_, end_);
            if (!next.valid) {
                fail(ErrorCode::invalid_utf8, at_, "the text is not UTF-8: " + found(at_));
            }
            text.append(at_, next.length);
            at_ += next.length;
        }
    }
}

void Parser::escape(std::string& text) {
    const char* const start = at_;
    ++at_;
    if (at_end()) {
        fail_at_end("a string");
    }
    const char kind = *at_;
    switch (kind) {
        case '"':
        case '\\':
        case '/': text += kind; break;
        case 'b': text += '\b'; break;
        case 'f': text += '\f'; break;
        case 'n': text += '\n'; break;
        case 'r': text += '\r'; break;
        case 't': text += '\t'; break;
        case 'u': break;
        default: fail(ErrorCode::invalid_escape, at_, "unknown escape: " + found(at_) + " after '\\'");
    }
    ++at_;
    if (kind != 'u') {
        return;
    }

    const auto is_high = [](unsigned unit) { return unit >= 0xD800 && unit <= 0xDBFF; };
    const auto is_low = [](unsigned unit) { return unit >= 0xDC00 && unit <= 0xDFFF; };
    const unsigned first = four_hex_digits();
    if (!is_high(first) && !is_low(first)) {
        utf8::append(text, first);
        return;
    }
    if (is_high(first) && end_ - at_ >= 2 && at_[0] == '\\' && at_[1] == 'u') {
        const char* const second_escape = at_;
        at_ += 2;
        const unsigned second = four_hex_digits();
        if (is_low(second)) {
            utf8::append(text, 0x10000 + ((first - 0xD800) << 10U) + (second - 0xDC00));
            return;
        }
        at_ = second_escape;  // it is a character of its own
    }
    if (!options_.replace_lone_surrogates) {
        if (is_high(first) && (at_end() || (*at_ == '\\' && at_ + 1 == end_))) {
            fail_at_end("a string");  // the partner may have been cut off
        }
        fail(ErrorCode::invalid_surrogate, start, "this half of a surrogate pair has no partner");
    }
    text += utf8::replacement;
}

unsigned Parser::four_hex_digits() {
    unsigned number = 0;
    for (int count = 0; count < 4; ++count, ++at_) {
        if (at_end()) {
            fail_at_end("a string");
        }
        const char digit = *at_;
        number *= 16;
        if (is_digit(digit)) {
            number += static_cast<unsigned>(digit - '0');
        } else if (digit >= 'a' && digit <= 'f') {
            number += static_cast<unsigned>(digit - 'a') + 10;
        } else if (digit >= 'A' && digit <= 'F') {
            number += static_cast<unsigned>(digit - 'A') + 10;
        } else {
            fail(ErrorCode::invalid_escape, at_, "expected a hexadecimal digit but found " + found(at_));
        }
    }
    return number;
}

}  // namespace jsonconverter
