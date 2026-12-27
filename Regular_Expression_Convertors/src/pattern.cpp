#include "regauto/pattern.hpp"

#include <algorithm>
#include <limits>
#include <map>
#include <optional>
#include <utility>

#include "regauto/error.hpp"
#include "regauto/unicode.hpp"

namespace regauto {
namespace {

using Kind = Pattern::Kind;
using Node = Pattern::Node;

constexpr std::uint32_t none = Pattern::none;
constexpr std::string_view special_symbols = "|*+?{}()[].\\^$-";

bool is_special(char32_t symbol) {
    return symbol == epsilon_letter ||
           (symbol < 0x80 && special_symbols.find(static_cast<char>(symbol)) != std::string_view::npos);
}

bool is_digit(char32_t symbol) { return symbol >= U'0' && symbol <= U'9'; }

std::optional<char32_t> hex_value(char32_t symbol) {
    if (is_digit(symbol)) return symbol - U'0';
    if (symbol >= U'a' && symbol <= U'f') return symbol - U'a' + 10;
    if (symbol >= U'A' && symbol <= U'F') return symbol - U'A' + 10;
    return std::nullopt;
}

// Sizes that do not fit are all the same: too large.
constexpr std::size_t huge = std::numeric_limits<std::size_t>::max();
std::size_t plus(std::size_t a, std::size_t b) { return a > huge - b ? huge : a + b; }
std::size_t times(std::size_t a, std::size_t b) { return b != 0 && a > huge / b ? huge : a * b; }

SymbolSet digits() { return SymbolSet({{U'0', U'9'}}); }
SymbolSet word_symbols() { return SymbolSet({{U'0', U'9'}, {U'A', U'Z'}, {U'a', U'z'}, {U'_', U'_'}}); }
SymbolSet white_space() { return SymbolSet({{U'\t', U'\r'}, {U' ', U' '}}); }

std::string shown(char32_t symbol) { return quote_word(std::u32string_view(&symbol, 1)); }

/// Reads symbols, escapes and the inside of character classes. This is what an expression and the description of an
/// alphabet have in common.
class Reader {
public:
    Reader(std::string_view text, Syntax syntax, const SymbolSet& alphabet)
        : text_(decode_utf8(text)), syntax_(syntax), alphabet_(alphabet) {}

    bool at_end() const { return at_ == text_.size(); }
    std::size_t length() const { return text_.size(); }

    [[noreturn]] void fail(ErrorKind kind, std::size_t index, const std::string& message, std::string hint = {}) const {
        const std::size_t byte = encode_utf8(std::u32string_view(text_).substr(0, index)).size();
        throw Error(kind, message, Error::Position{index + 1, byte}, std::move(hint));
    }

    /// Members up to the closing bracket, or up to the end of the text if there is no bracket to close.
    /// `opening` is the index of the bracket.
    SymbolSet read_members(std::optional<std::size_t> opening) {
        const auto finished = [&] {
            if (at_end()) {
                if (opening) fail(ErrorKind::unclosed_class, *opening, "character class is never closed");
                return true;
            }
            return opening && text_[at_] == U']';
        };
        const std::size_t begin = at_;
        std::vector<SymbolRange> members;
        while (!finished()) {
            const Member low = read_member(opening.has_value(), at_ == begin);
            if (at_end() || text_[at_] != U'-' || at_ + 1 == text_.size() || (opening && text_[at_ + 1] == U']')) {
                members.insert(members.end(), low.set.ranges().begin(), low.set.ranges().end());
                continue;
            }
            if (!low.single) fail(ErrorKind::bad_range, low.index, "a range cannot start with a class escape");
            ++at_;
            const Member high = read_member(opening.has_value(), true);
            if (!high.single) fail(ErrorKind::bad_range, high.index, "a range cannot end with a class escape");
            if (*high.single < *low.single)
                fail(ErrorKind::reversed_range, low.index,
                     "range in the wrong order: " + shown(*low.single) + " comes after " + shown(*high.single));
            const SymbolSet range({{*low.single, *high.single}});
            if (!alphabet_.contains(range))
                fail(ErrorKind::outside_alphabet, low.index, "the range contains symbols outside the alphabet");
            members.insert(members.end(), range.ranges().begin(), range.ranges().end());
        }
        return SymbolSet(std::move(members));
    }

protected:
    struct Escape {
        SymbolSet set;
        std::optional<char32_t> single; // nothing for \d and its relatives
    };

    /// Reads what follows a backslash; at_ is on the backslash.
    Escape read_escape() {
        const std::size_t start = at_++;
        if (at_end())
            fail(ErrorKind::trailing_backslash, start, "backslash at the end",
                 R"(write \\ for a backslash as a symbol)");
        const char32_t symbol = text_[at_++];
        switch (symbol) {
        case U'n': return one(U'\n', start);
        case U't': return one(U'\t', start);
        case U'r': return one(U'\r', start);
        case U'f': return one(U'\f', start);
        case U'v': return one(U'\v', start);
        case U'x':
        case U'u': return one(read_hexadecimal(symbol, start), start);
        default: break;
        }
        if (syntax_ == Syntax::standard) {
            switch (symbol) {
            case U'd': return {alphabet_ & digits(), std::nullopt};
            case U'D': return {alphabet_ - digits(), std::nullopt};
            case U'w': return {alphabet_ & word_symbols(), std::nullopt};
            case U'W': return {alphabet_ - word_symbols(), std::nullopt};
            case U's': return {alphabet_ & white_space(), std::nullopt};
            case U'S': return {alphabet_ - white_space(), std::nullopt};
            default: break;
            }
        }
        // In textbook notation everything but letters and digits has to be escaped, so every such escape is valid.
        if (is_special(symbol) || (syntax_ == Syntax::textbook && !is_letter_or_digit(symbol)))
            return one(symbol, start);
        fail(ErrorKind::unknown_escape, start, "unknown escape \\" + escape_symbol(symbol),
             is_printable(symbol) ? "a symbol without a special meaning is written without the backslash" : "");
    }

    void require_in_alphabet(char32_t symbol, std::size_t index) const {
        if (!alphabet_.contains(symbol))
            fail(ErrorKind::outside_alphabet, index, "the symbol " + shown(symbol) + " is not in the alphabet");
    }

    std::u32string text_;
    std::size_t at_ = 0;
    Syntax syntax_;
    const SymbolSet& alphabet_;

private:
    struct Member {
        SymbolSet set;
        std::optional<char32_t> single;
        std::size_t index;
    };

    Escape one(char32_t symbol, std::size_t index) const {
        require_in_alphabet(symbol, index);
        return {SymbolSet(symbol), symbol};
    }

    /// One symbol or class escape. `hyphen_allowed` is set where a plain `-` cannot be mistaken for a range.
    Member read_member(bool in_brackets, bool hyphen_allowed) {
        const std::size_t index = at_;
        if (at_end()) fail(ErrorKind::unclosed_class, index, "character class is never closed");
        const char32_t symbol = text_[at_];
        if (symbol == U'\\') {
            Escape escape = read_escape();
            return {std::move(escape.set), escape.single, index};
        }
        if (in_brackets && symbol == U'[')
            fail(ErrorKind::needs_escape, index, "\"[\" inside a character class", R"(write \[ to include the bracket)");
        const bool last = at_ + 1 == text_.size() || (in_brackets && text_[at_ + 1] == U']');
        if (symbol == U'-' && !hyphen_allowed && !last)
            fail(ErrorKind::needs_escape, index, "\"-\" between other members of a character class",
                 R"(write \- to include the hyphen, or put it first or last)");
        ++at_;
        require_in_alphabet(symbol, index);
        return {SymbolSet(symbol), symbol, index};
    }

    /// \xHH or \u{H...}; at_ is behind the letter.
    char32_t read_hexadecimal(char32_t letter, std::size_t start) {
        char32_t value = 0;
        std::size_t count = 0;
        const auto digit = [&] {
            const std::optional<char32_t> hex = at_end() ? std::nullopt : hex_value(text_[at_]);
            if (!hex) return false;
            value = std::min<char32_t>(value * 16 + *hex, 0x110000); // larger values are all equally wrong
            ++at_;
            ++count;
            return true;
        };
        if (letter == U'x') {
            if (!digit() || !digit())
                fail(ErrorKind::bad_code_point, start, R"(\x needs exactly two hexadecimal digits)",
                     R"(\x41 or \u{41} is the letter A)");
            return value;
        }
        const bool opened = !at_end() && text_[at_] == U'{';
        if (opened) ++at_;
        while (opened && digit()) {}
        if (!opened || count == 0 || at_end() || text_[at_] != U'}')
            fail(ErrorKind::bad_code_point, start, R"(\u needs a hexadecimal number in braces)", R"(\u{3B1} is α)");
        ++at_;
        if (value > 0x10FFFF || (value >= 0xD800 && value <= 0xDFFF))
            fail(ErrorKind::bad_code_point, start, "this number does not belong to a Unicode character",
                 "the range is 0 to 10FFFF without D800 to DFFF");
        return value;
    }
};

/// Turns an expression into the array of nodes. Open groups are kept on a stack of our own, so that the depth of
/// nesting is only bounded by the length of the text.
class Parser : private Reader {
public:
    Parser(std::string_view text, const ParseOptions& options)
        : Reader(text, options.syntax, options.alphabet), limits_(options.limits) {}

    void run() {
        if (length() == 0)
            fail(ErrorKind::empty_expression, 0, "the expression is empty", "write () for the empty word");
        groups_.emplace_back();
        while (!at_end()) {
            if (syntax_ == Syntax::standard)
                read_standard();
            else
                read_textbook();
        }
        if (groups_.size() > 1)
            fail(ErrorKind::unclosed_group, groups_.back().opening, "parenthesis is never closed",
                 R"(write \( for a parenthesis as a symbol)");
        finish_group();
    }

    std::vector<Node> nodes;
    std::vector<SymbolSet> sets;

private:
    /// Children of a node under construction.
    struct Chain {
        std::uint32_t first = none;
        std::uint32_t last = none;
    };

    struct Group {
        std::size_t opening = 0;
        Chain alternatives;
        Chain parts;                  // of the current alternative
        std::uint32_t operand = none; // the last part, which a repetition may still wrap
        bool joined = false;          // textbook notation: a dot was read and needs a right side
    };

    void read_standard() {
        const std::size_t here = at_;
        const char32_t symbol = text_[at_];
        switch (symbol) {
        case U'|': return read_bar();
        case U'*': ++at_; return repeat(here, 0, Pattern::unlimited);
        case U'+': ++at_; return repeat(here, 1, Pattern::unlimited);
        case U'?': ++at_; return repeat(here, 0, 1);
        case U'{': return read_counts();
        case U'(': return open_group();
        case U')': return close_group();
        case U'.': ++at_; return add_symbols(alphabet_);
        case U'\\': return add_symbols(read_escape().set);
        case U'[': return read_class();
        case U']':
            fail(ErrorKind::needs_escape, here, "\"]\" without an opening bracket",
                 R"(write \] for a bracket as a symbol)");
        case U'}':
            fail(ErrorKind::needs_escape, here, "\"}\" without an opening brace", R"(write \} for a brace as a symbol)");
        case U'^':
        case U'$': {
            const std::string sign(1, static_cast<char>(symbol));
            fail(ErrorKind::needs_escape, here, "\"" + sign + "\" is not an operator here",
                 "an expression always covers the whole word; write \\" + sign + " for the sign itself");
        }
        case epsilon_letter: ++at_; return add_empty_word();
        default: break;
        }
        add_literal();
    }

    void read_textbook() {
        const std::size_t here = at_;
        const char32_t symbol = text_[at_];
        switch (symbol) {
        case U'|':
        case U'+': return read_bar();
        case U'*': ++at_; return repeat(here, 0, Pattern::unlimited);
        case U'(': return open_group();
        case U')': return close_group();
        case U'.': return read_join();
        case U'\\': return add_symbols(read_escape().set);
        case U'$':
        case epsilon_letter: ++at_; return add_empty_word();
        default: break;
        }
        if (!is_letter_or_digit(symbol))
            fail(ErrorKind::needs_escape, here, shown(symbol) + " is not a letter, a digit or an operator",
                 is_printable(symbol) || symbol == U' ' ? "write \\" + encode_utf8({&symbol, 1}) + " for the symbol itself"
                                                        : "write the symbol as " + escape_symbol(symbol));
        add_literal();
    }

    void add_literal() {
        const std::size_t here = at_++;
        require_in_alphabet(text_[here], here);
        add_symbols(SymbolSet(text_[here]));
    }

    void read_class() {
        const std::size_t opening = at_++;
        const bool negated = !at_end() && text_[at_] == U'^';
        if (negated) ++at_;
        if (!at_end() && text_[at_] == U']')
            fail(ErrorKind::empty_class, opening, "character class without members",
                 negated ? "write . for any symbol, or \\] to exclude the bracket" : R"(write \] to include the bracket)");
        SymbolSet members = read_members(opening);
        ++at_;
        add_symbols(negated ? alphabet_ - members : std::move(members));
    }

    void read_counts() {
        const std::size_t opening = at_++;
        const auto unclosed = [&]() {
            fail(ErrorKind::unclosed_repetition, opening, "repetition is never closed",
                 R"(write \{ for a brace as a symbol)");
        };
        const auto number = [&]() -> std::uint32_t {
            const std::size_t first = at_;
            std::uint64_t value = 0;
            for (; !at_end() && is_digit(text_[at_]); ++at_)
                value = std::min<std::uint64_t>(value * 10 + (text_[at_] - U'0'), Pattern::unlimited);
            if (at_end()) unclosed();
            if (at_ == first)
                fail(ErrorKind::bad_repetition, first, "expected a number, found " + shown(text_[first]),
                     "a repetition is written {m}, {m,} or {m,n}");
            // The largest value of the type stands for "no upper end", so it is never a valid count.
            if (value > limits_.max_repetition || value == Pattern::unlimited)
                fail(ErrorKind::repetition_limit, first,
                     "repetition count is larger than the limit of " + std::to_string(limits_.max_repetition));
            return static_cast<std::uint32_t>(value);
        };

        if (groups_.back().operand == none) nothing_to_repeat(opening);
        if (!at_end() && text_[at_] == U',')
            fail(ErrorKind::bad_repetition, opening, "repetition without a minimum", "write {0,n}");
        const std::uint32_t min = number();
        std::uint32_t max = min;
        if (text_[at_] == U',') {
            ++at_;
            if (at_end()) unclosed();
            max = text_[at_] == U'}' ? Pattern::unlimited : number();
        }
        if (text_[at_] != U'}')
            fail(ErrorKind::bad_repetition, at_, "unexpected " + shown(text_[at_]) + " in a repetition",
                 "a repetition is written {m}, {m,} or {m,n}");
        ++at_;
        if (min > max)
            fail(ErrorKind::reversed_repetition, opening,
                 "minimum " + std::to_string(min) + " is larger than maximum " + std::to_string(max));
        repeat(opening, min, max);
    }

    void read_bar() {
        finish_alternative();
        ++at_;
    }

    void read_join() {
        Group& group = groups_.back();
        if (group.operand == none)
            fail(ErrorKind::nothing_to_join, at_, "nothing to concatenate before the dot",
                 R"(write \. for a dot as a symbol)");
        append(group.parts, std::exchange(group.operand, none));
        group.joined = true;
        ++at_;
    }

    void open_group() {
        if (at_ + 1 < length() && text_[at_ + 1] == U')') {
            at_ += 2;
            add_empty_word();
            return;
        }
        if (groups_.size() > limits_.max_expression) too_large(at_);
        groups_.emplace_back();
        groups_.back().opening = at_++;
    }

    void close_group() {
        if (groups_.size() == 1)
            fail(ErrorKind::unopened_group, at_, "closing parenthesis without an opening one",
                 R"(write \) for a parenthesis as a symbol)");
        const std::uint32_t node = finish_group();
        ++at_;
        groups_.pop_back();
        add_operand(node);
    }

    // Building nodes. A node is only created when its children exist, which gives the promised order.

    [[noreturn]] void too_large(std::size_t index) const {
        fail(ErrorKind::expression_limit, index,
             "the expression has more than " + std::to_string(limits_.max_expression) +
                 " symbols and operators when repetitions are written out");
    }

    std::uint32_t create(const Node& node, std::size_t weight, std::size_t index) {
        // The number of nodes is checked as well, so that a long text is refused before it has become a long list.
        if (weight > limits_.max_expression || nodes.size() >= limits_.max_expression) too_large(index);
        nodes.push_back(node);
        weights_.push_back(weight);
        return static_cast<std::uint32_t>(nodes.size() - 1);
    }

    void append(Chain& chain, std::uint32_t node) {
        if (chain.first == none)
            chain.first = node;
        else
            nodes[chain.last].next_sibling = node;
        chain.last = node;
    }

    std::uint32_t join(const Chain& chain, Kind kind) {
        if (chain.first == chain.last) return chain.first;
        Node node;
        node.kind = kind;
        node.first_child = chain.first;
        std::size_t weight = 1;
        for (std::uint32_t child = chain.first; child != none; child = nodes[child].next_sibling)
            weight = plus(weight, weights_[child]);
        return create(node, weight, at_ == 0 ? 0 : at_ - 1);
    }

    void add_operand(std::uint32_t node) {
        Group& group = groups_.back();
        if (group.operand != none) append(group.parts, group.operand);
        group.operand = node;
        group.joined = false;
    }

    void add_symbols(const SymbolSet& set) {
        const auto [entry, is_new] = set_numbers_.emplace(set, static_cast<std::uint32_t>(sets.size()));
        if (is_new) sets.push_back(set);
        Node node;
        node.kind = Kind::symbols;
        node.set = entry->second;
        add_operand(create(node, 1, at_ - 1));
    }

    void add_empty_word() { add_operand(create(Node{}, 1, at_ - 1)); }

    [[noreturn]] void nothing_to_repeat(std::size_t index) const {
        fail(ErrorKind::nothing_to_repeat, index, "nothing to repeat",
             "write \\" + encode_utf8({&text_[index], 1}) + " for the sign itself");
    }

    void repeat(std::size_t index, std::uint32_t min, std::uint32_t max) {
        std::uint32_t& operand = groups_.back().operand;
        if (operand == none) nothing_to_repeat(index);
        Node node;
        node.kind = Kind::repetition;
        node.min = min;
        node.max = max;
        node.first_child = operand;
        // A part that is repeated zero times still counts once, because it is stored.
        const std::size_t copies = std::max(max == Pattern::unlimited ? min : max, 1u);
        operand = create(node, plus(times(copies, weights_[operand]), 1), index);
    }

    void finish_alternative() {
        Group& group = groups_.back();
        if (group.joined) fail(ErrorKind::nothing_to_join, at_, "nothing to concatenate after the dot");
        if (group.operand == none)
            fail(ErrorKind::empty_alternative, at_, "empty alternative", "write () for the empty word");
        append(group.parts, std::exchange(group.operand, none));
        append(group.alternatives, join(group.parts, Kind::concatenation));
        group.parts = {};
    }

    std::uint32_t finish_group() {
        finish_alternative();
        return join(groups_.back().alternatives, Kind::alternation);
    }

    const Limits& limits_;
    std::vector<Group> groups_;
    std::vector<std::size_t> weights_; // of each node: symbols and operators after writing out repetitions
    std::map<SymbolSet, std::uint32_t> set_numbers_;
};

} // namespace

Pattern::Pattern(std::string_view text, const ParseOptions& options)
    : text_(text), syntax_(options.syntax), alphabet_(options.alphabet) {
    if (alphabet_.empty()) throw Error(ErrorKind::empty_alphabet, "the alphabet has no symbols");
    Parser parser(text, options);
    parser.run();
    nodes_ = std::move(parser.nodes);
    sets_ = std::move(parser.sets);
}

SymbolSet SymbolSet::parse(std::string_view text) {
    const SymbolSet everything = all();
    Reader reader(text, Syntax::standard, everything);
    return reader.read_members(std::nullopt);
}

} // namespace regauto
