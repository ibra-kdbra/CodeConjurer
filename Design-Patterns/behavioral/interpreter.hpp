#pragma once

#include "common/lesson.hpp"

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

/// Interpreter: throws of dice such as "best 3 of 4d6 + 1", with one class for each rule of the notation. Nothing is
/// left to chance: a throw is evaluated to the exact number of ways that lead to each result.
namespace patterns::interpreter {

/// How many of the equally likely throws give each value: 1d2 + 1d2 is {2: 1, 3: 2, 4: 1}. Never empty.
using Ways = std::map<int, std::int64_t>;

/// Values lie between -largest_value and largest_value. Together with most_throws this keeps every sum that is
/// needed for a mean below 2^63, so that all results are exact.
constexpr int largest_value = 1'000'000;
constexpr std::int64_t most_throws = 1'000'000'000'000;
constexpr int most_sides = 100;
constexpr std::int64_t most_steps = 2'000'000;  // enough for each group of dice that most_throws allows
/// How many brackets and multiplications may stand inside each other. Each level needs a part of the stack.
constexpr int deepest = 100;

/// Role: context. What an evaluation needs besides the expression: the meaning of the names, and the amount of work
/// that is still allowed. The same expression can have another result in another context.
class Context {
public:
    /// Throws std::invalid_argument if the name has a meaning already.
    void define(const std::string& name, Ways ways);
    /// Null if the name has no meaning.
    const Ways* find(const std::string& name) const;
    /// Has to be called before each larger calculation. Throws std::length_error if there are too many steps in all.
    void work(std::int64_t steps);

private:
    std::map<std::string, Ways> names_;
    std::int64_t steps_left_ = most_steps;
};

/// Role: abstract expression.
class Expression {
public:
    virtual ~Expression() = default;
    /// Throws InputError with a position in the text for a name without a meaning and for a result beyond the limits.
    virtual Ways evaluate(Context& context) const = 0;
};

using ExpressionPtr = std::unique_ptr<const Expression>;

/// Role: terminal expression. "3" has one value in one way.
class Number : public Expression {
public:
    explicit Number(int value) : value_(value) {}
    Ways evaluate(Context&) const override { return {{value_, 1}}; }

private:
    int value_;
};

/// Role: terminal expression. "2d6" is the sum of two dice with the sides 1 to 6.
class Dice : public Expression {
public:
    /// Throws std::invalid_argument for less than one die and for less than 2 or more than 100 sides.
    Dice(int count, int sides, std::size_t position);
    Ways evaluate(Context& context) const override;

    int count() const { return count_; }
    int sides() const { return sides_; }

private:
    int count_;
    int sides_;
    std::size_t position_;
};

/// Role: terminal expression. Only the context knows what the name means. A name that stands twice in an expression is
/// thrown twice.
class Name : public Expression {
public:
    Name(std::string name, std::size_t position) : name_(std::move(name)), position_(position) {}
    Ways evaluate(Context& context) const override;

private:
    std::string name_;
    std::size_t position_;
};

/// Role: nonterminal expression. "best 3 of 4d6" and "worst 1 of 2d20" add up some of the dice only. The part is a
/// group of dice and not just any expression, because a sum does not tell from which dice it came.
class Selection : public Expression {
public:
    enum class Kind { best, worst };
    /// Throws std::invalid_argument unless at least one die and not more than all of them are kept.
    Selection(Kind kind, int kept, Dice dice, std::size_t position);
    Ways evaluate(Context& context) const override;

private:
    Kind kind_;
    int kept_;
    Dice dice_;
    std::size_t position_;
};

/// Role: nonterminal expression. "3 * (1d6 + 1)" throws once and multiplies the result.
class Multiple : public Expression {
public:
    Multiple(int factor, ExpressionPtr part, std::size_t position)
        : factor_(factor), part_(std::move(part)), position_(position) {}
    Ways evaluate(Context& context) const override;

private:
    int factor_;
    ExpressionPtr part_;
    std::size_t position_;
};

/// Role: nonterminal expression. "2d6 + 1d4 - 1" adds throws that do not influence each other. All parts belong to one
/// node, so that a long sum does not become a deep tree.
class Sum : public Expression {
public:
    struct Part {
        ExpressionPtr expression;
        bool subtracted;
        std::size_t position;
    };
    explicit Sum(std::vector<Part> parts) : parts_(std::move(parts)) {}
    Ways evaluate(Context& context) const override;

private:
    std::vector<Part> parts_;
};

/// Builds the tree. Throws InputError with the position (in characters, from 1) of the mistake.
///
///     sum       = multiple { ("+" | "-") multiple }
///     multiple  = number "*" multiple | single
///     single    = number | dice | name | selection | "(" sum ")"
///     selection = ("best" | "worst") number "of" dice
///     dice      = [ number ] "d" number            in one word: 2d6, d6
ExpressionPtr parse(const std::string& text);

/// True if parse() would read the text as a name, which excludes "best", "of" and "d6".
bool is_name(const std::string& text);

// --- What one wants to know about a result. ---

std::int64_t throws(const Ways& ways);
/// How many throws give the value `goal` or more.
std::int64_t reaching(const Ways& ways, int goal);

struct Fraction {
    std::int64_t above;
    std::int64_t below;  ///< positive
};
/// In lowest terms.
Fraction mean(const Ways& ways);
/// Exactly rounded, a half away from zero. For `above` up to 10^18 and `below` up to 10^12 in amount.
std::string decimal(Fraction fraction, int digits);

std::vector<Option> options();
void run(const Options& options, Console& console);

}  // namespace patterns::interpreter
