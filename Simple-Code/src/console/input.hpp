// Input: the values of a problem, one after the other. They come from the command line, from
// a file or from standard input. If somebody sits at a terminal, a question is shown for each part.
#pragma once

#include <cstdint>
#include <cstdio>
#include <limits>
#include <string>
#include <utility>
#include <vector>

#include "console/errors.hpp"
#include "core/big.hpp"

namespace algo {

// Text for a message: shortened, and without anything that could confuse a terminal.
std::string quoted(const std::string& text);
// "1 edge", "5 edges"; `nouns` is the plural.
std::string amountOf(std::uint64_t count, const std::string& nouns);

struct Limits {
    std::int64_t smallest = std::numeric_limits<std::int64_t>::min();
    std::int64_t largest = std::numeric_limits<std::int64_t>::max();
};
constexpr Limits kNotNegative{0, std::numeric_limits<std::int64_t>::max()};

class Input {
public:
    // Values of the command line; a list has no number of elements in front.
    explicit Input(std::vector<std::string> values);
    // A file or standard input. fileName is empty for standard input.
    Input(std::FILE* file, std::string fileName, bool terminal, bool counted);

    bool fromCommandLine() const { return fromCommandLine_; }
    // Does a list have its number of elements in front?
    bool counted() const { return counted_; }

    // `what` names the value in questions and messages: "the amount".
    std::int64_t number(const std::string& what, Limits limits = {});
    Big bigNumber(const std::string& what);

    // A list, with its number of elements in front if counted(). `noun` is a plural: "numbers".
    // Exactly `behind` values must follow it.
    std::vector<std::int64_t> list(const std::string& noun, Limits limits = {}, std::size_t behind = 0);

    // `announced` groups of `width` numbers. If announced is negative, the groups go on until only
    // `behind` values are left.
    std::vector<std::int64_t> groups(std::int64_t announced, std::size_t width, const std::string& noun,
                                     const std::vector<Limits>& limits, std::size_t behind = 0);

    // The next value as text, for problems with their own notation; false at the end.
    bool word(const std::string& question, std::string& result);

    // Two texts: two lines. With `lengths`, two numbers may stand in a line of their own before them.
    std::pair<std::u32string, std::u32string> twoTexts(bool lengths);

    // All lines that are left (for the command line: all values).
    std::vector<std::string> lines(const std::string& question);

    // There must be nothing left.
    void finish();

    // An error at the value that was read last.
    [[noreturn]] void fail(const std::string& message) const;
    // An error at a line (from 1) and column (from 1) of the lines from lines().
    [[noreturn]] void failAt(std::size_t line, std::size_t column, const std::string& message) const;

private:
    bool nextWord();              // moves word_ on; false at the end
    bool fillBuffer();            // reads more from the file; false at the end
    bool skipSpace();             // to the next value; false at the end
    std::size_t wordsLeft() const; // without a terminal only
    void ask(const std::string& question) const;
    std::u32string decoded(const std::string& text, std::size_t line) const;
    std::int64_t parsed(const std::string& what, Limits limits) const;

    bool fromCommandLine_ = false;
    bool terminal_ = false;
    bool counted_ = false;

    std::vector<std::string> values_; // command line
    std::size_t nextValue_ = 0;

    std::FILE* file_ = nullptr;
    std::string fileName_;
    std::string buffer_;
    bool ended_ = false;
    std::size_t at_ = 0;        // next character in buffer_
    std::size_t line_ = 1;      // line of at_
    std::size_t lineStart_ = 0; // where this line begins

    std::string word_;
    std::size_t wordLine_ = 0;
    std::size_t wordBegin_ = 0; // in buffer_
};

} // namespace algo
