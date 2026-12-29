#include "console/input.hpp"

#include <algorithm>
#include <cerrno>
#include <cstring>

#include "core/number.hpp"
#include "core/utf8.hpp"

namespace algo {
namespace {

bool isSpace(char c) { return c == ' ' || (c >= '\t' && c <= '\r'); }

bool looksLikeNumber(const std::string& text) {
    std::int64_t ignored = 0;
    return parseNumber(text, ignored) != NumberState::NotANumber;
}

// Characters, not bytes: bytes that continue a character are left out.
std::size_t characterCount(const std::string& text, std::size_t from, std::size_t to) {
    return static_cast<std::size_t>(std::count_if(text.begin() + static_cast<std::ptrdiff_t>(from),
                                                  text.begin() + static_cast<std::ptrdiff_t>(to),
                                                  [](char c) { return (static_cast<unsigned char>(c) & 0xC0) != 0x80; }));
}

} // namespace

std::string amountOf(std::uint64_t count, const std::string& nouns) {
    return std::to_string(count) + " " + (count == 1 ? nouns.substr(0, nouns.size() - 1) : nouns);
}

std::string quoted(const std::string& text) {
    static const char* const digits = "0123456789ABCDEF";
    std::u32string characters;
    const bool valid = decodeUtf8(text, characters) == kUtf8Good;
    std::string result = "\"";
    std::size_t count = 0;
    const auto addByte = [&](unsigned char byte) { result += {'\\', 'x', digits[byte >> 4], digits[byte & 15]}; };
    if (valid) {
        for (const char32_t c : characters) {
            if (++count > 40) break;
            if (c < 0x20 || c == 0x7F) addByte(static_cast<unsigned char>(c));
            else if (c >= 0x80 && c < 0xA0) result += '?';
            else result += encodeUtf8(c);
        }
    } else {
        for (const char c : text) {
            if (++count > 40) break;
            if (c >= 0x20 && c < 0x7F) result += c;
            else addByte(static_cast<unsigned char>(c));
        }
    }
    return result + (count > 40 ? "...\"" : "\"");
}

Input::Input(std::vector<std::string> values) : fromCommandLine_(true), values_(std::move(values)) {}

Input::Input(std::FILE* file, std::string fileName, bool terminal, bool counted)
    : terminal_(terminal), counted_(counted), file_(file), fileName_(std::move(fileName)) {}

void Input::ask(const std::string& question) const {
    if (!terminal_) return;
    if (buffer_.find_first_not_of(" \t\r\n", at_) != std::string::npos) return; // typed ahead
    std::fprintf(stderr, "%s? ", question.c_str());
    std::fflush(stderr);
}

bool Input::fillBuffer() {
    if (ended_ || file_ == nullptr) return false;
    const bool begin = buffer_.empty();
    if (terminal_) {
        int c = 0;
        while ((c = std::getc(file_)) != EOF) {
            buffer_ += static_cast<char>(c);
            if (c == '\n') return true;
        }
    } else {
        std::vector<char> block(std::size_t{1} << 16);
        std::size_t count = 0;
        while ((count = std::fread(block.data(), 1, block.size(), file_)) > 0) buffer_.append(block.data(), count);
    }
    if (std::ferror(file_) != 0)
        throw FileError("cannot read " + (fileName_.empty() ? "standard input" : quoted(fileName_)) + ": " +
                        std::strerror(errno));
    ended_ = true;
    if (begin && buffer_.compare(0, 3, "\xEF\xBB\xBF") == 0) buffer_.erase(0, 3); // byte order mark
    return !buffer_.empty() && at_ < buffer_.size();
}

bool Input::skipSpace() {
    for (;;) {
        while (at_ < buffer_.size() && isSpace(buffer_[at_])) {
            if (buffer_[at_] == '\n') {
                ++line_;
                lineStart_ = at_ + 1;
            }
            ++at_;
        }
        if (at_ < buffer_.size()) return true;
        if (!fillBuffer()) return false;
    }
}

bool Input::nextWord() {
    if (fromCommandLine_) {
        if (nextValue_ == values_.size()) return false;
        word_ = values_[nextValue_++];
        return true;
    }
    if (!skipSpace()) return false;
    const std::size_t begin = at_;
    while (at_ < buffer_.size() && !isSpace(buffer_[at_])) ++at_;
    word_.assign(buffer_, begin, at_ - begin);
    wordLine_ = line_;
    wordBegin_ = begin;
    return true;
}

std::size_t Input::wordsLeft() const {
    if (fromCommandLine_) return values_.size() - nextValue_;
    std::size_t count = 0;
    bool inside = false;
    for (std::size_t i = at_; i < buffer_.size(); ++i) {
        const bool space = isSpace(buffer_[i]);
        if (!space && !inside) ++count;
        inside = !space;
    }
    return count;
}

void Input::fail(const std::string& message) const {
    if (fromCommandLine_) throw InputError("value " + std::to_string(nextValue_) + ": " + message);
    // Counted only now: doing it for each word would take quadratic time for one long line.
    failAt(wordLine_, characterCount(buffer_, lineStart_, wordBegin_) + 1, message);
}

void Input::failAt(std::size_t line, std::size_t column, const std::string& message) const {
    if (fromCommandLine_)
        throw InputError("value " + std::to_string(line) + ", character " + std::to_string(column) + ": " + message);
    throw InputError((fileName_.empty() ? "" : quoted(fileName_) + ", ") + "line " + std::to_string(line) + ", column " +
                     std::to_string(column) + ": " + message);
}

std::int64_t Input::parsed(const std::string& what, Limits limits) const {
    std::int64_t value = 0;
    switch (parseNumber(word_, value)) {
    case NumberState::NotANumber: fail(quoted(word_) + " is not a whole number (" + what + ")");
    case NumberState::OutOfRange: fail(quoted(word_) + " has more than 64 bits (" + what + ")");
    case NumberState::Good: break;
    }
    if (value < limits.smallest)
        fail(std::to_string(value) + " is too small (" + what + " must be at least " + std::to_string(limits.smallest) +
             ")");
    if (value > limits.largest)
        fail(std::to_string(value) + " is too large (" + what + " must be at most " + std::to_string(limits.largest) +
             ")");
    return value;
}

std::int64_t Input::number(const std::string& what, Limits limits) {
    ask(what);
    if (!nextWord()) throw InputError(what + " is missing");
    return parsed(what, limits);
}

Big Input::bigNumber(const std::string& what) {
    ask(what);
    if (!nextWord()) throw InputError(what + " is missing");
    Big value;
    if (!Big::parse(word_, value)) fail(quoted(word_) + " is not a whole number (" + what + ")");
    return value;
}

std::vector<std::int64_t> Input::list(const std::string& noun, Limits limits, std::size_t behind) {
    const std::int64_t announced = counted_ ? number("the number of " + noun, kNotNegative) : -1;
    return groups(announced, 1, noun, {limits}, behind);
}

std::vector<std::int64_t> Input::groups(std::int64_t announced, std::size_t width, const std::string& noun,
                                        const std::vector<Limits>& limits, std::size_t behind) {
    if (announced != 0) ask(announced < 0 ? noun + " (end with Ctrl+D)" : noun);
    const std::string name = (width == 1 ? "one of the " : "a number of the ") + noun;
    std::vector<std::int64_t> values;

    if (announced < 0 && terminal_) {
        // Only the end of the input tells how many there are; from then on it is like a file.
        while (fillBuffer()) {}
        terminal_ = false;
    }
    if (!fromCommandLine_ && !terminal_) skipSpace(); // the whole file is in the buffer now

    if (announced < 0) {
        const std::size_t left = wordsLeft();
        if (left < behind)
            throw InputError("after the " + noun + " " + amountOf(behind, "more values") + (behind == 1 ? " is" : " are") +
                             " expected");
        if ((left - behind) % width != 0)
            throw InputError("each of the " + noun + " needs " + std::to_string(width) + " numbers, but " +
                             std::to_string(left - behind) + (left - behind == 1 ? " was given" : " were given"));
        announced = static_cast<std::int64_t>((left - behind) / width);
    } else if (!terminal_) {
        // Nothing is reserved for an announced number: it is compared with what is really there.
        const std::size_t left = wordsLeft();
        const std::size_t found = left < behind ? 0 : left - behind;
        const std::uint64_t groupsFound = found / width;
        if (groupsFound != static_cast<std::uint64_t>(announced) || found % width != 0 || left < behind) {
            // A value that is no number at all is the better message.
            while (nextWord())
                if (!looksLikeNumber(word_)) fail(quoted(word_) + " is not a whole number");
            std::string message = amountOf(static_cast<std::uint64_t>(announced), noun) + " announced, ";
            if (width == 1) message += std::to_string(found) + " found";
            else message += "each with " + std::to_string(width) + " numbers, but " + amountOf(found, "numbers") + " found";
            if (behind > 0) message += ", with " + amountOf(behind, "more values") + " expected behind";
            throw InputError(message);
        }
    }
    if (!terminal_) values.reserve(static_cast<std::size_t>(announced) * width);
    for (std::int64_t i = 0; i < announced; ++i)
        for (std::size_t k = 0; k < width; ++k) {
            if (!nextWord())
                throw InputError(amountOf(static_cast<std::uint64_t>(announced), noun) + " announced, " +
                                 std::to_string(i) + " found");
            values.push_back(parsed(name, limits[k]));
        }
    return values;
}

bool Input::word(const std::string& question, std::string& result) {
    ask(question);
    if (!nextWord()) return false;
    result = word_;
    return true;
}

std::u32string Input::decoded(const std::string& text, std::size_t line) const {
    std::u32string result;
    const std::size_t place = decodeUtf8(text, result);
    if (place != kUtf8Good) failAt(line, characterCount(text, 0, place) + 1, "this is not valid UTF-8");
    return result;
}

std::vector<std::string> Input::lines(const std::string& question) {
    if (fromCommandLine_) {
        std::vector<std::string> rest(values_.begin() + static_cast<std::ptrdiff_t>(nextValue_), values_.end());
        nextValue_ = values_.size();
        return rest;
    }
    ask(question);
    while (fillBuffer()) {}
    std::vector<std::string> result;
    while (at_ < buffer_.size()) {
        std::size_t end = buffer_.find('\n', at_);
        if (end == std::string::npos) end = buffer_.size();
        std::size_t length = end - at_;
        if (length > 0 && buffer_[at_ + length - 1] == '\r') --length;
        result.push_back(buffer_.substr(at_, length));
        at_ = std::min(end + 1, buffer_.size());
    }
    return result;
}

std::pair<std::u32string, std::u32string> Input::twoTexts(bool lengths) {
    std::vector<std::string> texts;
    if (terminal_) {
        for (const char* question : {"the first text", "the second text"}) {
            ask(question);
            if (!fillBuffer()) throw InputError(std::string(question) + " is missing");
            const std::size_t end = buffer_.find('\n', at_);
            texts.push_back(buffer_.substr(at_, end == std::string::npos ? end : end - at_));
            at_ = end == std::string::npos ? buffer_.size() : end + 1;
        }
    } else {
        texts = lines("");
    }

    std::size_t first = 0;
    if (lengths && texts.size() == 3 && !fromCommandLine_) {
        // With the lengths in front: "7 6", then a text with 7 and one with 6 characters.
        std::vector<std::int64_t> numbers;
        std::string part;
        for (const char c : texts[0] + " ") {
            if (!isSpace(c)) {
                part += c;
                continue;
            }
            if (part.empty()) continue;
            std::int64_t value = 0;
            numbers.push_back(parseNumber(part, value) == NumberState::Good ? value : -1);
            part.clear();
        }
        if (numbers.size() == 2 && numbers[0] >= 0 && numbers[1] >= 0) {
            first = 1;
            for (std::size_t i = 0; i < 2; ++i) {
                const std::size_t size = decoded(texts[i + 1], i + 2).size();
                if (static_cast<std::uint64_t>(numbers[i]) != size)
                    throw InputError("the " + std::string(i == 0 ? "first" : "second") + " text has " +
                                     amountOf(size, "characters") + ", but " + std::to_string(numbers[i]) +
                                     (numbers[i] == 1 ? " was" : " were") + " announced");
            }
        }
    }
    if (texts.size() - first != 2)
        throw InputError("two texts are expected, " + std::to_string(texts.size()) +
                         (fromCommandLine_ ? " given" : texts.size() == 1 ? " line found" : " lines found"));
    return {decoded(texts[first], first + 1), decoded(texts[first + 1], first + 2)};
}

void Input::finish() {
    if (terminal_) {
        // Do not wait for more; but what was typed behind the last value is an error, too.
        if (buffer_.find_first_not_of(" \t\r\n", at_) == std::string::npos) return;
    }
    if (nextWord()) fail("unexpected text " + quoted(word_) + " after the last value");
}

} // namespace algo
