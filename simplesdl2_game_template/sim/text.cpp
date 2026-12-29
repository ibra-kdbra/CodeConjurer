#include "muster/text.hpp"

#include <charconv>
#include <cmath>

#include "grid.hpp"

namespace muster {
namespace {

constexpr std::size_t longestLine = 4096;
constexpr int mostLines = 1'000'000;

bool isSpace(char c) { return c == ' ' || c == '\t' || c == '\r'; }

}  // namespace

std::optional<double> readNumber(std::string_view text) {
    double value = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (error != std::errc{} || end != text.data() + text.size() || !std::isfinite(value)) return std::nullopt;
    return value;
}

std::optional<int> readInteger(std::string_view text, int smallest, int largest) {
    int value = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (error != std::errc{} || end != text.data() + text.size() || value < smallest || value > largest) return std::nullopt;
    return value;
}

std::string writeCoordinate(double value, double start) {
    char text[64];
    for (int digits = 0;; ++digits) {
        const auto [end, error] = std::to_chars(text, text + sizeof text, value, std::chars_format::fixed, digits);
        const std::string_view written(text, static_cast<std::size_t>(end - text));
        if (error != std::errc{} || digits == 10 || snap(start + *readNumber(written)) == snap(start + value)) return std::string(written);
    }
}

FileError errorAt(const std::string& file, int line, const std::string& message) {
    return FileError(file + ":" + std::to_string(line) + ": " + message);
}

void readLines(std::istream& in, const std::string& file, const std::function<void(int, const std::vector<std::string>&)>& take) {
    std::string line;
    int number = 0;
    const auto finish = [&] {
        std::vector<std::string> words;
        std::string word;
        for (const char c : line) {
            if (c == '#') break;
            if (!isSpace(c)) {
                word += c;
            } else if (!word.empty()) {
                words.push_back(std::move(word));
                word.clear();
            }
        }
        if (!word.empty()) words.push_back(std::move(word));
        if (!words.empty()) take(number, words);
        line.clear();
    };
    bool open = false;
    for (int c = in.get(); c != std::istream::traits_type::eof(); c = in.get()) {
        if (!open) {
            open = true;
            if (++number > mostLines) throw errorAt(file, number, "too many lines");
        }
        if (c == '\n') {
            finish();
            open = false;
        } else {
            if (line.size() == longestLine) throw errorAt(file, number, "the line is too long");
            line += static_cast<char>(c);
        }
    }
    if (in.bad()) throw FileError(file + ": reading failed");
    if (open) finish();
}

}  // namespace muster
