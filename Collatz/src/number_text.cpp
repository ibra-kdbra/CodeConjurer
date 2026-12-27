#include "hailstone/number_text.hpp"

#include <algorithm>
#include <optional>

#include "wide.hpp"

namespace hailstone {

namespace {

bool is_digit(char c) { return c >= '0' && c <= '9'; }
bool is_hex_digit(char c) { return is_digit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'); }
bool is_blank(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }
bool is_exponent_mark(char c) { return c == 'e' || c == 'E'; }

[[noreturn]] void refuse(ErrorKind kind, std::string_view word, const std::string& reason) {
    throw Error(kind, quoted(word) + " " + reason);
}

[[noreturn]] void refuse_length(std::string_view word, std::uint64_t max_digits) {
    refuse(ErrorKind::too_long, word, "has more than " + std::to_string(max_digits) + " decimal digits, the limit");
}

std::string_view without_leading_zeros(std::string_view digits) {
    const std::size_t first = digits.find_first_not_of('0');
    return first == std::string_view::npos ? digits.substr(digits.size() - 1) : digits.substr(first);
}

// Explains why the character at `position` does not belong into a decimal number.
[[noreturn]] void refuse_character(std::string_view word, std::string_view body, std::size_t position) {
    const char c = body[position];
    const bool after_digit = position > 0 && is_digit(body[position - 1]);
    if (static_cast<unsigned char>(c) >= 0x80)
        refuse(ErrorKind::not_a_number, word, "is not a number: only the digits 0 to 9 are accepted");
    if (c == '.') refuse(ErrorKind::not_a_number, word, "is a fraction; only whole numbers are accepted");
    if (c == ',')
        refuse(ErrorKind::not_a_number, word, "contains a comma; write digit groups with '_', as in 1_000_000");
    if (c == '_') refuse(ErrorKind::not_a_number, word, "is not a number: '_' may only stand between two digits");
    if (is_blank(c)) refuse(ErrorKind::not_a_number, word, "contains a blank inside of the number");
    if (is_exponent_mark(c) && after_digit) {
        std::size_t next = position + 1;
        if (next < body.size() && (body[next] == '+' || body[next] == '-')) ++next;
        if (next < body.size() && is_digit(body[next]))
            refuse(ErrorKind::not_a_number, word, "uses exponent notation, which is not accepted; write powers as 10^3");
    }
    if (after_digit)
        refuse(ErrorKind::not_a_number, word, "is not a number: unexpected " + quoted(body.substr(position, 1)));
    refuse(ErrorKind::not_a_number, word, "is not a number");
}

// Removes '_' after checking that each one stands between two digits.
template <class IsDigit>
std::string collect_digits(std::string_view word, std::string_view body, IsDigit accepted) {
    std::string digits;
    digits.reserve(body.size());
    for (std::size_t i = 0; i < body.size(); ++i) {
        if (accepted(body[i])) {
            digits += body[i];
        } else if (body[i] != '_' || i == 0 || i + 1 == body.size() || !accepted(body[i - 1]) ||
                   !accepted(body[i + 1])) {
            refuse_character(word, body, i);
        }
    }
    return digits;
}

Natural parse_plain(std::string_view word, std::string_view body, std::uint64_t max_digits) {
    const std::string all = collect_digits(word, body, is_digit);
    const std::string_view digits = without_leading_zeros(all);
    if (max_digits != 0 && digits.size() > max_digits) refuse_length(word, max_digits);
    return Natural::from_decimal(digits);
}

Natural parse_hex(std::string_view word, std::string_view body, std::uint64_t max_digits) {
    if (body.empty()) refuse(ErrorKind::not_a_number, word, "has no digits after 0x");
    for (std::size_t i = 0; i < body.size(); ++i) {
        const bool separator = body[i] == '_' && i > 0 && i + 1 < body.size() && is_hex_digit(body[i - 1]) &&
                               is_hex_digit(body[i + 1]);
        if (!is_hex_digit(body[i]) && !separator)
            refuse(ErrorKind::not_a_number, word,
                   "is not a hexadecimal number: unexpected " + quoted(body.substr(i, 1)));
    }
    const std::string all = collect_digits(word, body, is_hex_digit);
    const std::string_view digits = without_leading_zeros(all);
    // Checked on the length first, so that an enormous text costs no arithmetic.
    if (max_digits != 0 && detail::min_digits(4 * (digits.size() - 1) + 1) > max_digits)
        refuse_length(word, max_digits);
    Natural value = Natural::from_hex(digits);
    if (max_digits != 0 && value.decimal_length() > max_digits) refuse_length(word, max_digits);
    return value;
}

// One of the numbers A, B, C in A^B+C: digits only.
std::string_view power_part(std::string_view word, std::string_view part, const char* role) {
    if (part.empty()) refuse(ErrorKind::not_a_number, word, std::string("lacks ") + role);
    if (!std::all_of(part.begin(), part.end(), is_digit))
        refuse(ErrorKind::not_a_number, word,
               "is not a number: " + quoted(part) + " should be " + role + " in plain decimal digits");
    return without_leading_zeros(part);
}

// A^B, A^B+C or A^B-C taken apart, without leading zeros.
struct PowerText {
    std::string_view base;
    std::string_view exponent;
    std::string_view offset;
    bool subtracted;
};

PowerText split_power(std::string_view word, std::string_view body) {
    const std::size_t caret = body.find('^');
    const std::size_t sign = body.find_first_of("+-", caret);
    const bool has_offset = sign != std::string_view::npos;
    if (sign == caret + 1) refuse(ErrorKind::not_a_number, word, "has a sign before the exponent, which is not accepted");
    PowerText parts;
    parts.base = power_part(word, body.substr(0, caret), "the base");
    parts.exponent =
        power_part(word, body.substr(caret + 1, has_offset ? sign - caret - 1 : sign), "the exponent");
    parts.offset = has_offset ? power_part(word, body.substr(sign + 1), "the number after the power") : "0";
    parts.subtracted = has_offset && body[sign] == '-';
    return parts;
}

// The power alone. `most` is the number of decimal digits it may have, 0 for no limit.
Natural power_value(std::string_view word, const PowerText& parts, std::uint64_t most, std::uint64_t max_digits) {
    if (parts.exponent == "0") {
        if (parts.base == "0") refuse(ErrorKind::not_a_number, word, "contains 0^0, which has no value");
        return 1;
    }
    if (most != 0 && parts.base.size() > most) refuse_length(word, max_digits);
    const Natural base = Natural::from_decimal(parts.base);
    if (base <= 1) return base;  // whatever the exponent is
    // base^count has more than (bits - 1) * count bits, which gives a lower bound for its digits. 20 digits hold every
    // 64-bit number, and with a longer exponent the power fits into no memory.
    const std::optional<std::uint64_t> count =
        parts.exponent.size() > 20 ? std::nullopt : Natural::from_decimal(parts.exponent).to_u64();
    const detail::u128 bits = detail::u128{base.bit_length() - 1} * count.value_or(UINT64_MAX) + 1;
    if (most != 0) {
        if (!count || detail::high_word(bits) != 0 || detail::min_digits(detail::low_word(bits)) > most)
            refuse_length(word, max_digits);
    } else if (!count || bits > detail::u128{1} << 43) {  // 1 TiB
        refuse(ErrorKind::too_long, word, "is too large to be computed");
    }
    return Natural::power(base, *count);
}

Natural parse_power(std::string_view word, std::string_view body, std::uint64_t max_digits) {
    const PowerText parts = split_power(word, body);
    if (max_digits != 0 && parts.offset.size() > max_digits) {
        if (!parts.subtracted) refuse_length(word, max_digits);
        refuse(ErrorKind::too_long, word,
               "subtracts a number with more than " + std::to_string(max_digits) + " decimal digits, the limit");
    }
    // A power that has two digits more than the limit is still too long after the subtraction; with one it may fit.
    const std::uint64_t most = max_digits == 0 ? 0 : max_digits + (parts.subtracted ? 1 : 0);
    Natural value = power_value(word, parts, most, max_digits);
    const Natural offset = Natural::from_decimal(parts.offset);
    if (parts.subtracted) {
        if (value < offset) refuse(ErrorKind::not_positive, word, "is negative; the number must be positive");
        value -= offset;
    } else {
        value += offset;
    }
    if (max_digits != 0 && value.decimal_length() > max_digits) refuse_length(word, max_digits);
    return value;
}

// Called for a text with a minus sign in front of `body`. "-5x" is malformed, "-0" is zero, and the rest is negative.
[[noreturn]] void refuse_negative(std::string_view word, std::string_view body) {
    if (body.empty()) refuse(ErrorKind::not_a_number, word, "is a sign without a number");
    if (!is_digit(body.front())) refuse(ErrorKind::not_a_number, word, "is not a number");
    bool is_zero = false;
    if (body.size() > 1 && body[0] == '0' && (body[1] == 'x' || body[1] == 'X')) {
        is_zero = parse_hex(word, body.substr(2), 0).is_zero();
    } else if (body.find('^') != std::string_view::npos) {
        split_power(word, body);
        refuse(ErrorKind::not_positive, word, "begins with a minus sign; the number must be positive");
    } else {
        is_zero = without_leading_zeros(collect_digits(word, body, is_digit)) == "0";
    }
    if (is_zero) refuse(ErrorKind::not_positive, word, "is zero; the number must be at least 1");
    refuse(ErrorKind::not_positive, word, "is negative; the number must be positive");
}

// Length in bytes of the character at the start of `text` if it is safe to show in a message, else 0. Control
// characters, marks that reorder or hide text, and bytes that are not valid UTF-8 are not.
std::size_t printable_length(std::string_view text) {
    const auto byte = [&](std::size_t i) { return static_cast<unsigned char>(text[i]); };
    if (byte(0) < 0x80) return byte(0) >= 0x20 && byte(0) != 0x7f ? 1 : 0;
    const std::size_t length = byte(0) >= 0xf0 ? 4 : byte(0) >= 0xe0 ? 3 : 2;
    if (byte(0) < 0xc2 || byte(0) > 0xf4 || text.size() < length) return 0;
    std::uint32_t code = byte(0) & (0x7fU >> length);
    for (std::size_t i = 1; i < length; ++i) {
        if ((byte(i) & 0xc0) != 0x80) return 0;
        code = (code << 6) | (byte(i) & 0x3fU);
    }
    constexpr std::uint32_t smallest[] = {0, 0, 0x80, 0x800, 0x10000};
    if (code < smallest[length] || code > 0x10ffff || (code >= 0xd800 && code <= 0xdfff)) return 0;
    const bool hidden = code < 0xa1 || code == 0xad || code == 0x61c || (code >= 0x200b && code <= 0x200f) ||
                        (code >= 0x2028 && code <= 0x202e) || (code >= 0x2060 && code <= 0x206f) || code == 0xfeff;
    return hidden ? 0 : length;
}

}  // namespace

std::string quoted(std::string_view word) {
    constexpr std::size_t longest = 60;
    constexpr std::size_t kept = 24;
    const auto append_safe = [](std::string& out, std::string_view part) {
        static const char hex[] = "0123456789abcdef";
        while (!part.empty()) {
            const std::size_t length = printable_length(part);
            if (length != 0) {
                out += part.substr(0, length);
                part.remove_prefix(length);
                continue;
            }
            const auto byte = static_cast<unsigned char>(part.front());
            out += "\\x";
            out += hex[byte >> 4];
            out += hex[byte & 15];
            part.remove_prefix(1);
        }
    };
    std::string text = "'";
    if (word.size() <= longest) {
        append_safe(text, word);
        return text + "'";
    }
    append_safe(text, word.substr(0, kept));
    text += "...";
    append_safe(text, word.substr(word.size() - kept));
    return text + "' (" + std::to_string(word.size()) + " characters)";
}

Natural parse_start(std::string_view text, std::uint64_t max_digits) {
    std::string_view word = text;
    while (!word.empty() && is_blank(word.front())) word.remove_prefix(1);
    while (!word.empty() && is_blank(word.back())) word.remove_suffix(1);
    if (word.empty()) throw Error(ErrorKind::not_a_number, "the number is empty");

    std::string_view body = word;
    if (body.front() == '-') refuse_negative(word, body.substr(1));
    if (body.front() == '+') {
        body.remove_prefix(1);
        if (body.empty()) refuse(ErrorKind::not_a_number, word, "is a sign without a number");
    }

    Natural value;
    if (body.size() >= 2 && body[0] == '0' && (body[1] == 'x' || body[1] == 'X'))
        value = parse_hex(word, body.substr(2), max_digits);
    else if (is_digit(body.front()) && body.find('^') != std::string_view::npos)
        value = parse_power(word, body, max_digits);
    else
        value = parse_plain(word, body, max_digits);
    if (value.is_zero()) refuse(ErrorKind::not_positive, word, "is zero; the number must be at least 1");
    return value;
}

std::uint64_t parse_count(std::string_view text, std::uint64_t least, std::uint64_t most, std::string_view what) {
    const auto fail = [&](ErrorKind kind) {
        throw Error(kind, std::string(what) + " expects a whole number from " + std::to_string(least) + " to " +
                              std::to_string(most) + ", got " + quoted(text));
    };
    if (text.empty() || !std::all_of(text.begin(), text.end(), is_digit)) fail(ErrorKind::not_a_number);
    std::uint64_t value = 0;
    for (const char c : text) {
        const auto digit = static_cast<std::uint64_t>(c - '0');
        if (value > (most - digit) / 10 || digit > most) fail(ErrorKind::out_of_range);
        value = value * 10 + digit;
    }
    if (value < least) fail(ErrorKind::out_of_range);
    return value;
}

}  // namespace hailstone
