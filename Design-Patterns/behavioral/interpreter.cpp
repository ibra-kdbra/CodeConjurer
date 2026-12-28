#include "interpreter.hpp"

#include "common/errors.hpp"
#include "common/text.hpp"
#include "common/trace.hpp"

#include <algorithm>
#include <cstdlib>
#include <numeric>
#include <optional>
#include <ostream>
#include <stdexcept>
#include <utility>

namespace patterns::interpreter {

namespace {

InputError error_at(std::size_t position, const std::string& what) {
    return InputError("position " + std::to_string(position) + ": " + what);
}

/// Adds the position to what a calculation or a constructor finds wrong.
template <class Action>
auto at(std::size_t position, Action action) {
    try {
        return action();
    } catch (const std::logic_error& error) {
        throw error_at(position, error.what());
    }
}

int checked_value(std::int64_t value) {
    if (value < -largest_value || value > largest_value) {
        throw std::length_error("a value would not lie between -" + std::to_string(largest_value) + " and " +
                                std::to_string(largest_value));
    }
    return static_cast<int>(value);
}

/// Both factors are at most most_throws.
std::int64_t checked_product(std::int64_t throws, std::int64_t more) {
    if (throws > most_throws / more) {
        throw std::length_error("more than " + std::to_string(most_throws) + " different throws are too many to count");
    }
    return throws * more;
}

/// The sum or the difference of two results that do not influence each other: every way goes with every other way.
Ways combined(const Ways& left, const Ways& right, bool subtracted, Context& context) {
    checked_product(throws(left), throws(right));
    context.work(static_cast<std::int64_t>(left.size()) * static_cast<std::int64_t>(right.size()));
    Ways result;
    for (const auto& [one, ways_of_one] : left) {
        for (const auto& [other, ways_of_other] : right) {
            result[checked_value(subtracted ? one - other : one + other)] += ways_of_one * ways_of_other;
        }
    }
    return result;
}

/// In how many ways `chosen` of `all` things can be taken.
std::int64_t choices(int all, int chosen) {
    std::int64_t result = 1;
    chosen = std::min(chosen, all - chosen);
    for (int i = 0; i < chosen; ++i) result = result * (all - i) / (i + 1);
    return result;
}

}  // namespace

void Context::define(const std::string& name, Ways ways) {
    if (!names_.emplace(name, std::move(ways)).second) {
        throw std::invalid_argument("the name " + text::quoted(name) + " has a meaning already");
    }
}

const Ways* Context::find(const std::string& name) const {
    const auto found = names_.find(name);
    return found == names_.end() ? nullptr : &found->second;
}

void Context::work(std::int64_t steps) {
    if (steps > steps_left_) {
        throw std::length_error("the calculation needs more than " + std::to_string(most_steps) + " steps");
    }
    steps_left_ -= steps;
}

Dice::Dice(int count, int sides, std::size_t position) : count_(count), sides_(sides), position_(position) {
    if (count < 1) throw std::invalid_argument("at least one die has to be thrown");
    if (sides < 2 || sides > most_sides) {
        throw std::invalid_argument("dice have 2 to " + std::to_string(most_sides) + " sides, not " +
                                    std::to_string(sides));
    }
}

Ways Dice::evaluate(Context& context) const {
    trace::say(count_, "d", sides_, " adds up its dice");
    Ways one;
    for (int side = 1; side <= sides_; ++side) one[side] = 1;
    return at(position_, [&] {
        Ways all = one;
        for (int die = 1; die < count_; ++die) all = combined(all, one, false, context);
        return all;
    });
}

Ways Name::evaluate(Context& context) const {
    trace::say("the name ", name_, " asks the context for its meaning");
    const Ways* const ways = context.find(name_);
    if (ways == nullptr) throw error_at(position_, "the name " + text::quoted(name_) + " has no meaning");
    at(position_, [&] { context.work(static_cast<std::int64_t>(ways->size())); });
    return *ways;
}

Selection::Selection(Kind kind, int kept, Dice dice, std::size_t position)
    : kind_(kind), kept_(kept), dice_(dice), position_(position) {
    if (kept < 1 || kept > dice.count()) {
        throw std::invalid_argument(std::to_string(kept) + " of " + std::to_string(dice.count()) +
                                    " dice cannot be kept");
    }
}

Ways Selection::evaluate(Context& context) const {
    const int count = dice_.count();
    const int sides = dice_.sides();
    trace::say(kind_ == Kind::best ? "best " : "worst ", kept_, " looks at each side of ", count, "d", sides);
    at(position_, [&] {
        std::int64_t throws = 1;
        for (int die = 0; die < count; ++die) throws = checked_product(throws, sides);
        context.work(std::int64_t{sides} * (count + 1) * (count + 2) / 2 * (kept_ * sides + 1));
    });

    // The sides are handed out one after the other, beginning with the one that counts first. sums[n][s] is the number
    // of ways in which n dice have got their side and the kept ones among them add up to s. The first dice are the
    // kept ones, so it is enough to know how many there were.
    using Table = std::vector<std::vector<std::int64_t>>;
    const Table empty(static_cast<std::size_t>(count) + 1,
                      std::vector<std::int64_t>(static_cast<std::size_t>(kept_ * sides) + 1));
    Table sums = empty;
    sums[0][0] = 1;
    for (int turn = 1; turn <= sides; ++turn) {
        const int side = kind_ == Kind::best ? sides + 1 - turn : turn;
        Table next = empty;
        for (int before = 0; before <= count; ++before) {
            const int left = count - before;
            for (int now = turn == sides ? left : 0; now <= left; ++now) {  // the last side takes what is left
                const auto more = static_cast<std::size_t>(side * std::min(now, std::max(0, kept_ - before)));
                const std::int64_t ways = choices(left, now);
                const std::vector<std::int64_t>& from = sums[static_cast<std::size_t>(before)];
                std::vector<std::int64_t>& to = next[static_cast<std::size_t>(before + now)];
                for (std::size_t sum = 0; sum + more < from.size(); ++sum) to[sum + more] += from[sum] * ways;
            }
        }
        sums = std::move(next);
    }

    Ways result;
    for (int sum = kept_; sum <= kept_ * sides; ++sum) result[sum] = sums.back()[static_cast<std::size_t>(sum)];
    return result;
}

Ways Multiple::evaluate(Context& context) const {
    const trace::Step step("a multiplication by ", factor_, " asks for the throw behind it");
    const Ways once = part_->evaluate(context);
    return at(position_, [&] {
        context.work(static_cast<std::int64_t>(once.size()));
        Ways result;
        for (const auto& [value, ways] : once) result[checked_value(std::int64_t{factor_} * value)] += ways;
        return result;
    });
}

Ways Sum::evaluate(Context& context) const {
    const trace::Step step("a sum asks its ", parts_.size(), " parts");
    Ways total = {{0, 1}};
    for (const Part& part : parts_) {
        const Ways ways = part.expression->evaluate(context);
        total = at(part.position, [&] { return combined(total, ways, part.subtracted, context); });
    }
    return total;
}

namespace {

bool is_digit(char c) { return c >= '0' && c <= '9'; }
bool is_letter(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; }
bool is_space(char c) { return c == ' ' || (c >= '\t' && c <= '\r'); }

bool all_digits(const std::string& word) { return !word.empty() && std::all_of(word.begin(), word.end(), is_digit); }

/// The two numbers of "2d6" as text, or nothing if the word has another form. "d6" is "1d6".
std::optional<std::pair<std::string, std::string>> split_dice(const std::string& word) {
    const std::size_t d = word.find_first_of("dD");
    if (d == std::string::npos) return std::nullopt;
    const std::string count = d == 0 ? "1" : word.substr(0, d);
    const std::string sides = word.substr(d + 1);
    if (!all_digits(count) || !all_digits(sides)) return std::nullopt;
    return std::pair(count, sides);
}

/// One function for each rule of the grammar. Each of them begins at the current word and leaves the one behind its
/// rule as the current word.
class Parser {
public:
    explicit Parser(const std::string& text) : text_(text) { advance(); }

    ExpressionPtr whole() {
        ExpressionPtr result = sum();
        if (!word_.empty()) fail(text::quoted(word_) + " does not fit here");
        return result;
    }

private:
    ExpressionPtr sum() {
        std::vector<Sum::Part> parts;
        bool subtracted = false;
        while (true) {
            const std::size_t position = position_;
            parts.push_back({multiple(), subtracted, position});
            if (word_ != "+" && word_ != "-") break;
            subtracted = word_ == "-";
            advance();
        }
        if (parts.size() == 1) return std::move(parts.front().expression);
        return std::make_unique<Sum>(std::move(parts));
    }

    ExpressionPtr multiple() {
        if (!all_digits(word_)) {
            ExpressionPtr result = single();
            if (word_ == "*") fail("only a whole number can stand in front of *, as in 3 * (1d6 + 1)");
            return result;
        }
        const std::size_t position = position_;
        const int value = number();
        if (word_ != "*") return std::make_unique<Number>(value);
        advance();
        return deeper([&] { return std::make_unique<Multiple>(value, multiple(), position); });
    }

    ExpressionPtr single() {
        const std::size_t position = position_;
        if (word_ == "(") {
            advance();
            ExpressionPtr result = deeper([this] { return sum(); });
            if (word_.empty()) fail("the bracket from position " + std::to_string(position) + " is not closed");
            if (word_ != ")") fail(text::quoted(word_) + " does not fit here");
            advance();
            return result;
        }
        if (word_ == "best" || word_ == "worst") {
            const auto kind = word_ == "best" ? Selection::Kind::best : Selection::Kind::worst;
            advance();
            const int kept = number();
            if (word_ != "of") fail("the word \"of\" is missing here");
            advance();
            const Dice thrown = dice();
            return at(position, [&] { return std::make_unique<Selection>(kind, kept, thrown, position); });
        }
        if (split_dice(word_)) return std::make_unique<Dice>(dice());
        if (word_.empty() || word_ == "of" || !(is_letter(word_[0]) || is_digit(word_[0]))) {
            fail("a number, dice, a name, best, worst or \"(\" is missing here");
        }
        if (is_digit(word_[0])) fail(text::quoted(word_) + " is neither a number nor dice such as 2d6");
        auto result = std::make_unique<Name>(word_, position);
        advance();
        return result;
    }

    Dice dice() {
        const auto numbers = split_dice(word_);
        if (!numbers) fail("dice such as 4d6 are missing here");
        const Dice result =
            at(position_, [&] { return Dice(value_of(numbers->first), value_of(numbers->second), position_); });
        advance();
        return result;
    }

    int number() {
        if (!all_digits(word_)) fail("a whole number is missing here");
        const int result = value_of(word_);
        advance();
        return result;
    }

    int value_of(const std::string& digits) const {
        const auto value = text::whole_number(digits);
        if (!value || *value > largest_value) {
            fail(text::quoted(digits) + " is too large; numbers go up to " + std::to_string(largest_value));
        }
        return static_cast<int>(*value);
    }

    template <class Rule>
    ExpressionPtr deeper(Rule rule) {
        if (++depth_ > deepest) fail("more than " + std::to_string(deepest) + " levels inside each other");
        ExpressionPtr result = rule();
        --depth_;
        return result;
    }

    /// Goes to the next word or sign; at the end of the text the word is empty.
    void advance() {
        while (end_ < text_.size() && is_space(text_[end_])) ++end_;
        const std::size_t begin = end_;
        position_ = begin + 1;  // a byte is a character here, because nothing but ASCII gets further than this
        const auto belongs_to_word = [this] { return is_letter(text_[end_]) || is_digit(text_[end_]); };
        while (end_ < text_.size() && belongs_to_word()) ++end_;
        if (end_ == begin && begin < text_.size()) {
            if (std::string("+-*()").find(text_[begin]) == std::string::npos) {
                const std::u32string characters = text::decode(text_.substr(begin, 4)).characters;
                fail("unknown character " + text::quoted(text::encode(characters.substr(0, 1))));
            }
            ++end_;
        }
        word_ = text_.substr(begin, end_ - begin);
    }

    [[noreturn]] void fail(const std::string& what) const { throw error_at(position_, what); }

    const std::string& text_;
    std::string word_;
    std::size_t position_ = 1;  // of the word
    std::size_t end_ = 0;       // of the word, in bytes from 0
    int depth_ = 0;
};

}  // namespace

ExpressionPtr parse(const std::string& text) { return Parser(text).whole(); }

bool is_name(const std::string& text) {
    if (text.empty() || !is_letter(text[0]) || split_dice(text)) return false;
    if (text == "best" || text == "worst" || text == "of") return false;
    return std::all_of(text.begin(), text.end(), [](char c) { return is_letter(c) || is_digit(c); });
}

std::int64_t throws(const Ways& ways) {
    std::int64_t result = 0;
    for (const auto& entry : ways) result += entry.second;
    return result;
}

std::int64_t reaching(const Ways& ways, int goal) {
    std::int64_t result = 0;
    for (auto entry = ways.lower_bound(goal); entry != ways.end(); ++entry) result += entry->second;
    return result;
}

Fraction mean(const Ways& ways) {
    std::int64_t sum = 0;
    for (const auto& [value, count] : ways) sum += value * count;
    const std::int64_t all = throws(ways);
    const std::int64_t common = std::gcd(sum, all);
    return {sum / common, all / common};
}

std::string decimal(Fraction fraction, int digits) {
    std::int64_t unit = 1;
    for (int i = 0; i < digits; ++i) unit *= 10;
    const std::int64_t amount = std::abs(fraction.above);
    // The remainder is smaller than 10^12, so there is room for some digits.
    const std::int64_t rest = (amount % fraction.below * unit + fraction.below / 2) / fraction.below;
    const std::int64_t whole = amount / fraction.below + rest / unit;
    const std::string behind = std::to_string(unit + rest % unit).substr(1);  // with zeros in front
    const bool negative = fraction.above < 0 && (whole != 0 || rest % unit != 0);
    return (negative ? "-" : "") + std::to_string(whole) + (digits > 0 ? "." + behind : "");
}

std::vector<Option> options() {
    return {Option::text("throw", "TEXT",
                         "numbers, dice (2d6), names, best 3 of 4d6, worst 1 of 2d20, + and -, 3 * (1d6 + 1); without "
                         "this option the throws of --let are shown, and without both an example")
                .repeated(),
            Option::text("let", "NAME=TEXT", "gives a throw a name, which can be used by --let and --throw after it")
                .repeated(),
            Option::number("at-least", "also show the chance of this value or a higher one",
                           {-largest_value, largest_value}),
            Option::flag("list", "also show the chance of each value")};
}

namespace {

/// Role: client. Builds the tree and evaluates it.
Ways evaluated(const std::string& text, Context& context) {
    try {
        return parse(text)->evaluate(context);
    } catch (const InputError& error) {
        throw InputError("in " + text::quoted(text) + ", " + error.what());
    }
}

struct Question {
    std::string text;
    std::optional<int> goal;
};

std::string chance(std::int64_t ways, std::int64_t all) { return decimal({ways * 100, all}, 2) + " %"; }

std::string right(const std::string& word, std::size_t width) {
    return std::string(width - std::min(width, word.size()), ' ') + word;
}

void print(const Question& question, const Ways& ways, bool list, std::ostream& out) {
    std::string title = question.text;
    std::replace_if(title.begin(), title.end(), is_space, ' ');
    const std::string lowest = std::to_string(ways.begin()->first);
    const std::string highest = std::to_string(ways.rbegin()->first);
    const Fraction average = mean(ways);
    out << title << "\n  lowest " << lowest << ", highest " << highest << ", mean ";
    if (average.below == 1) {
        out << average.above << '\n';
    } else {
        out << decimal(average, 4) << " (" << average.above << '/' << average.below << ")\n";
    }
    const std::int64_t all = throws(ways);
    if (question.goal) {
        const std::int64_t good = reaching(ways, *question.goal);
        out << "  at least " << *question.goal << ": " << good << " of " << all << ", " << chance(good, all) << '\n';
    }
    if (!list) return;
    const std::size_t value_width = std::max(lowest.size(), highest.size());
    const std::size_t count_width = std::to_string(all).size();
    for (const auto& [value, count] : ways) {
        out << "  " << right(std::to_string(value), value_width) << "  " << right(std::to_string(count), count_width)
            << " of " << all << "  " << right(chance(count, all), 8) << '\n';
    }
}

}  // namespace

void run(const Options& options, Console& console) {
    std::optional<int> goal;
    if (options.given("at-least")) goal = static_cast<int>(options.number("at-least"));

    Context context;
    std::vector<Question> questions;
    for (const std::string& definition : options.all("let")) {
        const std::size_t equals = definition.find('=');
        const std::string name = definition.substr(0, equals);
        if (equals == std::string::npos || !is_name(name)) {
            throw UsageError("option --let: " + text::quoted(definition) +
                             " is not of the form NAME=TEXT with a name of letters and digits");
        }
        if (context.find(name) != nullptr) throw UsageError("option --let: " + text::quoted(name) + " is given twice");
        context.define(name, evaluated(definition.substr(equals + 1), context));
        questions.push_back({name, goal});
    }
    if (options.given("throw")) {
        questions.clear();
        for (const std::string& text : options.all("throw")) questions.push_back({text, goal});
    } else if (questions.empty()) {
        // The last question is how often a hero is better than a normal person.
        context.define("hero", evaluated("best 3 of 4d6", context));
        questions = {{"3d6", goal.value_or(12)}, {"hero", goal.value_or(12)}, {"hero - 3d6", goal.value_or(1)}};
        console.out << "hero = best 3 of 4d6\n";
    }

    std::vector<Ways> results;  // all of them before the first one is printed, because one may be wrong
    for (const Question& question : questions) results.push_back(evaluated(question.text, context));
    for (std::size_t i = 0; i < results.size(); ++i) {
        print(questions[i], results[i], options.given("list"), console.out);
    }
}

}  // namespace patterns::interpreter
