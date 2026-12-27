#include "base/fault.h"
#include "base/numbers.h"
#include "base/unicode.h"
#include "syntax/token.h"

#include <array>

namespace jsteps {

std::string Text::utf8() const { return toUtf8(units); }

const Text* TextTable::add(std::u16string_view units) {
    if (const auto found = known_.find(units); found != known_.end()) {
        return found->second;
    }
    constexpr std::size_t kEntry = 64;  // about what the table needs for a text
    budget_.take(sizeof(Text) + kEntry + units.size() * sizeof(char16_t));
    texts_.push_back(std::make_unique<Text>(Text{static_cast<std::uint32_t>(texts_.size()), std::u16string(units)}));
    const Text* text = texts_.back().get();
    known_.emplace(text->units, text);
    return text;
}

std::string_view spelling(Mark mark) {
    static constexpr std::string_view kSpellings[] = {
        "",
#define X(name, text) text,
        JSTEPS_PUNCTUATORS(X) JSTEPS_KEYWORDS(X)
#undef X
            "template",
        "template", "template", "template"};
    return kSpellings[static_cast<std::size_t>(mark)];
}

const char* kindName(TokenKind kind) {
    switch (kind) {
        case TokenKind::Keyword: return "keyword";
        case TokenKind::Name: return "name";
        case TokenKind::Number: return "number";
        case TokenKind::String: return "string";
        case TokenKind::Template: return "template";
        case TokenKind::Punctuator: return "punctuator";
        case TokenKind::End: return "end";
    }
    return "";
}

namespace {

const std::unordered_map<std::string_view, Mark>& keywords() {
    static const std::unordered_map<std::string_view, Mark> table = {
#define X(name, text) {text, Mark::Kw##name},
        JSTEPS_KEYWORDS(X)
#undef X
    };
    return table;
}

// For each first character the punctuators that begin with it, longest first.
const std::array<std::vector<Mark>, 128>& punctuators() {
    static const std::array<std::vector<Mark>, 128> table = [] {
        std::array<std::vector<Mark>, 128> result;
        for (std::size_t length = 4; length > 0; --length) {
#define X(name, text)                                                                   \
    if (sizeof(text) - 1 == length) {                                                   \
        result[static_cast<unsigned char>(text[0])].push_back(Mark::name);              \
    }
            JSTEPS_PUNCTUATORS(X)
#undef X
        }
        return result;
    }();
    return table;
}

class Lexer {
public:
    Lexer(const SourceText& source, TextTable& texts, Budget& budget)
        : text_(source.text()), texts_(texts), budget_(budget) {}

    TokenList run() {
        TokenList list;
        try {
            skipFirstLineComment();
            for (;;) {
                Token token = next();
                budget_.append(list.tokens, token);
                if (token.kind == TokenKind::End) {
                    return list;
                }
            }
        } catch (const SyntaxFault& fault) {
            list.problem = fault.what();
            list.problemAt = fault.at();
            Token end;
            end.offset = static_cast<std::uint32_t>(at_);
            end.start = end.end = fault.at();
            end.afterLineEnd = true;
            list.tokens.push_back(end);
            return list;
        }
    }

private:
    static constexpr char32_t kEnd = 0xFFFFFFFF;

    // The code point `ahead` bytes further on. Only used with ASCII before it.
    char32_t peek(std::size_t ahead = 0) const {
        if (at_ + ahead >= text_.size()) {
            return kEnd;
        }
        const unsigned char first = static_cast<unsigned char>(text_[at_ + ahead]);
        if (first < 0x80) {
            return first;
        }
        char32_t c = 0;
        if (decodeUtf8(text_, at_ + ahead, c) == 0) {
            throw SyntaxFault("the text is not valid UTF-8",
                              {here_.line, here_.column + static_cast<std::uint32_t>(ahead)});
        }
        return c;
    }

    // Moves over one code point and keeps count of line and column.
    char32_t take() {
        const char32_t c = peek();
        if (c == kEnd) {
            return c;
        }
        at_ += c < 0x80 ? 1 : c < 0x800 ? 2 : c < 0x10000 ? 3 : 4;
        if (c == '\r' && at_ < text_.size() && text_[at_] == '\n') {
            ++here_.column;  // counted with the line feed that follows
        } else if (isLineEnd(c)) {
            ++here_.line;
            here_.column = 1;
        } else {
            ++here_.column;
        }
        return c;
    }

    void take(std::size_t count) {
        while (count-- > 0) {
            take();
        }
    }

    void skipFirstLineComment() {
        if (text_.substr(0, 2) == "#!") {
            while (peek() != kEnd && !isLineEnd(peek())) {
                take();
            }
        }
    }

    // White space and comments. Returns true if a line end was among them.
    bool skipBetween() {
        bool lineEnd = false;
        for (;;) {
            const char32_t c = peek();
            if (c == kEnd) {
                return lineEnd;
            }
            if (isLineEnd(c)) {
                lineEnd = true;
                take();
            } else if (isBlank(c)) {
                take();
            } else if (c == '/' && peek(1) == '/') {
                while (peek() != kEnd && !isLineEnd(peek())) {
                    take();
                }
            } else if (c == '/' && peek(1) == '*') {
                const Position start = here_;
                take(2);
                while (!(peek() == '*' && peek(1) == '/')) {
                    if (peek() == kEnd) {
                        throw SyntaxFault("this comment is never closed", start);
                    }
                    lineEnd = lineEnd || isLineEnd(peek());
                    take();
                }
                take(2);
            } else {
                return lineEnd;
            }
        }
    }

    Token next() {
        Token token;
        token.afterLineEnd = skipBetween();
        token.offset = static_cast<std::uint32_t>(at_);
        token.start = here_;
        const char32_t c = peek();
        if (c == kEnd) {
            token.kind = TokenKind::End;
        } else if (isNameStart(c)) {
            readName(token);
        } else if (isDigit(c) || (c == '.' && isDigit(peek(1)))) {
            readNumber(token);
        } else if (c == '"' || c == '\'') {
            readString(token);
        } else if (c == '`' || (c == '}' && !braces_.empty() && braces_.back())) {
            readTemplate(token);
        } else {
            readPunctuator(token);
        }
        token.length = static_cast<std::uint32_t>(at_ - token.offset);
        token.end = here_;
        return token;
    }

    void readName(Token& token) {
        std::u16string units;
        while (peek() != kEnd && isNamePart(peek())) {
            appendUtf16(units, take());
        }
        if (peek() == '\\') {
            throw SyntaxFault("escapes in names are not supported", here_);
        }
        const std::string_view written = text_.substr(token.offset, at_ - token.offset);
        const auto keyword = keywords().find(written);
        if (keyword != keywords().end()) {
            token.kind = TokenKind::Keyword;
            token.mark = keyword->second;
        } else {
            token.kind = TokenKind::Name;
            token.text = texts_.add(units);
        }
    }

    // Collects digits without their separators.
    void readDigits(std::string& digits, unsigned radix) {
        for (;;) {
            if (peek() == '_') {
                const bool between = at_ > 0 && digitValue(static_cast<unsigned char>(text_[at_ - 1])) < radix &&
                                     peek(1) != kEnd && digitValue(peek(1)) < radix;
                if (!between || digits.empty()) {
                    throw SyntaxFault("a separator has to stand between two digits", here_);
                }
                take();
            } else if (peek() != kEnd && digitValue(peek()) < radix) {
                digits += static_cast<char>(take());
            } else {
                return;
            }
        }
    }

    void readNumber(Token& token) {
        token.kind = TokenKind::Number;
        std::string digits;
        const char32_t mark = peek() == '0' && peek(1) != kEnd ? (peek(1) | 0x20) : 0;
        const unsigned radix = mark == 'x' ? 16 : mark == 'o' ? 8 : mark == 'b' ? 2 : 10;
        if (radix != 10) {
            take(2);
            readDigits(digits, radix);
            if (digits.empty()) {
                throw SyntaxFault("digits are missing in this number", token.start);
            }
            token.number = readWhole(digits, radix);
        } else {
            if (peek() == '0' && (isDigit(peek(1)) || peek(1) == '_')) {
                throw SyntaxFault("a number cannot start with an additional zero", token.start);
            }
            readDigits(digits, 10);
            if (peek() == '.') {
                digits += static_cast<char>(take());
                std::string fraction;
                readDigits(fraction, 10);
                digits += fraction;
            }
            if (peek() == 'e' || peek() == 'E') {
                digits += static_cast<char>(take());
                if (peek() == '+' || peek() == '-') {
                    digits += static_cast<char>(take());
                }
                std::string exponent;
                readDigits(exponent, 10);
                if (exponent.empty()) {
                    throw SyntaxFault("the exponent of this number has no digits", token.start);
                }
                digits += exponent;
            }
            token.number = readDecimal(digits);
        }
        const char32_t c = peek();
        if (c == 'n') {
            throw SyntaxFault("BigInt is not supported", token.start);
        }
        if (c != kEnd && (isNamePart(c) || c == '\\')) {
            throw SyntaxFault("a letter or digit cannot follow directly after a number", here_);
        }
    }

    char32_t readHex(std::size_t count, Position start) {
        char32_t value = 0;
        for (std::size_t i = 0; i < count; ++i) {
            const char32_t c = peek();
            if (c == kEnd || digitValue(c) >= 16) {
                throw SyntaxFault("this escape needs " + std::to_string(count) + " hexadecimal digits", start);
            }
            value = value * 16 + digitValue(take());
        }
        return value;
    }

    // Reads an escape sequence. `here_` is at the backslash.
    void readEscape(std::u16string& units) {
        const Position start = here_;
        take();
        const char32_t c = take();
        switch (c) {
            case kEnd: return;  // the caller reports the missing end
            case 'n': units += u'\n'; return;
            case 't': units += u'\t'; return;
            case 'r': units += u'\r'; return;
            case 'b': units += u'\b'; return;
            case 'f': units += u'\f'; return;
            case 'v': units += u'\v'; return;
            case 'x': appendUtf16(units, readHex(2, start)); return;
            case 'u': break;
            case '\r':
                if (peek() == '\n') {
                    take();
                }
                return;
            default:
                if (c == '0' && !isDigit(peek())) {
                    units += u'\0';
                } else if (isDigit(c)) {
                    throw SyntaxFault("octal escapes are not allowed", start);
                } else if (!isLineEnd(c)) {
                    appendUtf16(units, c);
                }
                return;
        }
        if (peek() != '{') {
            units += static_cast<char16_t>(readHex(4, start));
            return;
        }
        take();
        char32_t value = 0;
        std::size_t count = 0;
        for (; peek() != kEnd && digitValue(peek()) < 16; ++count) {
            value = value * 16 + digitValue(take());
            if (value > 0x10FFFF) {
                throw SyntaxFault("there is no such code point", start);
            }
        }
        if (count == 0 || peek() != '}') {
            throw SyntaxFault("this escape has to look like \\u{1F600}", start);
        }
        take();
        appendUtf16(units, value);
    }

    void readString(Token& token) {
        token.kind = TokenKind::String;
        const char32_t quote = take();
        std::u16string units;
        for (;;) {
            const char32_t c = peek();
            if (c == quote) {
                take();
                break;
            }
            if (c == kEnd || c == '\n' || c == '\r') {
                throw SyntaxFault("this string is never closed", token.start);
            }
            if (c == '\\') {
                readEscape(units);
            } else {
                appendUtf16(units, take());
            }
        }
        token.text = texts_.add(units);
    }

    void readTemplate(Token& token) {
        token.kind = TokenKind::Template;
        const bool head = take() == '`';
        if (!head) {
            braces_.pop_back();
        }
        std::u16string units;
        std::u16string raw;
        for (;;) {
            const char32_t c = peek();
            if (c == kEnd) {
                throw SyntaxFault("this template is never closed", token.start);
            }
            if (c == '`') {
                take();
                token.mark = head ? Mark::TemplateWhole : Mark::TemplateTail;
                break;
            }
            if (c == '$' && peek(1) == '{') {
                take(2);
                braces_.push_back(true);
                token.mark = head ? Mark::TemplateHead : Mark::TemplateMiddle;
                break;
            }
            if (c == '\\') {
                const std::size_t from = at_;
                readEscape(units);
                appendRaw(raw, text_.substr(from, at_ - from));
            } else if (c == '\r') {
                // Line ends of the file count as LF whatever they are.
                take();
                if (peek() == '\n') {
                    take();
                }
                units += u'\n';
                raw += u'\n';
            } else {
                appendUtf16(units, c);
                appendUtf16(raw, c);
                take();
            }
        }
        token.text = texts_.add(units);
        token.raw = texts_.add(raw);
    }

    static void appendRaw(std::u16string& raw, std::string_view bytes) {
        for (const char16_t unit : toUtf16(bytes)) {
            if (unit == u'\n' && !raw.empty() && raw.back() == u'\r') {
                raw.back() = u'\n';
            } else {
                raw += unit;
            }
        }
        if (!raw.empty() && raw.back() == u'\r') {
            raw.back() = u'\n';
        }
    }

    void readPunctuator(Token& token) {
        const char32_t c = peek();
        if (c < 128) {
            for (const Mark mark : punctuators()[c]) {
                const std::string_view text = spelling(mark);
                if (text_.substr(at_, text.size()) != text) {
                    continue;
                }
                if (mark == Mark::QuestionDot && isDigit(peek(2))) {
                    continue;  // a ? .5 : b
                }
                if (mark == Mark::LeftBrace) {
                    braces_.push_back(false);
                } else if (mark == Mark::RightBrace && !braces_.empty()) {
                    braces_.pop_back();
                }
                token.kind = TokenKind::Punctuator;
                token.mark = mark;
                at_ += text.size();
                here_.column += static_cast<std::uint32_t>(text.size());
                return;
            }
        }
        if (c == '#' && isNameStart(peek(1))) {
            throw SyntaxFault("private names are not supported", here_);
        }
        if (c == '\\') {
            throw SyntaxFault("escapes in names are not supported", here_);
        }
        std::string shown;
        if (c > 0x20 && c < 0x7F) {
            shown = std::string("'") + static_cast<char>(c) + "'";
        } else {
            static constexpr char kHex[] = "0123456789ABCDEF";
            shown = "U+";
            for (int shift = 12; shift >= 0; shift -= 4) {
                shown += kHex[(c >> shift) & 15];
            }
        }
        throw SyntaxFault("unexpected character " + shown, here_);
    }

    std::string_view text_;
    TextTable& texts_;
    Budget& budget_;
    std::size_t at_ = 0;
    Position here_{1, 1};
    std::vector<bool> braces_;  // open braces; true for ${ of a template
};

}  // namespace

TokenList readTokens(const SourceText& source, TextTable& texts, Budget& budget) {
    return Lexer(source, texts, budget).run();
}

}  // namespace jsteps
