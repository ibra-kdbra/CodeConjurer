#include "support/json.h"

#include "values/text.h"

#include <stdexcept>

namespace testing_support {

namespace {

class Reader {
public:
    explicit Reader(std::string_view text) : text_(text) {}

    Json whole() {
        if (!calltrace::isValidUtf8(text_)) fail("not UTF-8");
        Json result = value(0);
        space();
        if (position_ != text_.size()) fail("something follows");
        return result;
    }

private:
    [[noreturn]] void fail(const std::string& reason) const {
        throw std::runtime_error("JSON, position " + std::to_string(position_) + ": " + reason);
    }
    char peek() const { return position_ < text_.size() ? text_[position_] : '\0'; }
    char next() {
        if (position_ >= text_.size()) fail("unexpected end");
        return text_[position_++];
    }
    void expect(char wanted) {
        if (next() != wanted) fail(std::string("missing ") + wanted);
    }
    void space() {
        while (peek() == ' ' || peek() == '\t' || peek() == '\n' || peek() == '\r') ++position_;
    }
    bool digit() const { return peek() >= '0' && peek() <= '9'; }

    Json value(int depth) {
        if (depth > 500) fail("too deep");
        space();
        Json result;
        switch (peek()) {
            case '{': {
                result.kind = Json::Kind::Object;
                ++position_;
                space();
                if (peek() == '}') {
                    ++position_;
                    return result;
                }
                for (;;) {
                    space();
                    const std::string name = string();
                    space();
                    expect(':');
                    if (!result.members.emplace(name, value(depth + 1)).second) fail("the name " + name + " twice");
                    space();
                    if (peek() != ',') break;
                    ++position_;
                }
                expect('}');
                return result;
            }
            case '[': {
                result.kind = Json::Kind::Array;
                ++position_;
                space();
                if (peek() == ']') {
                    ++position_;
                    return result;
                }
                for (;;) {
                    result.elements.push_back(value(depth + 1));
                    space();
                    if (peek() != ',') break;
                    ++position_;
                }
                expect(']');
                return result;
            }
            case '"':
                result.kind = Json::Kind::String;
                result.text = string();
                return result;
            case 't': return word("true", Json::Kind::True);
            case 'f': return word("false", Json::Kind::False);
            case 'n': return word("null", Json::Kind::Null);
            default: return number();
        }
    }

    Json word(std::string_view wanted, Json::Kind kind) {
        for (const char c : wanted) expect(c);
        Json result;
        result.kind = kind;
        return result;
    }

    Json number() {
        const std::size_t start = position_;
        const auto digits = [this] {
            if (!digit()) fail("a digit is missing");
            while (digit()) ++position_;
        };
        if (peek() == '-') ++position_;
        if (peek() == '0') ++position_;
        else digits();
        if (peek() == '.') {
            ++position_;
            digits();
        }
        if (peek() == 'e' || peek() == 'E') {
            ++position_;
            if (peek() == '+' || peek() == '-') ++position_;
            digits();
        }
        Json result;
        result.kind = Json::Kind::Number;
        result.text = std::string(text_.substr(start, position_ - start));
        return result;
    }

    unsigned hexFour() {
        unsigned code = 0;
        for (int i = 0; i < 4; ++i) {
            const char c = next();
            const std::size_t digit = std::string_view("0123456789abcdef").find(c >= 'A' && c <= 'F' ? char(c + 32) : c);
            if (digit == std::string_view::npos) fail("not a hexadecimal digit");
            code = code * 16 + static_cast<unsigned>(digit);
        }
        return code;
    }

    std::string string() {
        expect('"');
        std::string out;
        for (;;) {
            const char c = next();
            if (c == '"') return out;
            if (static_cast<unsigned char>(c) < 0x20) fail("a control character");
            if (c != '\\') {
                out += c;
                continue;
            }
            switch (const char escape = next()) {
                case '"':
                case '\\':
                case '/': out += escape; break;
                case 'b': out += '\b'; break;
                case 'f': out += '\f'; break;
                case 'n': out += '\n'; break;
                case 'r': out += '\r'; break;
                case 't': out += '\t'; break;
                case 'u': {
                    unsigned code = hexFour();
                    if (code >= 0xdc00 && code < 0xe000) fail("half of a pair");
                    if (code >= 0xd800 && code < 0xdc00) {
                        expect('\\');
                        expect('u');
                        const unsigned second = hexFour();
                        if (second < 0xdc00 || second >= 0xe000) fail("half of a pair");
                        code = 0x10000 + ((code - 0xd800) << 10) + (second - 0xdc00);
                    }
                    calltrace::appendUtf8(out, code);
                    break;
                }
                default: fail("unknown escape");
            }
        }
    }

    std::string_view text_;
    std::size_t position_ = 0;
};

}  // namespace

const Json& Json::operator[](const std::string& name) const {
    static const Json none;
    const auto found = members.find(name);
    return found == members.end() ? none : found->second;
}

Json parseJson(std::string_view text) { return Reader(text).whole(); }

}  // namespace testing_support
