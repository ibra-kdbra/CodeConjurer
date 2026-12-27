#include "base/numbers.h"

#include "base/unicode.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <limits>
#include <vector>

namespace jsteps {

namespace {

constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
constexpr double kInfinity = std::numeric_limits<double>::infinity();
constexpr double kTwo53 = 9007199254740992.0;
constexpr char kDigits[] = "0123456789abcdefghijklmnopqrstuvwxyz";

// Length of the longest decimal literal (digits, fraction, exponent, no sign)
// at the start of the text.
std::size_t decimalPrefix(std::string_view text) {
    std::size_t at = 0;
    const auto digits = [&] {
        const std::size_t from = at;
        while (at < text.size() && isDigit(static_cast<unsigned char>(text[at]))) {
            ++at;
        }
        return at - from;
    };
    std::size_t count = digits();
    if (at < text.size() && text[at] == '.') {
        ++at;
        const std::size_t fraction = digits();
        if (count == 0 && fraction == 0) {
            return 0;
        }
        count += fraction;
    }
    if (count == 0) {
        return 0;
    }
    const std::size_t mantissaEnd = at;
    if (at < text.size() && (text[at] == 'e' || text[at] == 'E')) {
        ++at;
        if (at < text.size() && (text[at] == '+' || text[at] == '-')) {
            ++at;
        }
        if (digits() == 0) {
            at = mantissaEnd;
        }
    }
    return at;
}

// The part of a UTF-16 text that is plain ASCII, as bytes.
std::string asciiPrefix(std::u16string_view text) {
    std::string out;
    out.reserve(text.size());
    for (const char16_t unit : text) {
        if (unit == 0 || unit >= 0x80) {
            break;
        }
        out += static_cast<char>(unit);
    }
    return out;
}

double readPowerOfTwo(std::string_view digits, unsigned bitsPerDigit) {
    std::uint64_t mantissa = 0;
    std::int64_t dropped = 0;
    bool sticky = false;
    for (const char c : digits) {
        const unsigned digit = digitValue(static_cast<unsigned char>(c));
        for (unsigned bit = bitsPerDigit; bit-- > 0;) {
            const bool one = ((digit >> bit) & 1) != 0;
            // 54 bits are enough to round to 53; later ones only matter as "not zero".
            if (mantissa < (std::uint64_t{1} << 53)) {
                mantissa = (mantissa << 1) | (one ? 1 : 0);
            } else {
                ++dropped;
                sticky = sticky || one;
            }
        }
    }
    if (mantissa >= (std::uint64_t{1} << 53)) {
        const bool half = (mantissa & 1) != 0;
        mantissa >>= 1;
        ++dropped;
        if (half && (sticky || (mantissa & 1) != 0)) {
            ++mantissa;
        }
    }
    return std::ldexp(static_cast<double>(mantissa), static_cast<int>(std::min<std::int64_t>(dropped, 5000)));
}

}  // namespace

std::string numberToText(double value) {
    if (std::isnan(value)) {
        return "NaN";
    }
    if (value == 0) {
        return "0";
    }
    if (std::isinf(value)) {
        return value < 0 ? "-Infinity" : "Infinity";
    }
    char buffer[64];
    if (std::fabs(value) < kTwo53 && value == std::trunc(value)) {
        const auto end = std::to_chars(buffer, buffer + sizeof buffer, static_cast<std::int64_t>(value)).ptr;
        return std::string(buffer, end);
    }

    // to_chars delivers the shortest digits in the form d.ddde+xx.
    const auto end = std::to_chars(buffer, buffer + sizeof buffer, std::fabs(value), std::chars_format::scientific).ptr;
    const std::string_view text(buffer, static_cast<std::size_t>(end - buffer));
    const std::size_t mark = text.find('e');
    std::string digits(1, text[0]);
    if (mark > 2) {
        digits += text.substr(2, mark - 2);
    }
    int exponent = 0;
    const std::size_t exponentStart = mark + (text[mark + 1] == '+' ? 2 : 1);
    std::from_chars(text.data() + exponentStart, text.data() + text.size(), exponent);

    std::string out = value < 0 ? "-" : "";
    const int count = static_cast<int>(digits.size());
    const int point = exponent + 1;  // number of digits before the decimal point
    if (point >= count && point <= 21) {
        out += digits;
        out.append(static_cast<std::size_t>(point - count), '0');
    } else if (point > 0 && point <= 21) {
        out += digits.substr(0, static_cast<std::size_t>(point)) + "." + digits.substr(static_cast<std::size_t>(point));
    } else if (point > -6 && point <= 0) {
        out += "0.";
        out.append(static_cast<std::size_t>(-point), '0');
        out += digits;
    } else {
        out += digits[0];
        if (count > 1) {
            out += "." + digits.substr(1);
        }
        out += exponent < 0 ? "e-" : "e+";
        out += std::to_string(std::abs(exponent));
    }
    return out;
}

namespace {

// A whole number of any size with the few operations that shortestDigits() needs.
class Natural {
public:
    explicit Natural(std::uint64_t value) {
        for (; value != 0; value >>= 32) {
            words_.push_back(static_cast<std::uint32_t>(value));
        }
    }

    void multiply(std::uint32_t factor) {
        std::uint64_t carry = 0;
        for (std::uint32_t& word : words_) {
            carry += std::uint64_t{word} * factor;
            word = static_cast<std::uint32_t>(carry);
            carry >>= 32;
        }
        if (carry != 0) {
            words_.push_back(static_cast<std::uint32_t>(carry));
        }
    }
    void multiplyByPowerOfTwo(int exponent) {
        words_.insert(words_.begin(), static_cast<std::size_t>(exponent / 32), 0);
        multiply(std::uint32_t{1} << (exponent % 32));
    }
    Natural plus(const Natural& other) const {
        Natural sum(0);
        std::uint64_t carry = 0;
        for (std::size_t i = 0; i < words_.size() || i < other.words_.size() || carry != 0; ++i) {
            carry += std::uint64_t{at(i)} + other.at(i);
            sum.words_.push_back(static_cast<std::uint32_t>(carry));
            carry >>= 32;
        }
        return sum;
    }
    // `other` must not be larger.
    void subtract(const Natural& other) {
        std::uint64_t borrow = 0;
        for (std::size_t i = 0; i < words_.size(); ++i) {
            const std::uint64_t part = std::uint64_t{words_[i]} - other.at(i) - borrow;
            words_[i] = static_cast<std::uint32_t>(part);
            borrow = part >> 63;
        }
        while (!words_.empty() && words_.back() == 0) {
            words_.pop_back();
        }
    }
    // Less than 0, 0 or more than 0, like the difference of both.
    int compare(const Natural& other) const {
        for (std::size_t i = std::max(words_.size(), other.words_.size()); i-- > 0;) {
            if (at(i) != other.at(i)) {
                return at(i) < other.at(i) ? -1 : 1;
            }
        }
        return 0;
    }

private:
    std::uint32_t at(std::size_t i) const { return i < words_.size() ? words_[i] : 0; }

    std::vector<std::uint32_t> words_;  // lowest first
};

// The digits d of the shortest number 0.ddd * radix^point that is read back as
// `value`, which has to be positive and finite. Of several the closest one. This
// is the method of Steele and White with exact numbers: everything is a multiple
// of a common unit, so nothing is ever rounded.
std::string shortestDigits(double value, unsigned radix, int& point) {
    int exponent = 0;
    std::frexp(value, &exponent);
    exponent = std::max(exponent - 53, -1074);  // of the last bit
    const auto bits = static_cast<std::uint64_t>(std::ldexp(value, -exponent));
    // Between the neighbours of a power of two the lower one is closer.
    const bool closeBelow = bits == std::uint64_t{1} << 52 && exponent > -1074;

    // In units of a quarter of the last bit. Whatever lies less than `above` or
    // `below` away is read back as `value`; at exactly this distance the number
    // with an even last bit wins.
    Natural rest(bits * 4);
    Natural above(2);
    Natural below(closeBelow ? 1 : 2);
    Natural one(4);
    const bool even = bits % 2 == 0;
    if (exponent < 0) {
        one.multiplyByPowerOfTwo(-exponent);
    } else {
        rest.multiplyByPowerOfTwo(exponent);
        above.multiplyByPowerOfTwo(exponent);
        below.multiplyByPowerOfTwo(exponent);
    }
    const auto next = [&] {
        rest.multiply(radix);
        above.multiply(radix);
        below.multiply(radix);
    };
    const auto reachesOne = [&] { return rest.plus(above).compare(one) >= (even ? 0 : 1); };

    point = 0;
    for (; reachesOne(); ++point) {
        one.multiply(radix);
    }
    // Moves on until the first digit is not 0, which is one step too far.
    do {
        next();
        --point;
    } while (!reachesOne());
    ++point;

    std::string digits;
    for (;; next()) {
        unsigned digit = 0;
        for (; rest.compare(one) >= 0; ++digit) {
            rest.subtract(one);
        }
        const bool canEnd = rest.compare(below) <= (even ? 0 : -1);
        const bool canEndAbove = reachesOne();
        if (!canEnd && !canEndAbove) {
            digits += kDigits[digit];
            continue;
        }
        const int half = rest.plus(rest).compare(one);
        const bool up = canEndAbove && (!canEnd || half > 0 || (half == 0 && digit % 2 != 0));
        digits += kDigits[digit + (up ? 1 : 0)];
        return digits;
    }
}

}  // namespace

std::string numberToRadix(double value, unsigned radix) {
    if (radix == 10 || std::isnan(value) || std::isinf(value) || value == 0) {
        return numberToText(value);
    }
    const double magnitude = std::fabs(value);
    std::string out;
    if (magnitude < kTwo53 && magnitude == std::floor(magnitude)) {
        for (auto rest = static_cast<std::uint64_t>(magnitude); rest != 0; rest /= radix) {
            out += kDigits[rest % radix];
        }
        std::reverse(out.begin(), out.end());
    } else {
        int point = 0;
        out = shortestDigits(magnitude, radix, point);
        const int size = static_cast<int>(out.size());
        if (point <= 0) {
            out.insert(0, "0." + std::string(static_cast<std::size_t>(-point), '0'));
        } else if (point < size) {
            out.insert(static_cast<std::size_t>(point), 1, '.');
        } else {
            out.append(static_cast<std::size_t>(point - size), '0');
        }
    }
    return value < 0 ? "-" + out : out;
}

std::string numberToFixed(double value, unsigned decimals) {
    if (!(std::fabs(value) < 1e21)) {
        return numberToText(value);
    }
    // 1074 decimals write every double exactly, so the rounding below sees the
    // true value and not one that was rounded before.
    constexpr int kExact = 1074;
    char buffer[kExact + 32];
    const auto end =
        std::to_chars(buffer, buffer + sizeof buffer, std::fabs(value), std::chars_format::fixed, kExact).ptr;
    std::string digits(buffer, end);
    const std::size_t point = digits.find('.');
    const bool roundUp = digits[point + 1 + decimals] >= '5';
    digits.resize(point + 1 + decimals);
    if (roundUp) {
        std::size_t at = digits.size();
        while (at > 0) {
            --at;
            if (digits[at] == '.') {
                continue;
            }
            if (digits[at] != '9') {
                ++digits[at];
                break;
            }
            digits[at] = '0';
            if (at == 0) {
                digits.insert(digits.begin(), '1');
            }
        }
    }
    if (decimals == 0) {
        digits.pop_back();
    }
    return value < 0 ? "-" + digits : digits;
}

double readDecimal(std::string_view text) {
    double value = 0;
    const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
    if (result.ec != std::errc::result_out_of_range) {
        return value;
    }
    // Too large or too small. The size of the first digit that is not zero decides.
    const std::size_t mark = std::min(text.find_first_of("eE"), text.size());
    const std::string_view mantissa = text.substr(0, mark);
    const std::size_t first = mantissa.find_first_of("123456789");
    if (first == std::string_view::npos) {
        return 0;
    }
    const std::size_t point = std::min(mantissa.find('.'), mantissa.size());
    double magnitude = first < point ? static_cast<double>(point - first) : -static_cast<double>(first - point);
    if (mark < text.size()) {
        const bool negative = text[mark + 1] == '-';
        double exponent = 0;
        for (const char c : text.substr(mark + 1)) {
            if (isDigit(static_cast<unsigned char>(c))) {
                exponent = exponent * 10 + (c - '0');
            }
        }
        magnitude += negative ? -exponent : exponent;
    }
    return magnitude > 0 ? kInfinity : 0;
}

double readWhole(std::string_view digits, unsigned radix) {
    switch (radix) {
        case 2: return readPowerOfTwo(digits, 1);
        case 4: return readPowerOfTwo(digits, 2);
        case 8: return readPowerOfTwo(digits, 3);
        case 10: return readDecimal(digits);
        case 16: return readPowerOfTwo(digits, 4);
        case 32: return readPowerOfTwo(digits, 5);
        default: break;
    }
    // Groups of digits that fit exactly keep the number of roundings small.
    double value = 0;
    for (std::size_t at = 0; at < digits.size();) {
        std::uint64_t group = 0;
        std::uint64_t scale = 1;
        while (at < digits.size() && scale < (std::uint64_t{1} << 47)) {
            group = group * radix + digitValue(static_cast<unsigned char>(digits[at++]));
            scale *= radix;
        }
        value = value * static_cast<double>(scale) + static_cast<double>(group);
    }
    return value;
}

double textToNumber(std::u16string_view text) {
    text = trimmed(text);
    if (text.empty()) {
        return 0;
    }
    const std::string ascii = asciiPrefix(text);
    if (ascii.size() != text.size()) {
        return kNaN;
    }
    std::string_view rest = ascii;
    if (rest.size() > 2 && rest[0] == '0') {
        const char mark = static_cast<char>(rest[1] | 0x20);
        const unsigned radix = mark == 'x' ? 16 : mark == 'o' ? 8 : mark == 'b' ? 2 : 0;
        if (radix != 0) {
            rest.remove_prefix(2);
            for (const char c : rest) {
                if (digitValue(static_cast<unsigned char>(c)) >= radix) {
                    return kNaN;
                }
            }
            return readWhole(rest, radix);
        }
    }
    const bool negative = rest[0] == '-';
    if (negative || rest[0] == '+') {
        rest.remove_prefix(1);
    }
    double value;
    if (rest == "Infinity") {
        value = kInfinity;
    } else if (!rest.empty() && decimalPrefix(rest) == rest.size()) {
        value = readDecimal(rest);
    } else {
        return kNaN;
    }
    return negative ? -value : value;
}

double leadingNumber(std::u16string_view text) {
    const std::string ascii = asciiPrefix(trimmed(text, true, false));
    std::string_view rest = ascii;
    const bool negative = !rest.empty() && rest[0] == '-';
    if (negative || (!rest.empty() && rest[0] == '+')) {
        rest.remove_prefix(1);
    }
    double value;
    if (rest.substr(0, 8) == "Infinity") {
        value = kInfinity;
    } else {
        const std::size_t length = decimalPrefix(rest);
        if (length == 0) {
            return kNaN;
        }
        value = readDecimal(rest.substr(0, length));
    }
    return negative ? -value : value;
}

double leadingInteger(std::u16string_view text, std::int32_t radix) {
    const std::string ascii = asciiPrefix(trimmed(text, true, false));
    std::string_view rest = ascii;
    const bool negative = !rest.empty() && rest[0] == '-';
    if (negative || (!rest.empty() && rest[0] == '+')) {
        rest.remove_prefix(1);
    }
    if (radix != 0 && (radix < 2 || radix > 36)) {
        return kNaN;
    }
    if ((radix == 0 || radix == 16) && rest.size() >= 2 && rest[0] == '0' && (rest[1] == 'x' || rest[1] == 'X')) {
        rest.remove_prefix(2);
        radix = 16;
    }
    const unsigned base = radix == 0 ? 10 : static_cast<unsigned>(radix);
    std::size_t length = 0;
    while (length < rest.size() && digitValue(static_cast<unsigned char>(rest[length])) < base) {
        ++length;
    }
    if (length == 0) {
        return kNaN;
    }
    const double value = readWhole(rest.substr(0, length), base);
    return negative ? -value : value;
}

std::int32_t toInt32(double value) {
    const auto small = static_cast<double>(std::numeric_limits<std::int32_t>::max());
    if (value >= -small && value <= small) {
        return static_cast<std::int32_t>(value);
    }
    if (!std::isfinite(value)) {
        return 0;
    }
    constexpr double kTwo32 = 4294967296.0;
    double rest = std::fmod(std::trunc(value), kTwo32);
    if (rest < 0) {
        rest += kTwo32;
    }
    return static_cast<std::int32_t>(static_cast<std::uint32_t>(rest));
}

double remainderOf(double left, double right) {
    if (std::isfinite(left) && std::isinf(right)) {
        return left;
    }
    return std::fmod(left, right);
}

double powerOf(double base, double exponent) {
    if (std::isnan(exponent) || (std::fabs(base) == 1 && std::isinf(exponent))) {
        return kNaN;
    }
    return std::pow(base, exponent);
}

bool readArrayIndex(std::u16string_view text, std::uint32_t& index) {
    if (text.empty() || text.size() > 10 || (text[0] == '0' && text.size() > 1)) {
        return false;
    }
    std::uint64_t value = 0;
    for (const char16_t unit : text) {
        if (!isDigit(unit)) {
            return false;
        }
        value = value * 10 + (unit - u'0');
    }
    if (value >= std::numeric_limits<std::uint32_t>::max()) {
        return false;
    }
    index = static_cast<std::uint32_t>(value);
    return true;
}

}  // namespace jsteps
