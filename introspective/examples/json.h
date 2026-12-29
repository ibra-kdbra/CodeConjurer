// Saves the variables of a reflective object as JSON (RFC 8259) and reads them back:
//
//     std::string text = json::write(settings);
//     json::read(text, settings);              // throws json::Error with line and column
//
// Types: bool, numbers, enumerations (as numbers), std::string, std::optional, std::vector, std::map with texts as keys,
// and reflective classes in each other. Static and constant variables are left out.
#ifndef EXAMPLES_JSON_H
#define EXAMPLES_JSON_H

#include <introspective.h>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

#include <locale.h>  // newlocale

namespace json {

struct Error : std::runtime_error {
    using std::runtime_error::runtime_error;
};

namespace detail {

template <class Type>
inline constexpr bool is_optional = false;
template <class Inner>
inline constexpr bool is_optional<std::optional<Inner>> = true;
template <class Type>
inline constexpr bool is_vector = false;
template <class Inner>
inline constexpr bool is_vector<std::vector<Inner>> = true;
template <class Type>
inline constexpr bool is_map = false;
template <class Inner>
inline constexpr bool is_map<std::map<std::string, Inner>> = true;

// Is this member saved?
template <class Member>
inline constexpr bool is_saved = Member::Kind == introspective::MemberKind::Data && !Member::IsStatic && !Member::IsConst;

template <class Type>
struct Unknown {
    static_assert(std::is_void_v<Type>, "json: this type cannot be written as JSON; make the class reflective or add the type");
};

class Writer {
public:
    std::string text;

    template <class Type>
    void write(Type const& value)
    {
        if constexpr (std::is_same_v<Type, bool>) {
            text += value ? "true" : "false";
        } else if constexpr (std::is_enum_v<Type>) {
            write(static_cast<std::underlying_type_t<Type>>(value));
        } else if constexpr (std::is_arithmetic_v<Type>) {
            if constexpr (std::is_floating_point_v<Type>)
                if (!std::isfinite(value))
                    throw Error("JSON has no number for infinity and for 'not a number'");
            char digits[64];
            text.append(digits, std::to_chars(digits, digits + sizeof digits, +value).ptr);
        } else if constexpr (std::is_same_v<Type, std::string>) {
            write_string(value);
        } else if constexpr (is_optional<Type>) {
            if (value)
                write(*value);
            else
                text += "null";
        } else if constexpr (is_vector<Type>) {
            open('[');
            for (std::size_t i = 0; i < value.size(); ++i) {
                next();
                if constexpr (std::is_same_v<Type, std::vector<bool>>)
                    write(static_cast<bool>(value[i]));
                else
                    write(value[i]);
            }
            close(']');
        } else if constexpr (is_map<Type>) {
            open('{');
            for (auto const& [key, inner] : value)
                write_entry(key, inner);
            close('}');
        } else if constexpr (introspective::Introspected<Type>) {
            open('{');
            introspective::for_each<Type>([&](auto member) {
                if constexpr (is_saved<decltype(member)>)
                    write_entry(member.ScriptName, member.get(value));
            });
            close('}');
        } else {
            static_assert(sizeof(Unknown<Type>) > 0);
        }
    }

private:
    template <class Type>
    void write_entry(std::string_view key, Type const& value)
    {
        next();
        write_string(key);
        text += ": ";
        write(value);
    }
    void write_string(std::string_view string)
    {
        text += '"';
        for (char const character : string) {
            if (character == '"' || character == '\\') {
                text += '\\';
                text += character;
            } else if (static_cast<unsigned char>(character) < 0x20) {
                char code[8];
                std::snprintf(code, sizeof code, "\\u%04x", static_cast<unsigned>(character));
                text += code;
            } else {
                text += character;
            }
        }
        text += '"';
    }

    // Line breaks and spaces. `is_empty_` is true directly behind an opening bracket.
    void open(char bracket)
    {
        text += bracket;
        ++depth_;
        is_empty_ = true;
    }
    void next()
    {
        text += is_empty_ ? "\n" : ",\n";
        text.append(depth_ * 2, ' ');
        is_empty_ = false;
    }
    void close(char bracket)
    {
        --depth_;
        if (!is_empty_) {
            text += '\n';
            text.append(depth_ * 2, ' ');
        }
        text += bracket;
        is_empty_ = false;
    }
    std::size_t depth_ = 0;
    bool is_empty_ = false;
};

class Reader {
public:
    explicit Reader(std::string_view text) : text_(text) {}

    template <class Type>
    void read(Type& value)
    {
        skip_spaces();
        if constexpr (std::is_same_v<Type, bool>) {
            value = take("true") || (take("false") ? false : fail("true or false expected"));
        } else if constexpr (std::is_enum_v<Type>) {
            std::underlying_type_t<Type> number{};
            read(number);
            value = static_cast<Type>(number);
        } else if constexpr (std::is_arithmetic_v<Type>) {
            read_number(value);
        } else if constexpr (std::is_same_v<Type, std::string>) {
            value = read_string();
        } else if constexpr (is_optional<Type>) {
            value.reset();
            if (!take("null"))
                read(value.emplace());
        } else if constexpr (is_vector<Type>) {
            value.clear();
            read_list('[', ']', [&] {
                typename Type::value_type element{};
                read(element);
                value.push_back(std::move(element));
            });
        } else if constexpr (is_map<Type>) {
            value.clear();
            read_list('{', '}', [&] {
                std::size_t const start = position_;
                std::string key = read_key();
                if (value.contains(key))
                    fail("the name '" + key + "' is there twice", start);
                read(value[key]);
            });
        } else if constexpr (introspective::Introspected<Type>) {
            std::vector<bool> seen(introspective::count<Type>);
            read_list('{', '}', [&] {
                std::size_t const start = position_;
                std::string const key = read_key();
                std::size_t index = 0;
                bool found = false;
                introspective::for_each<Type>([&](auto member) {
                    if constexpr (is_saved<decltype(member)>) {
                        if (!found && member.ScriptName == key) {
                            found = true;
                            if (seen[index])
                                fail("the name '" + key + "' is there twice", start);
                            seen[index] = true;
                            read(member.get(value));
                        }
                    }
                    ++index;
                });
                if (!found)
                    fail(std::string(introspective::ShortTypeName<Type>()) + " has no variable '" + key + "'", start);
            });
        } else {
            static_assert(sizeof(Unknown<Type>) > 0);
        }
    }

    void expect_end()
    {
        skip_spaces();
        if (position_ != text_.size())
            fail("the text goes on after the end of the value");
    }

private:
    static constexpr int deepest = 200;

    [[noreturn]] bool fail(std::string const& problem, std::size_t position) const
    {
        std::size_t line = 1, column = 1;
        for (char const character : text_.substr(0, position)) {
            ++column;
            if (character == '\n')
                ++line, column = 1;
        }
        throw Error("line " + std::to_string(line) + ", column " + std::to_string(column) + ": " + problem);
    }
    [[noreturn]] bool fail(std::string const& problem) const { fail(problem, position_); }

    char peek() const { return position_ < text_.size() ? text_[position_] : '\0'; }
    bool take(std::string_view word)
    {
        if (!text_.substr(position_).starts_with(word))
            return false;
        position_ += word.size();
        return true;
    }
    void skip_spaces()
    {
        position_ = std::min(text_.find_first_not_of(" \t\r\n", position_), text_.size());
    }

    template <class Element>
    void read_list(char open, char close, Element const& read_element)
    {
        if (!take(std::string_view(&open, 1)))
            fail(std::string("'") + open + "' expected");
        if (++depth_ > deepest)
            fail("more than " + std::to_string(deepest) + " lists inside of each other");
        skip_spaces();
        if (!take(std::string_view(&close, 1))) {
            do {
                skip_spaces();
                read_element();
                skip_spaces();
            } while (take(","));
            if (!take(std::string_view(&close, 1)))
                fail(std::string("',' or '") + close + "' expected");
        }
        --depth_;
    }
    std::string read_key()
    {
        std::string key = read_string();
        skip_spaces();
        if (!take(":"))
            fail("':' expected");
        return key;
    }

    static bool is_digit(char character) { return character >= '0' && character <= '9'; }

    // The grammar of JSON is stricter than std::from_chars: no 01, no 1., no inf.
    std::string_view number_text()
    {
        std::size_t const start = position_;
        auto const digits = [&] {
            if (!is_digit(peek()))
                fail("number expected", start);
            while (is_digit(peek()))
                ++position_;
        };
        take("-");
        if (!take("0"))
            digits();
        if (take("."))
            digits();
        if (take("e") || take("E")) {
            if (!take("+"))
                take("-");
            digits();
        }
        return text_.substr(start, position_ - start);
    }
    // The same as std::from_chars, which some versions of libc++ have only for whole numbers.
    template <class Number>
    static std::from_chars_result to_number(std::string_view digits, Number& value)
    {
        char const* const end = digits.data() + digits.size();
        if constexpr (requires { std::from_chars(digits.data(), end, value); }) {
            return std::from_chars(digits.data(), end, value);
        } else {
            static locale_t const plain = newlocale(LC_ALL_MASK, "C", nullptr);  // the user may write numbers with a comma
            std::string const text(digits);
            if constexpr (std::is_same_v<Number, float>)
                value = strtof_l(text.c_str(), nullptr, plain);
            else if constexpr (std::is_same_v<Number, double>)
                value = strtod_l(text.c_str(), nullptr, plain);
            else
                value = strtold_l(text.c_str(), nullptr, plain);
            return {end, std::isinf(value) ? std::errc::result_out_of_range : std::errc()};
        }
    }
    // std::from_chars does not say whether a number is too large or too close to 0.
    static bool is_below_one(std::string_view number)
    {
        std::size_t const end = std::min(number.find_first_of("eE"), number.size());
        std::string_view const digits = number.substr(0, end);
        std::string_view power = number.substr(std::min(end + 1, number.size()));
        if (power.starts_with('+'))
            power.remove_prefix(1);
        long long exponent = 0;
        if (std::from_chars(power.data(), power.data() + power.size(), exponent).ec == std::errc::result_out_of_range)
            return power.starts_with('-');
        auto const first = static_cast<long long>(std::min(digits.find_first_of("123456789"), digits.size()));
        auto const point = static_cast<long long>(std::min(digits.find('.'), digits.size()));
        return first - point > exponent || (first < point && first - point >= exponent);
    }
    template <class Number>
    void read_number(Number& value)
    {
        std::size_t const start = position_;
        std::string_view const digits = number_text();
        auto const result = to_number(digits, value);
        if (result.ptr != digits.data() + digits.size() || result.ec == std::errc::invalid_argument)
            fail("whole number expected", start);
        if constexpr (std::is_floating_point_v<Number>)
            if (result.ec == std::errc::result_out_of_range && is_below_one(digits)) {
                value = digits.front() == '-' ? -Number(0) : Number(0);  // 1e-999: there is no nearer number
                return;
            }
        if (result.ec != std::errc())
            fail("the number " + std::string(digits) + " does not fit into this variable", start);
    }

    unsigned read_code()
    {
        unsigned code = 0;
        std::string_view const digits = text_.substr(position_, 4);
        auto const result = std::from_chars(digits.data(), digits.data() + digits.size(), code, 16);
        if (digits.size() != 4 || result.ptr != digits.data() + 4)
            fail("four hexadecimal digits expected behind \\u");
        position_ += 4;
        return code;
    }
    void add_character(std::string& string)  // behind \u; writes UTF-8
    {
        std::size_t const start = position_;
        unsigned code = read_code();
        if (code >= 0xDC00 && code < 0xE000)
            fail("the second half of a surrogate pair stands alone", start);
        if (code >= 0xD800 && code < 0xDC00) {
            unsigned const second = take("\\u") ? read_code() : 0;
            if (second < 0xDC00 || second >= 0xE000)
                fail("the second half of a surrogate pair is missing", start);
            code = 0x10000 + ((code - 0xD800) << 10) + (second - 0xDC00);
        }
        if (code < 0x80) {
            string += static_cast<char>(code);
        } else if (code < 0x800) {
            string += static_cast<char>(0xC0 | (code >> 6));
            string += static_cast<char>(0x80 | (code & 0x3F));
        } else if (code < 0x10000) {
            string += static_cast<char>(0xE0 | (code >> 12));
            string += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
            string += static_cast<char>(0x80 | (code & 0x3F));
        } else {
            string += static_cast<char>(0xF0 | (code >> 18));
            string += static_cast<char>(0x80 | ((code >> 12) & 0x3F));
            string += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
            string += static_cast<char>(0x80 | (code & 0x3F));
        }
    }
    std::string read_string()
    {
        if (!take("\""))
            fail("text in quotation marks expected");
        std::string result;
        while (!take("\"")) {
            if (position_ == text_.size())
                fail("the quotation mark at the end is missing");
            char const character = text_[position_];
            if (static_cast<unsigned char>(character) < 0x20)
                fail("a control character in a text has to be written as \\u");
            ++position_;
            if (character != '\\') {
                result += character;
                continue;
            }
            char const letter = peek();
            std::string_view const letters = "\"\\/bfnrt", meanings = "\"\\/\b\f\n\r\t";
            if (letter == 'u') {
                ++position_;
                add_character(result);
            } else if (letter != '\0' && letters.find(letter) != std::string_view::npos) {
                ++position_;
                result += meanings[letters.find(letter)];
            } else {
                fail("unknown character behind \\");
            }
        }
        return result;
    }

    std::string_view text_;
    std::size_t position_ = 0;
    int depth_ = 0;
};

}  // namespace detail

template <class Type>
std::string write(Type const& value)
{
    detail::Writer writer;
    writer.write(value);
    return writer.text;
}

// Variables that the text does not mention keep their value. If there is an error, `value` is not changed.
template <class Type>
void read(std::string_view text, Type& value)
{
    detail::Reader reader(text);
    Type result = value;
    reader.read(result);
    reader.expect_end();
    value = std::move(result);
}

}  // namespace json

#endif  // EXAMPLES_JSON_H
