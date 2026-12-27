#pragma once

#include "base/budget.h"
#include "base/output.h"
#include "base/position.h"
#include "base/source.h"

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace jsteps {

// A distinct text of the program: a name, a property key or a string. Equal
// texts are the same object, `id` numbers them from 0 in order of appearance.
struct Text {
    std::uint32_t id;
    std::u16string units;

    std::string utf8() const;
};

class TextTable {
public:
    explicit TextTable(Budget& budget) : budget_(budget) {}

    const Text* add(std::u16string_view units);
    std::size_t size() const { return texts_.size(); }
    const Text& operator[](std::size_t id) const { return *texts_[id]; }

private:
    Budget& budget_;
    std::vector<std::unique_ptr<Text>> texts_;
    std::unordered_map<std::u16string_view, const Text*> known_;
};

enum class TokenKind : std::uint8_t { Keyword, Name, Number, String, Template, Punctuator, End };

// clang-format off
#define JSTEPS_PUNCTUATORS(X)                                                                      \
    X(LeftBrace, "{") X(RightBrace, "}") X(LeftParen, "(") X(RightParen, ")")                      \
    X(LeftBracket, "[") X(RightBracket, "]") X(Dot, ".") X(Ellipsis, "...") X(Semicolon, ";")      \
    X(Comma, ",") X(Less, "<") X(Greater, ">") X(LessEqual, "<=") X(GreaterEqual, ">=")            \
    X(Equal, "==") X(NotEqual, "!=") X(StrictEqual, "===") X(StrictNotEqual, "!==")                \
    X(Plus, "+") X(Minus, "-") X(Star, "*") X(Slash, "/") X(Percent, "%") X(StarStar, "**")        \
    X(PlusPlus, "++") X(MinusMinus, "--") X(ShiftLeft, "<<") X(ShiftRight, ">>")                   \
    X(ShiftRightUnsigned, ">>>") X(Ampersand, "&") X(Bar, "|") X(Caret, "^") X(Bang, "!")          \
    X(Tilde, "~") X(AndAnd, "&&") X(OrOr, "||") X(QuestionQuestion, "??") X(Question, "?")         \
    X(QuestionDot, "?.") X(Colon, ":") X(Assign, "=") X(PlusAssign, "+=") X(MinusAssign, "-=")     \
    X(StarAssign, "*=") X(SlashAssign, "/=") X(PercentAssign, "%=") X(StarStarAssign, "**=")       \
    X(ShiftLeftAssign, "<<=") X(ShiftRightAssign, ">>=") X(ShiftRightUnsignedAssign, ">>>=")       \
    X(AndAssign, "&=") X(OrAssign, "|=") X(XorAssign, "^=") X(AndAndAssign, "&&=")                 \
    X(OrOrAssign, "||=") X(QuestionQuestionAssign, "?" "?=") X(Arrow, "=>")

#define JSTEPS_KEYWORDS(X)                                                                         \
    X(Break, "break") X(Case, "case") X(Catch, "catch") X(Class, "class") X(Const, "const")        \
    X(Continue, "continue") X(Debugger, "debugger") X(Default, "default") X(Delete, "delete")      \
    X(Do, "do") X(Else, "else") X(Enum, "enum") X(Export, "export") X(Extends, "extends")          \
    X(False, "false") X(Finally, "finally") X(For, "for") X(Function, "function") X(If, "if")      \
    X(Implements, "implements") X(Import, "import") X(In, "in") X(InstanceOf, "instanceof")        \
    X(Interface, "interface") X(Let, "let") X(New, "new") X(Null, "null") X(Package, "package")    \
    X(Private, "private") X(Protected, "protected") X(Public, "public") X(Return, "return")        \
    X(Static, "static") X(Super, "super") X(Switch, "switch") X(This, "this") X(Throw, "throw")    \
    X(True, "true") X(Try, "try") X(TypeOf, "typeof") X(Var, "var") X(Void, "void")                \
    X(While, "while") X(With, "with") X(Yield, "yield")
// clang-format on

// What a punctuator, a keyword or a piece of a template literal is.
enum class Mark : std::uint8_t {
    None,
#define X(name, text) name,
    JSTEPS_PUNCTUATORS(X)
#undef X
#define X(name, text) Kw##name,
        JSTEPS_KEYWORDS(X)
#undef X
            TemplateWhole,   // `text`
    TemplateHead,            // `text${
    TemplateMiddle,          // }text${
    TemplateTail,            // }text`
};

// The spelling of a punctuator or keyword.
std::string_view spelling(Mark mark);

struct Token {
    TokenKind kind = TokenKind::End;
    Mark mark = Mark::None;
    bool afterLineEnd = false;  // a line end stands between this token and the one before
    std::uint32_t offset = 0;   // place in SourceText::text(), in bytes
    std::uint32_t length = 0;
    Position start;
    Position end;
    double number = 0;           // value of a number
    const Text* text = nullptr;  // name, value of a string or of a template part
    const Text* raw = nullptr;   // template part as written, line ends as LF
};

// The tokens of a whole program. If the text contains something that is no
// token, the list ends there and `problem` says why; the parser reports it when
// it gets that far, so that errors come out in the order of the text.
struct TokenList {
    std::vector<Token> tokens;  // the last one is always of kind End
    std::string problem;
    Position problemAt;
};

TokenList readTokens(const SourceText& source, TextTable& texts, Budget& budget);

const char* kindName(TokenKind kind);

// The formats of the command `tokens`, see docs/formats.md.
void printTokens(const SourceText& source, const TokenList& list, Output& out);
void printTokensAsJson(const SourceText& source, const TokenList& list, Output& out);

}  // namespace jsteps
