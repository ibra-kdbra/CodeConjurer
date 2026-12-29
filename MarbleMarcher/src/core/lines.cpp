#include "core/lines.hpp"

#include <cerrno>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>

namespace marble {

std::string_view trimmedText(std::string_view text) {
    constexpr std::string_view blanks = " \t\r";
    const std::size_t first = text.find_first_not_of(blanks);
    if (first == std::string_view::npos) {
        return {};
    }
    return text.substr(first, text.find_last_not_of(blanks) - first + 1);
}

std::vector<std::string_view> textLines(std::string_view text) {
    std::vector<std::string_view> lines;
    while (!text.empty()) {
        const std::size_t end = text.find('\n');
        std::string_view line = text.substr(0, end);
        if (!line.empty() && line.back() == '\r') {
            line.remove_suffix(1);
        }
        lines.push_back(line);
        if (end == std::string_view::npos) {
            break;
        }
        text.remove_prefix(end + 1);
    }
    return lines;
}

std::optional<KeyLine> readKeyLine(std::string_view line, int number) {
    const std::string_view text = trimmedText(line);
    if (text.empty() || text.front() == '#') {
        return std::nullopt;
    }
    for (const char c : text) {
        if (static_cast<unsigned char>(c) < 32 && c != '\t') {
            throw TextError(number, "unprintable character");
        }
    }
    const std::size_t equals = text.find('=');
    if (equals == std::string_view::npos) {
        throw TextError(number, "expected 'key = value'");
    }
    const std::string_view key = trimmedText(text.substr(0, equals));
    if (key.empty() || key.find_first_of(" \t") != std::string_view::npos) {
        throw TextError(number, "expected one word before '='");
    }
    return KeyLine{number, std::string(key), std::string(trimmedText(text.substr(equals + 1)))};
}

std::optional<double> readReal(std::string_view text) {
    if (!text.empty() && text.front() == '+') {
        text.remove_prefix(1);
        if (!text.empty() && text.front() == '-') return std::nullopt;
    }
    double value = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (error != std::errc() || end != text.data() + text.size() || !std::isfinite(value)) {
        return std::nullopt;
    }
    return value;
}

std::optional<std::int64_t> readWhole(std::string_view text) {
    std::int64_t value = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (error != std::errc() || end != text.data() + text.size()) {
        return std::nullopt;
    }
    return value;
}

std::vector<double> readReals(std::string_view text, int line) {
    std::vector<double> values;
    text = trimmedText(text);
    while (!text.empty()) {
        const std::size_t end = text.find_first_of(" \t");
        const std::string_view word = text.substr(0, end);
        const std::optional<double> value = readReal(word);
        if (!value) {
            throw TextError(line, "'" + std::string(word) + "' is not a finite number");
        }
        values.push_back(*value);
        text = end == std::string_view::npos ? std::string_view{} : trimmedText(text.substr(end));
    }
    return values;
}

std::string writeReal(double value) {
    char buffer[40];
    const auto [end, error] = std::to_chars(buffer, buffer + sizeof buffer, value);
    return error == std::errc() ? std::string(buffer, end) : std::string("0");
}

std::string checkSum(std::string_view text) {
    std::uint64_t hash = 0xcbf29ce484222325u;
    for (const char c : text) {
        hash = (hash ^ static_cast<unsigned char>(c)) * 0x100000001b3u;
    }
    std::string digits(16, '0');
    for (std::size_t i = digits.size(); i-- > 0; hash >>= 4) {
        digits[i] = "0123456789abcdef"[hash & 15];
    }
    return digits;
}

std::string readWholeFile(const std::string& path, std::size_t limit) {
    const auto close = [](std::FILE* file) { std::fclose(file); };
    const std::unique_ptr<std::FILE, decltype(close)> file(std::fopen(path.c_str(), "rb"), close);
    if (!file) {
        throw TextError(0, "cannot open '" + path + "': " + std::strerror(errno));
    }
    std::string text;
    char block[16384];
    while (const std::size_t got = std::fread(block, 1, sizeof block, file.get())) {
        if (text.size() + got > limit) {
            throw TextError(0, "'" + path + "' is larger than " + std::to_string(limit) + " bytes");
        }
        text.append(block, got);
    }
    if (std::ferror(file.get())) {
        throw TextError(0, "cannot read '" + path + "': " + std::strerror(errno));
    }
    return text;
}

}  // namespace marble
