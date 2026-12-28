// The filter of the command line: a regular expression, or plain text, that is searched for in names.
#pragma once

#include <cstdint>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>

namespace abidump {

/// The expression is wrong. The text says why and at which character.
class PatternError : public std::runtime_error {
public:
    explicit PatternError(const std::string& what) : std::runtime_error(what) {}
};

/// An expression in the syntax of ECMAScript as the C++ standard uses it: `.`, `[a-z]`, `[^a-z]`, `[[:digit:]]`,
/// `( )`, `(?: )`, `(?= )`, `(?! )`, `|`, `*`, `+`, `?`, `{n,m}`, `^`, `$`, `\b`, `\B`, `\d`, `\s`, `\w` and their opposites,
/// `\xHH`, `\uHHHH`, `\cX`, `\0` and references `\1`. Letters are compared by their code; without case only `A` to `Z` are
/// the same as `a` to `z`.
///
/// Neither a long name nor a long or deeply nested expression can exhaust the stack, because nothing calls itself for
/// each character or bracket. The time is proportional to the length of the name, except for expressions with
/// references or look-ahead: their work has a limit.
class NamePattern {
public:
    enum class Syntax { regular_expression, plain_text };
    enum class Result { no, yes, gave_up };

    /// Matches everything.
    NamePattern();
    /// Throws PatternError.
    NamePattern(std::string_view text, Syntax syntax, bool ignore_case);
    NamePattern(NamePattern&&) noexcept;
    NamePattern& operator=(NamePattern&&) noexcept;
    ~NamePattern();

    /// Whether the pattern occurs anywhere in `name`. `gave_up` is only possible with references and look-ahead.
    Result search(std::string_view name) const;

    bool matches_everything() const { return kind_ == Kind::everything; }

private:
    enum class Kind { everything, text, program };
    struct Program;

    bool find_text(std::string_view name) const;

    Kind kind_ = Kind::everything;
    bool ignore_case_ = false;
    std::string text_;
    std::unique_ptr<Program> program_;  // also holds the working memory, so that a search does not allocate
};

}  // namespace abidump
