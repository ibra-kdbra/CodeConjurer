#include "json_reader.h"

#include <cstdlib>

namespace abidump::test {
namespace {

class Reader {
public:
    explicit Reader(std::string_view text) : text_(text) {}

    Json document() {
        Json value = read_value(0);
        skip_space();
        if (at_ != text_.size()) fail("something stands behind the document");
        return value;
    }

private:
    [[noreturn]] void fail(const std::string& what) const {
        throw std::runtime_error("not valid JSON at byte " + std::to_string(at_) + ": " + what);
    }
    char peek() const { return at_ < text_.size() ? text_[at_] : '\0'; }
    char next() {
        if (at_ >= text_.size()) fail("unexpected end");
        return text_[at_++];
    }
    void skip_space() {
        while (peek() == ' ' || peek() == '\n' || peek() == '\r' || peek() == '\t') ++at_;
    }
    void expect(std::string_view word) {
        if (text_.substr(at_, word.size()) != word) fail("expected " + std::string(word));
        at_ += word.size();
    }

    Json read_value(int depth) {
        if (depth > 100) fail("too deep");
        skip_space();
        Json value;
        switch (peek()) {
            case '{': {
                value.kind = Json::Kind::object;
                ++at_;
                skip_space();
                if (peek() == '}') return ++at_, value;
                for (;;) {
                    skip_space();
                    std::string name = read_text();
                    if (value.has(name)) fail("the name " + name + " stands twice in an object");
                    skip_space();
                    if (next() != ':') fail("expected a colon");
                    value.members.emplace_back(std::move(name), read_value(depth + 1));
                    skip_space();
                    const char c = next();
                    if (c == '}') return value;
                    if (c != ',') fail("expected a comma or a closing brace");
                }
            }
            case '[': {
                value.kind = Json::Kind::array;
                ++at_;
                skip_space();
                if (peek() == ']') return ++at_, value;
                for (;;) {
                    value.items.push_back(read_value(depth + 1));
                    skip_space();
                    const char c = next();
                    if (c == ']') return value;
                    if (c != ',') fail("expected a comma or a closing bracket");
                }
            }
            case '"':
                value.kind = Json::Kind::text;
                value.text = read_text();
                return value;
            case 't': expect("true"); value.kind = Json::Kind::boolean; value.boolean = true; return value;
            case 'f': expect("false"); value.kind = Json::Kind::boolean; return value;
            case 'n': expect("null"); return value;
            default: return read_number();
        }
    }

    Json read_number() {
        const std::size_t start = at_;
        const auto digits = [&] {
            const std::size_t first = at_;
            while (peek() >= '0' && peek() <= '9') ++at_;
            if (at_ == first) fail("expected a digit");
            return at_ - first;
        };
        if (peek() == '-') ++at_;
        const bool zero = peek() == '0';
        if (digits() > 1 && zero) fail("a number begins with 0");
        if (peek() == '.') ++at_, digits();
        if (peek() == 'e' || peek() == 'E') {
            ++at_;
            if (peek() == '+' || peek() == '-') ++at_;
            digits();
        }
        Json value;
        value.kind = Json::Kind::number;
        value.number = std::strtod(std::string(text_.substr(start, at_ - start)).c_str(), nullptr);
        return value;
    }

    unsigned read_hex() {
        unsigned value = 0;
        for (int i = 0; i < 4; ++i) {
            const char c = next();
            const std::size_t digit = std::string_view("0123456789abcdef").find(static_cast<char>(c >= 'A' && c <= 'F' ? c + 32 : c));
            if (digit == std::string_view::npos) fail("expected a hexadecimal digit");
            value = value * 16 + static_cast<unsigned>(digit);
        }
        return value;
    }

    void append(std::string& to, unsigned code) const {
        if (code >= 0xd800 && code < 0xe000) fail("a lone surrogate");
        if (code < 0x80) {
            to += static_cast<char>(code);
        } else if (code < 0x800) {
            to += static_cast<char>(0xc0 | code >> 6);
            to += static_cast<char>(0x80 | (code & 0x3f));
        } else {
            to += static_cast<char>(0xe0 | code >> 12);
            to += static_cast<char>(0x80 | (code >> 6 & 0x3f));
            to += static_cast<char>(0x80 | (code & 0x3f));
        }
    }

    /// Bytes above 127 must form valid UTF-8 without detours.
    void copy_character(std::string& to) {
        const unsigned char first = static_cast<unsigned char>(next());
        to += static_cast<char>(first);
        if (first < 0x80) return;
        const int more = first >= 0xc2 && first < 0xe0 ? 1 : first >= 0xe0 && first < 0xf0 ? 2 : first >= 0xf0 && first < 0xf5 ? 3 : -1;
        if (more < 0) fail("not UTF-8");
        unsigned code = first & (0x3fu >> more);
        for (int i = 0; i < more; ++i) {
            const unsigned char c = static_cast<unsigned char>(next());
            if ((c & 0xc0) != 0x80) fail("not UTF-8");
            code = code << 6 | (c & 0x3f);
            to += static_cast<char>(c);
        }
        const unsigned least[] = {0, 0x80, 0x800, 0x10000};
        if (code < least[more] || code > 0x10ffff || (code >= 0xd800 && code < 0xe000)) fail("not UTF-8");
    }

    std::string read_text() {
        if (next() != '"') fail("expected a string");
        std::string value;
        for (;;) {
            const char c = peek();
            if (static_cast<unsigned char>(c) < 0x20) fail("a control character in a string");
            if (c != '"' && c != '\\') {
                copy_character(value);
                continue;
            }
            ++at_;
            if (c == '"') return value;
            const char escape = next();
            const std::size_t simple = std::string_view("\"\\/bfnrt").find(escape);
            if (simple != std::string_view::npos) {
                value += "\"\\/\b\f\n\r\t"[simple];
            } else if (escape == 'u') {
                append(value, read_hex());  // the program never needs pairs of surrogates
            } else {
                fail("an unknown escape");
            }
        }
    }

    std::string_view text_;
    std::size_t at_ = 0;
};

}  // namespace

Json Json::parse(std::string_view text) { return Reader(text).document(); }

const Json& Json::operator[](std::string_view name) const {
    for (const auto& member : members) {
        if (member.first == name) return member.second;
    }
    throw std::runtime_error("the JSON object has no member " + std::string(name));
}

bool Json::has(std::string_view name) const {
    for (const auto& member : members) {
        if (member.first == name) return true;
    }
    return false;
}

}  // namespace abidump::test
