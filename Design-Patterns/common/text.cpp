#include "text.hpp"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <limits>
#include <locale>
#include <sstream>
#include <stdexcept>

namespace patterns::text {

namespace {

constexpr char32_t replacement = 0xFFFD;

/// Length of the valid UTF-8 character at the start of `bytes`, or 0. Puts its value into `character`.
std::size_t read_character(std::string_view bytes, char32_t& character) {
    const auto first = static_cast<unsigned char>(bytes[0]);
    if (first < 0x80) {
        character = first;
        return 1;
    }
    std::size_t size = 0;
    char32_t smallest = 0;
    if ((first & 0xE0) == 0xC0) {
        size = 2;
        smallest = 0x80;
        character = first & 0x1F;
    } else if ((first & 0xF0) == 0xE0) {
        size = 3;
        smallest = 0x800;
        character = first & 0x0F;
    } else if ((first & 0xF8) == 0xF0) {
        size = 4;
        smallest = 0x10000;
        character = first & 0x07;
    } else {
        return 0;
    }
    if (bytes.size() < size) return 0;
    for (std::size_t i = 1; i < size; ++i) {
        const auto next = static_cast<unsigned char>(bytes[i]);
        if ((next & 0xC0) != 0x80) return 0;
        character = (character << 6) | (next & 0x3F);
    }
    const bool surrogate = character >= 0xD800 && character <= 0xDFFF;
    const bool valid = character >= smallest && character <= 0x10FFFF && !surrogate;
    return valid ? size : 0;
}

}  // namespace

Decoded decode(std::string_view bytes) {
    Decoded result;
    result.characters.reserve(bytes.size());
    while (!bytes.empty()) {
        char32_t character = 0;
        std::size_t size = read_character(bytes, character);
        if (size == 0) {
            character = replacement;
            size = 1;
            ++result.replaced;
        }
        result.characters.push_back(character);
        bytes.remove_prefix(size);
    }
    return result;
}

std::string encode(std::u32string_view characters) {
    std::string result;
    result.reserve(characters.size());
    const auto put = [&result](char32_t bits) { result.push_back(static_cast<char>(static_cast<unsigned char>(bits))); };
    for (char32_t c : characters) {
        if (c > 0x10FFFF || (c >= 0xD800 && c <= 0xDFFF)) c = replacement;
        if (c < 0x80) {
            put(c);
        } else if (c < 0x800) {
            put(0xC0 | (c >> 6));
            put(0x80 | (c & 0x3F));
        } else if (c < 0x10000) {
            put(0xE0 | (c >> 12));
            put(0x80 | ((c >> 6) & 0x3F));
            put(0x80 | (c & 0x3F));
        } else {
            put(0xF0 | (c >> 18));
            put(0x80 | ((c >> 12) & 0x3F));
            put(0x80 | ((c >> 6) & 0x3F));
            put(0x80 | (c & 0x3F));
        }
    }
    return result;
}

std::size_t length(std::string_view bytes) {
    std::size_t count = 0;
    while (!bytes.empty()) {
        char32_t character = 0;
        bytes.remove_prefix(std::max<std::size_t>(read_character(bytes, character), 1));
        ++count;
    }
    return count;
}

std::string quoted(std::string_view value, std::size_t limit) {
    static const char digits[] = "0123456789abcdef";
    std::string result = "\"";
    std::size_t count = 0;
    while (!value.empty()) {
        if (count++ == limit) {
            result += "...";
            break;
        }
        char32_t character = 0;
        const std::size_t size = read_character(value, character);
        const bool control = character < 0x20 || (character >= 0x7F && character < 0xA0);
        if (size == 0 || control) {
            const auto byte = static_cast<unsigned char>(value[0]);
            result += {'\\', 'x', digits[byte >> 4], digits[byte & 15]};
            value.remove_prefix(1);
        } else {
            result += value.substr(0, size);
            value.remove_prefix(size);
        }
    }
    return result + '"';
}

std::optional<long long> whole_number(std::string_view value) {
    const bool negative = !value.empty() && value.front() == '-';
    if (negative) value.remove_prefix(1);
    if (value.empty()) return std::nullopt;
    // Counting downwards reaches the smallest number too, which has no positive counterpart.
    constexpr long long lowest = std::numeric_limits<long long>::min();
    long long result = 0;
    for (const char c : value) {
        if (c < '0' || c > '9') return std::nullopt;
        const int digit = c - '0';
        if (result < (lowest + digit) / 10) return std::nullopt;
        result = result * 10 - digit;
    }
    if (negative) return result;
    if (result == lowest) return std::nullopt;
    return -result;
}

std::string number(double value) {
    if (std::isnan(value)) return "nan";
    if (std::isinf(value)) return value < 0 ? "-inf" : "inf";
    std::string result;
    // Fewer than six digits would make 1e+01 of 10.
    for (int digits = 6; digits <= std::numeric_limits<double>::max_digits10; ++digits) {
        std::ostringstream out;
        out.imbue(std::locale::classic());
        out << std::setprecision(digits) << value;
        result = out.str();
        if (real_number(result) == value) break;
    }
    return result;
}

std::optional<double> real_number(std::string_view value) {
    if (value == "nan") return std::numeric_limits<double>::quiet_NaN();
    if (value == "inf") return std::numeric_limits<double>::infinity();
    if (value == "-inf") return -std::numeric_limits<double>::infinity();
    if (value.empty() || value.find_first_not_of("0123456789+-.eE") != std::string_view::npos) return std::nullopt;
    std::istringstream in{std::string(value)};
    in.imbue(std::locale::classic());
    double result = 0;
    if (!(in >> result) || in.peek() != std::istringstream::traits_type::eof()) return std::nullopt;
    return result;
}

std::string one_decimal(double value) {
    if (!(std::abs(value) < 1e17)) throw std::invalid_argument("this number cannot be written with one decimal place");
    const long long tenths = std::llround(value * 10);
    const long long size = std::abs(tenths);
    return (tenths < 0 ? "-" : "") + std::to_string(size / 10) + '.' + std::to_string(size % 10);
}

std::vector<std::string> split(std::string_view value, char separator) {
    std::vector<std::string> parts;
    for (;;) {
        const std::size_t end = value.find(separator);
        parts.emplace_back(value.substr(0, end));
        if (end == std::string_view::npos) return parts;
        value.remove_prefix(end + 1);
    }
}

std::string joined(const std::vector<std::string>& parts, std::string_view separator) {
    std::string result;
    for (const std::string& part : parts) {
        if (&part != &parts.front()) result += separator;
        result += part;
    }
    return result;
}

std::string counted(std::size_t amount, std::string_view thing) {
    std::string result = std::to_string(amount) + ' ';
    result += thing;
    if (amount != 1) result += 's';
    return result;
}

std::string wrapped(std::string_view prose, std::size_t width, std::size_t indentation) {
    std::istringstream words{std::string(prose)};
    std::string result;
    std::size_t used = 0;
    for (std::string word; words >> word;) {
        const std::size_t size = length(word);
        if (used != 0 && used + 1 + size <= width) {
            result += ' ' + word;
            used += 1 + size;
        } else {
            if (used != 0) result += '\n';
            result += std::string(indentation, ' ') + word;
            used = indentation + size;
        }
    }
    if (used != 0) result += '\n';
    return result;
}

std::string padded(std::string_view value, std::size_t width) {
    const std::size_t size = length(value);
    return std::string(value) + std::string(size < width ? width - size : 0, ' ');
}

}  // namespace patterns::text
