#include "name_pattern.h"

#include <algorithm>
#include <utility>
#include <vector>

#include "text.h"

// An expression is translated into a list of simple instructions. Expressions without references run as a set of
// positions in that list which all read the name together, one character after the other; no name can make this slow.
// References need to know what a group has matched, so there the alternatives are tried one after the other.

namespace abidump {
namespace {

enum class Op : std::uint8_t {
    nothing,        // go on with the next instruction
    character,      // `value` is the code point
    any,            // every character except the end of a line
    set,            // `value` is the number of the set
    split,          // go on at both `a` and `b`
    jump,           // go on at `a`
    begin,          // start of the name
    end,            // end of the name
    word_border,    // \b, or \B if `value` is 1
    look_ahead,     // the instructions up to `a` must match from here on; if `value` is 1 they must not
    group_start,    // remember the position as the start of group `value`
    group_end,      // remember the position as the end of group `value`
    forget_groups,  // forget `b` groups from `value` on; each repetition starts without them
    loop_start,     // remember the position in register `value`
    loop_progress,  // fail if nothing was read since the position in register `value`
    same_as_group,  // read once more what group `value` has matched
    match           // success
};

struct Instruction {
    Op op = Op::nothing;
    std::uint32_t value = 0;
    std::int32_t a = 0, b = 0;  // distances to other instructions, except in forget_groups
};

using Range = std::pair<char32_t, char32_t>;
constexpr char32_t last_code_point = 0x10FFFF;

struct CharacterSet {
    bool negated = false;
    std::vector<Range> ranges;
    bool ascii[128] = {};  // the answer for the first 128 characters

    bool in_ranges(char32_t c) const {
        return std::any_of(ranges.begin(), ranges.end(), [c](const Range& r) { return r.first <= c && c <= r.second; });
    }
    bool contains(char32_t c) const { return c < 128 ? ascii[c] : in_ranges(c) != negated; }
};

constexpr std::size_t max_instructions = std::size_t{1} << 20;
constexpr std::size_t max_nested_look_ahead = 50;  // the only construct whose test calls itself
constexpr std::uint64_t max_steps_per_name = std::uint64_t{1} << 22;
constexpr std::uint64_t max_steps_together = std::uint64_t{1} << 30;
constexpr std::int32_t unlimited = -1;

char32_t to_lower(char32_t c) { return c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c; }
char32_t to_upper(char32_t c) { return c >= 'a' && c <= 'z' ? c - ('a' - 'A') : c; }
bool is_word_character(unsigned char c) {
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}
bool is_line_end(char32_t c) { return c == '\n' || c == '\r' || c == 0x2028 || c == 0x2029; }

/// The character at `position`. A byte that is not UTF-8 counts as one character outside of Unicode's own ones.
char32_t character_at(std::string_view text, std::size_t position, std::size_t& length) {
    const unsigned char byte = static_cast<unsigned char>(text[position]);
    length = 1;
    if (byte < 0x80) return byte;
    char32_t c = 0;
    const std::size_t found = utf8_sequence(text.substr(position), c);
    if (found == 0) return 0xDC00u + byte;
    length = found;
    return c;
}

/// The opposite of character_at.
std::string to_bytes(char32_t c) {
    std::string out;
    const auto tail = [&](unsigned shift) { out += static_cast<char>(0x80 | ((c >> shift) & 0x3F)); };
    if (c < 0x80) {
        out += static_cast<char>(c);
    } else if (c >= 0xDC80 && c <= 0xDCFF) {
        out += static_cast<char>(c - 0xDC00);
    } else if (c < 0x800) {
        out += static_cast<char>(0xC0 | (c >> 6));
        tail(0);
    } else if (c < 0x10000) {
        out += static_cast<char>(0xE0 | (c >> 12));
        tail(6);
        tail(0);
    } else {
        out += static_cast<char>(0xF0 | (c >> 18));
        tail(12);
        tail(6);
        tail(0);
    }
    return out;
}

const std::vector<Range> digits = {{'0', '9'}};
const std::vector<Range> word_characters = {{'0', '9'}, {'A', 'Z'}, {'_', '_'}, {'a', 'z'}};
const std::vector<Range> spaces = {{'\t', '\r'},     {' ', ' '},       {0xA0, 0xA0},     {0x1680, 0x1680}, {0x2000, 0x200A},
                                   {0x2028, 0x2029}, {0x202F, 0x202F}, {0x205F, 0x205F}, {0x3000, 0x3000}, {0xFEFF, 0xFEFF}};

/// Everything that is not in `ranges`, which must be sorted.
std::vector<Range> opposite(const std::vector<Range>& ranges) {
    std::vector<Range> result;
    char32_t next = 0;
    for (const Range& range : ranges) {
        if (range.first > next) result.push_back({next, range.first - 1});
        next = range.second + 1;
    }
    if (next <= last_code_point) result.push_back({next, last_code_point});
    return result;
}

/// The ranges for the letter of `\d`, `\D`, `\s`, `\S`, `\w`, `\W`; empty for every other letter.
std::vector<Range> ranges_of_escape(char32_t letter) {
    switch (letter) {
        case 'd': return digits;
        case 'D': return opposite(digits);
        case 's': return spaces;
        case 'S': return opposite(spaces);
        case 'w': return word_characters;
        case 'W': return opposite(word_characters);
        default: return {};
    }
}

std::vector<Range> ranges_of_class(std::string_view name) {
    if (name == "alnum") return {{'0', '9'}, {'A', 'Z'}, {'a', 'z'}};
    if (name == "alpha") return {{'A', 'Z'}, {'a', 'z'}};
    if (name == "blank") return {{'\t', '\t'}, {' ', ' '}};
    if (name == "cntrl") return {{0, 0x1F}, {0x7F, 0x7F}};
    if (name == "digit" || name == "d") return digits;
    if (name == "graph") return {{'!', '~'}};
    if (name == "lower") return {{'a', 'z'}};
    if (name == "print") return {{' ', '~'}};
    if (name == "punct") return {{'!', '/'}, {':', '@'}, {'[', '`'}, {'{', '~'}};
    if (name == "space" || name == "s") return {{'\t', '\r'}, {' ', ' '}};
    if (name == "upper") return {{'A', 'Z'}};
    if (name == "xdigit") return {{'0', '9'}, {'A', 'F'}, {'a', 'f'}};
    if (name == "w") return word_characters;
    return {};
}

}  // namespace

// ---- translation ----------------------------------------------------------------------------------------------------

struct NamePattern::Program {
    std::vector<Instruction> code;
    std::vector<CharacterSet> sets;
    std::uint32_t groups = 0, loops = 0;
    bool uses_references = false;
    bool ignore_case = false;
    bool first_bytes[256] = {};     // with which a match can start
    bool can_start_anywhere = true;  // a match may be empty, so first_bytes says nothing

    // Working memory of the search.
    struct Threads {
        std::vector<std::uint32_t> now, next, stack;
        std::vector<std::uint32_t> seen;  // the generation in which an instruction was reached
        std::uint32_t generation = 0;
    };
    struct Job {
        std::int64_t instruction;  // or the number of a register as -1 - number
        std::size_t position;      // or the value that this register gets back
    };
    std::vector<Threads> threads;        // one for each level of look-ahead
    std::vector<Job> jobs;
    std::vector<std::size_t> registers;  // start and end of the groups, then the loops
    std::uint64_t steps = 0, steps_together = 0;

    void find_first_bytes();
    bool accepts(const Instruction& instruction, char32_t c) const;
    bool holds(const Instruction& instruction, std::string_view name, std::size_t position) const;

    Result search_together(std::string_view name);
    bool follow(std::uint32_t instruction, std::string_view name, std::size_t position, std::size_t level);
    bool looks_like(std::uint32_t instruction, std::string_view name, std::size_t position, std::size_t level);

    Result search_one_by_one(std::string_view name);
    bool try_from(std::uint32_t instruction, std::string_view name, std::size_t position);
    void set_register(std::size_t number, std::size_t value);

    struct GaveUp {};
    void count_step() {
        if (++steps > max_steps_per_name) throw GaveUp();
    }
};

namespace {

class Translator {
public:
    using Program = std::vector<Instruction>;

    Translator(std::string_view text, bool ignore_case) : ignore_case_(ignore_case) {
        for (std::size_t at = 0, length = 0; at < text.size(); at += length) text_.push_back(character_at(text, at, length));
        for (std::size_t i = 0; i + 1 < text_.size(); ++i) {
            if (text_[i] != '\\') continue;
            if (text_[i + 1] >= '1' && text_[i + 1] <= '9') references = true;
            ++i;
        }
    }

    void run() {
        open(Frame::Kind::whole);
        while (at_ < text_.size()) step();
        if (frames_.size() > 1) fail("the bracket '(' is never closed", frames_.back().text_position);
        close_alternatives();
        emit(Op::match);
        if (highest_reference_ > groups) {
            fail("the reference \\" + std::to_string(highest_reference_) + " has no group", reference_position_);
        }
        remove_empty_instructions();
    }

    Program code;
    std::vector<CharacterSet> sets;
    std::uint32_t groups = 0, loops = 0;
    bool references = false;

private:
    // In front of everything that can be repeated there are three empty instructions, and one in front of each
    // alternative. They are replaced when a repetition or another alternative follows, so nothing has to be moved.
    static constexpr std::size_t reserved = 3;

    struct Frame {
        enum class Kind { whole, group, capture, look_ahead };
        Kind kind = Kind::whole;
        std::size_t text_position = 0;
        std::size_t start = 0;        // first of the reserved instructions, or the look_ahead instruction
        std::size_t alternative = 0;  // the reserved instruction of the current alternative
        std::vector<std::size_t> exits;
        std::uint32_t group = 0;
        std::uint32_t groups_before = 0;
    };

    [[noreturn]] void fail(const std::string& why, std::size_t position) const {
        throw PatternError(why + " (character " + std::to_string(position + 1) + " of the filter)");
    }

    void emit(Op op, std::uint32_t value = 0, std::int32_t a = 0, std::int32_t b = 0) {
        if (code.size() >= max_instructions) fail("the expression is too large", at_ == 0 ? 0 : at_ - 1);
        code.push_back({op, value, a, b});
    }

    void open(Frame::Kind kind) {
        Frame frame;
        frame.kind = kind;
        frame.text_position = at_ == 0 ? 0 : at_ - 1;
        frame.start = code.size();
        frame.groups_before = groups;
        if (kind == Frame::Kind::group || kind == Frame::Kind::capture) {
            for (std::size_t i = 0; i < reserved; ++i) emit(Op::nothing);
        }
        if (kind == Frame::Kind::capture) {
            frame.group = ++groups;
            emit(references ? Op::group_start : Op::nothing, frame.group - 1);
        }
        if (kind == Frame::Kind::look_ahead) {
            emit(Op::look_ahead);
            if (++look_ahead_depth_ > max_nested_look_ahead) fail("too many nested look-ahead brackets", frame.text_position);
        }
        frame.alternative = code.size();
        emit(Op::nothing);
        frames_.push_back(std::move(frame));
        has_atom_ = false;
    }

    void close_alternatives() {
        const Frame& frame = frames_.back();
        for (const std::size_t exit : frame.exits) code[exit].a = static_cast<std::int32_t>(code.size() - exit);
    }

    void next_alternative() {
        Frame& frame = frames_.back();
        frame.exits.push_back(code.size());
        emit(Op::jump);
        code[frame.alternative] = {Op::split, 0, 1, static_cast<std::int32_t>(code.size() - frame.alternative)};
        frame.alternative = code.size();
        emit(Op::nothing);
        has_atom_ = false;
    }

    void close(std::size_t position) {
        if (frames_.size() == 1) fail("the bracket ')' was never opened", position);
        close_alternatives();
        const Frame frame = std::move(frames_.back());
        frames_.pop_back();
        if (frame.kind == Frame::Kind::look_ahead) {
            emit(Op::match);
            code[frame.start].a = static_cast<std::int32_t>(code.size() - frame.start);
            --look_ahead_depth_;
            has_atom_ = false;
            return;
        }
        if (frame.kind == Frame::Kind::capture) emit(references ? Op::group_end : Op::nothing, frame.group - 1);
        has_atom_ = true;
        atom_ = frame.start;
        atom_groups_before_ = frame.groups_before;
    }

    void begin_atom() {
        has_atom_ = true;
        atom_ = code.size();
        atom_groups_before_ = groups;
    }

    void step() {
        const std::size_t position = at_;
        const char32_t c = text_[at_++];
        switch (c) {
            case '(':
                if (at_ < text_.size() && text_[at_] == '?') {
                    ++at_;
                    const char32_t kind = at_ < text_.size() ? text_[at_++] : 0;
                    if (kind == ':') return open(Frame::Kind::group);
                    if (kind == '=' || kind == '!') {
                        open(Frame::Kind::look_ahead);
                        code[frames_.back().start].value = kind == '!' ? 1 : 0;
                        return;
                    }
                    fail("only (?: ), (?= ) and (?! ) are known", position);
                }
                return open(Frame::Kind::capture);
            case ')': return close(position);
            case '|': return next_alternative();
            case '^': has_atom_ = false; return emit(Op::begin);
            case '$': has_atom_ = false; return emit(Op::end);
            case '*': return repeat(0, unlimited, position);
            case '+': return repeat(1, unlimited, position);
            case '?': return repeat(0, 1, position);
            case '{': return repeat_counted(position);
            case '.': begin_atom(); return emit(Op::any);
            case '[': begin_atom(); return read_set(position);
            case '\\': return read_escape(position);
            default: begin_atom(); return emit(Op::character, ignore_case_ ? to_lower(c) : c);
        }
    }

    void read_escape(std::size_t position) {
        if (at_ >= text_.size()) fail("there is nothing behind the last '\\'", position);
        const char32_t c = text_[at_];
        if (c == 'b' || c == 'B') {
            ++at_;
            has_atom_ = false;
            return emit(Op::word_border, c == 'B' ? 1 : 0);
        }
        begin_atom();
        if (c >= '1' && c <= '9') {
            std::uint32_t number = 0;
            while (at_ < text_.size() && text_[at_] >= '0' && text_[at_] <= '9' && number < 1000000) {
                number = number * 10 + static_cast<std::uint32_t>(text_[at_++] - '0');
            }
            if (number > highest_reference_) {
                highest_reference_ = number;
                reference_position_ = position;
            }
            return emit(Op::same_as_group, number - 1);
        }
        std::vector<Range> ranges = ranges_of_escape(c);
        if (!ranges.empty()) {
            ++at_;
            CharacterSet set;
            set.ranges = std::move(ranges);
            return add_set(std::move(set));
        }
        const char32_t character = read_character_escape(position);
        emit(Op::character, ignore_case_ ? to_lower(character) : character);
    }

    /// An escape that stands for one character. `at_` is behind the backslash.
    char32_t read_character_escape(std::size_t position) {
        const char32_t c = text_[at_++];
        switch (c) {
            case 't': return '\t';
            case 'n': return '\n';
            case 'v': return '\v';
            case 'f': return '\f';
            case 'r': return '\r';
            case '0':
                if (at_ < text_.size() && text_[at_] >= '0' && text_[at_] <= '9') fail("octal numbers are not supported", position);
                return 0;
            case 'c': {
                const char32_t letter = at_ < text_.size() ? to_upper(text_[at_]) : 0;
                if (letter < 'A' || letter > 'Z') fail("\\c needs a letter behind it", position);
                ++at_;
                return letter - '@';
            }
            case 'x': return read_hex(2, position);
            case 'u': return read_hex(4, position);
            default: break;
        }
        if (c < 0x80 && c != '_' && is_word_character(static_cast<unsigned char>(c))) {
            fail(std::string("the escape '\\") + static_cast<char>(c) + "' is not known", position);
        }
        return c;
    }

    char32_t read_hex(int count, std::size_t position) {
        char32_t value = 0;
        for (int i = 0; i < count; ++i) {
            const char32_t c = at_ < text_.size() ? to_lower(text_[at_]) : 0;
            const bool digit = c >= '0' && c <= '9', letter = c >= 'a' && c <= 'f';
            if (!digit && !letter) fail(count == 2 ? "\\x needs two hexadecimal digits" : "\\u needs four hexadecimal digits", position);
            value = value * 16 + (digit ? c - '0' : c - 'a' + 10);
            ++at_;
        }
        return value;
    }

    void read_set(std::size_t position) {
        CharacterSet set;
        if (at_ < text_.size() && text_[at_] == '^') {
            set.negated = true;
            ++at_;
        }
        bool complete = false;
        while (at_ < text_.size()) {
            if (text_[at_] == ']') {
                ++at_;
                complete = true;
                break;
            }
            char32_t first = 0;
            if (!read_set_part(set, first, position)) continue;
            const bool range = at_ + 1 < text_.size() && text_[at_] == '-' && text_[at_ + 1] != ']';
            if (!range) {
                set.ranges.push_back({first, first});
                continue;
            }
            const std::size_t dash = at_++;
            char32_t last = 0;
            if (!read_set_part(set, last, position)) {  // `[a-\d]`: the dash is an ordinary character
                set.ranges.push_back({first, first});
                set.ranges.push_back({'-', '-'});
                continue;
            }
            if (last < first) fail("the range is in the wrong order", dash);
            set.ranges.push_back({first, last});
        }
        if (!complete) fail("the bracket '[' is never closed", position);
        add_set(std::move(set));
    }

    /// Reads one character of a set. If it is a whole class such as `\d` or `[:alpha:]`, adds that and returns false.
    bool read_set_part(CharacterSet& set, char32_t& character, std::size_t position) {
        const std::size_t start = at_;
        const char32_t c = text_[at_++];
        if (c == '[' && at_ < text_.size() && text_[at_] == ':') {
            std::string name;
            std::size_t i = at_ + 1;
            while (i < text_.size() && text_[i] >= 'a' && text_[i] <= 'z' && name.size() < 10) name += static_cast<char>(text_[i++]);
            if (i + 1 < text_.size() && text_[i] == ':' && text_[i + 1] == ']') {
                const std::vector<Range> ranges = ranges_of_class(name);
                if (ranges.empty()) fail("there is no class [:" + name + ":]", start);
                set.ranges.insert(set.ranges.end(), ranges.begin(), ranges.end());
                at_ = i + 2;
                return false;
            }
        }
        if (c != '\\') {
            character = c;
            return true;
        }
        if (at_ >= text_.size()) fail("the bracket '[' is never closed", position);
        const std::vector<Range> ranges = ranges_of_escape(text_[at_]);
        if (!ranges.empty()) {
            ++at_;
            set.ranges.insert(set.ranges.end(), ranges.begin(), ranges.end());
            return false;
        }
        if (text_[at_] == 'b') {
            ++at_;
            character = '\b';
        } else {
            character = read_character_escape(start);
        }
        return true;
    }

    void add_set(CharacterSet set) {
        for (char32_t c = 0; c < 128; ++c) {
            const bool inside = set.in_ranges(c) || (ignore_case_ && (set.in_ranges(to_lower(c)) || set.in_ranges(to_upper(c))));
            set.ascii[c] = inside != set.negated;
        }
        emit(Op::set, static_cast<std::uint32_t>(sets.size()));
        sets.push_back(std::move(set));
    }

    void repeat_counted(std::size_t position) {
        const std::string hint = "'{' starts a number of repetitions such as {2} or {1,3}; write \\{ for the character itself";
        const auto number = [&]() -> std::int32_t {
            const std::size_t start = at_;
            std::int32_t value = 0;
            while (at_ < text_.size() && text_[at_] >= '0' && text_[at_] <= '9') {
                value = value * 10 + static_cast<std::int32_t>(text_[at_++] - '0');
                if (value > 1000000) fail("the number of repetitions is too large", start);
            }
            if (at_ == start) fail(hint, position);
            return value;
        };
        const std::int32_t least = number();
        std::int32_t most = least;
        if (at_ < text_.size() && text_[at_] == ',') {
            ++at_;
            most = at_ < text_.size() && text_[at_] == '}' ? unlimited : number();
        }
        if (at_ >= text_.size() || text_[at_] != '}') fail(hint, position);
        ++at_;
        if (most != unlimited && most < least) fail("the numbers of repetitions are in the wrong order", position);
        repeat(least, most, position);
    }

    /// Repeats the last atom, which is at the end of the code.
    void repeat(std::int32_t least, std::int32_t most, std::size_t position) {
        if (!has_atom_) fail("there is nothing to repeat", position);
        has_atom_ = false;
        // `*?` prefers short matches. That makes no difference when only the existence of a match counts.
        if (at_ < text_.size() && text_[at_] == '?') ++at_;

        const bool has_reserved = code[atom_].op == Op::nothing;
        if (!has_reserved) code.insert(code.begin() + static_cast<std::ptrdiff_t>(atom_), reserved, Instruction());
        const std::uint32_t inner_groups = groups - atom_groups_before_;
        if (references && inner_groups > 0) {
            code[atom_ + 2] = {Op::forget_groups, atom_groups_before_, 0, static_cast<std::int32_t>(inner_groups)};
        }
        const std::size_t size = code.size() - atom_;
        const std::uint64_t copies = most == unlimited ? static_cast<std::uint64_t>(least) + 1 : static_cast<std::uint64_t>(most);
        if (copies * (size + 2) + atom_ > max_instructions) fail("the expression with all repetitions is too large", position);
        const Program unit(code.begin() + static_cast<std::ptrdiff_t>(atom_), code.end());
        code.resize(atom_);
        const auto append = [&] {
            const std::size_t start = code.size();
            code.insert(code.end(), unit.begin(), unit.end());
            return start;
        };

        // Without references there is no difference between "once, then any number" and a loop with the test at its end,
        // which needs no second copy. With references a repetition that reads nothing has to be rejected.
        const bool test_at_end = most == unlimited && least > 0 && !references;
        for (std::int32_t i = test_at_end ? 1 : 0; i < least; ++i) append();
        if (test_at_end) {
            const std::size_t start = append();
            emit(Op::split, 0, static_cast<std::int32_t>(start) - static_cast<std::int32_t>(code.size()), 1);
            return;
        }
        if (most == least) return;
        const std::uint32_t loop = loops++;
        std::vector<std::size_t> starts;
        for (std::int32_t i = 0; i < (most == unlimited ? 1 : most - least); ++i) {
            const std::size_t start = append();
            starts.push_back(start);
            if (references) {
                code[start + 1] = {Op::loop_start, loop, 0, 0};
                emit(Op::loop_progress, loop);
            }
            if (most == unlimited) emit(Op::jump, 0, static_cast<std::int32_t>(start) - static_cast<std::int32_t>(code.size()));
        }
        for (const std::size_t start : starts) {
            code[start] = {Op::split, 0, 1, static_cast<std::int32_t>(code.size() - start)};
        }
    }

    void remove_empty_instructions() {
        std::vector<std::int32_t> new_place(code.size() + 1);
        std::int32_t count = 0;
        for (std::size_t i = 0; i < code.size(); ++i) {
            new_place[i] = count;
            if (code[i].op != Op::nothing) ++count;
        }
        new_place[code.size()] = count;
        Program smaller;
        smaller.reserve(static_cast<std::size_t>(count));
        for (std::size_t i = 0; i < code.size(); ++i) {
            Instruction instruction = code[i];
            if (instruction.op == Op::nothing) continue;
            const auto moved = [&](std::int32_t distance) {
                return new_place[static_cast<std::size_t>(static_cast<std::int64_t>(i) + distance)] - new_place[i];
            };
            if (instruction.op == Op::split || instruction.op == Op::jump || instruction.op == Op::look_ahead) {
                instruction.a = moved(instruction.a);
            }
            if (instruction.op == Op::split) instruction.b = moved(instruction.b);
            smaller.push_back(instruction);
        }
        code = std::move(smaller);
    }

    bool ignore_case_;
    std::u32string text_;
    std::size_t at_ = 0;
    std::vector<Frame> frames_;
    bool has_atom_ = false;
    std::size_t atom_ = 0;
    std::uint32_t atom_groups_before_ = 0;
    std::uint32_t highest_reference_ = 0;
    std::size_t reference_position_ = 0;
    std::size_t look_ahead_depth_ = 0;
};

}  // namespace

NamePattern::NamePattern() = default;
NamePattern::NamePattern(NamePattern&&) noexcept = default;
NamePattern& NamePattern::operator=(NamePattern&&) noexcept = default;
NamePattern::~NamePattern() = default;

NamePattern::NamePattern(std::string_view text, Syntax syntax, bool ignore_case) : ignore_case_(ignore_case) {
    if (text.empty()) return;
    if (syntax == Syntax::plain_text) {
        kind_ = Kind::text;
        text_ = std::string(text);
    } else {
        Translator translator(text, ignore_case);
        translator.run();
        // Most filters are only a part of a name, and that is found much faster as text.
        const bool only_text = std::all_of(translator.code.begin(), translator.code.end() - 1,
                                           [](const Instruction& i) { return i.op == Op::character; });
        if (only_text) {
            kind_ = Kind::text;
            translator.code.pop_back();
            for (const Instruction& instruction : translator.code) text_ += to_bytes(instruction.value);
        } else {
            kind_ = Kind::program;
            program_ = std::make_unique<Program>();
            program_->code = std::move(translator.code);
            program_->sets = std::move(translator.sets);
            program_->groups = translator.groups;
            program_->loops = translator.loops;
            program_->uses_references = translator.references;
            program_->ignore_case = ignore_case;
            program_->find_first_bytes();
        }
    }
    if (ignore_case_) {
        std::transform(text_.begin(), text_.end(), text_.begin(), [](char c) {
            return static_cast<char>(to_lower(static_cast<unsigned char>(c)));
        });
    }
}

// ---- search ---------------------------------------------------------------------------------------------------------

bool NamePattern::find_text(std::string_view name) const {
    if (!ignore_case_) return name.find(text_) != std::string_view::npos;
    return std::search(name.begin(), name.end(), text_.begin(), text_.end(), [](char a, char b) {
               return static_cast<char>(to_lower(static_cast<unsigned char>(a))) == b;
           }) != name.end() || text_.empty();
}

NamePattern::Result NamePattern::search(std::string_view name) const {
    switch (kind_) {
        case Kind::everything: return Result::yes;
        case Kind::text: return find_text(name) ? Result::yes : Result::no;
        case Kind::program: break;
    }
    if (program_->steps_together > max_steps_together) return Result::gave_up;
    program_->steps = 0;
    Result result = Result::gave_up;
    try {
        result = program_->uses_references ? program_->search_one_by_one(name) : program_->search_together(name);
    } catch (const Program::GaveUp&) {
    }
    program_->steps_together += program_->steps;
    return result;
}

bool NamePattern::Program::accepts(const Instruction& instruction, char32_t c) const {
    switch (instruction.op) {
        case Op::character: return (ignore_case ? to_lower(c) : c) == instruction.value;
        case Op::any: return !is_line_end(c);
        case Op::set: return sets[instruction.value].contains(c);
        default: return false;
    }
}

bool NamePattern::Program::holds(const Instruction& instruction, std::string_view name, std::size_t position) const {
    if (instruction.op == Op::begin) return position == 0;
    if (instruction.op == Op::end) return position == name.size();
    const bool before = position > 0 && is_word_character(static_cast<unsigned char>(name[position - 1]));
    const bool behind = position < name.size() && is_word_character(static_cast<unsigned char>(name[position]));
    return (before != behind) != (instruction.value == 1);
}

/// Collects the bytes with which a match can begin, as if all conditions such as `^` and `\b` were true.
void NamePattern::Program::find_first_bytes() {
    std::vector<bool> seen(code.size());
    std::vector<std::size_t> stack = {0};
    can_start_anywhere = false;
    const auto add_character = [&](char32_t c) { first_bytes[static_cast<unsigned char>(to_bytes(c)[0])] = true; };
    while (!stack.empty()) {
        const std::size_t at = stack.back();
        stack.pop_back();
        if (seen[at]) continue;
        seen[at] = true;
        const Instruction& instruction = code[at];
        const auto go = [&](std::int32_t distance) {
            stack.push_back(static_cast<std::size_t>(static_cast<std::int64_t>(at) + distance));
        };
        switch (instruction.op) {
            case Op::character:
                add_character(instruction.value);
                if (ignore_case) add_character(to_upper(instruction.value));
                break;
            case Op::any:
            case Op::set:
                for (unsigned byte = 0; byte < 256; ++byte) {
                    if (byte >= 0x80 || accepts(instruction, byte)) first_bytes[byte] = true;
                }
                break;
            case Op::same_as_group:
            case Op::match: can_start_anywhere = true; return;
            case Op::split: go(instruction.a); go(instruction.b); break;
            case Op::jump:
            case Op::look_ahead: go(instruction.a); break;
            default: go(1); break;
        }
    }
}

/// Follows all instructions that read nothing from `instruction` on and adds the ones that read to the list `now`.
/// Returns true if success was reached.
bool NamePattern::Program::follow(std::uint32_t instruction, std::string_view name, std::size_t position, std::size_t level) {
    threads[level].stack.assign(1, instruction);
    while (!threads[level].stack.empty()) {
        Threads& lists = threads[level];
        const std::uint32_t at = lists.stack.back();
        lists.stack.pop_back();
        if (lists.seen[at] == lists.generation) continue;
        lists.seen[at] = lists.generation;
        const Instruction& current = code[at];
        const auto go = [&](std::int32_t distance) {
            threads[level].stack.push_back(static_cast<std::uint32_t>(static_cast<std::int64_t>(at) + distance));
        };
        switch (current.op) {
            case Op::character:
            case Op::any:
            case Op::set: lists.now.push_back(at); break;
            case Op::split: go(current.a); go(current.b); break;
            case Op::jump: go(current.a); break;
            case Op::begin:
            case Op::end:
            case Op::word_border:
                if (holds(current, name, position)) go(1);
                break;
            case Op::look_ahead:
                if (looks_like(at + 1, name, position, level + 1) != (current.value == 1)) go(current.a);
                break;
            case Op::match: return true;
            default: go(1); break;
        }
    }
    return false;
}

/// Whether the instructions from `instruction` on succeed at exactly this position.
bool NamePattern::Program::looks_like(std::uint32_t instruction, std::string_view name, std::size_t position, std::size_t level) {
    if (threads.size() <= level) threads.resize(level + 1);
    threads[level].seen.resize(code.size());
    const auto new_generation = [&] {
        if (++threads[level].generation == 0) {  // after 2^32 generations old marks would look new
            std::fill(threads[level].seen.begin(), threads[level].seen.end(), 0);
            threads[level].generation = 1;
        }
        threads[level].now.clear();
    };
    new_generation();
    if (follow(instruction, name, position, level)) return true;
    while (position < name.size() && !threads[level].now.empty()) {
        std::size_t length = 0;
        const char32_t c = character_at(name, position, length);
        position += length;
        threads[level].next.swap(threads[level].now);
        new_generation();
        for (std::size_t i = 0; i < threads[level].next.size(); ++i) {
            count_step();
            const std::uint32_t at = threads[level].next[i];
            if (accepts(code[at], c) && follow(at + 1, name, position, level)) return true;
        }
    }
    return false;
}

NamePattern::Result NamePattern::Program::search_together(std::string_view name) {
    if (threads.empty()) threads.resize(1);
    threads[0].seen.resize(code.size());
    const auto new_generation = [&] {
        if (++threads[0].generation == 0) {
            std::fill(threads[0].seen.begin(), threads[0].seen.end(), 0);
            threads[0].generation = 1;
        }
        threads[0].now.clear();
    };
    new_generation();
    for (std::size_t position = 0;;) {
        if (threads[0].now.empty() && !can_start_anywhere) {
            while (position < name.size() && !first_bytes[static_cast<unsigned char>(name[position])]) ++position;
            if (position == name.size()) return Result::no;
        }
        const bool can_start = can_start_anywhere ||
                               (position < name.size() && first_bytes[static_cast<unsigned char>(name[position])]);
        if (can_start && follow(0, name, position, 0)) return Result::yes;
        if (position == name.size()) return Result::no;
        std::size_t length = 0;
        const char32_t c = character_at(name, position, length);
        position += length;
        threads[0].next.swap(threads[0].now);
        new_generation();
        for (std::size_t i = 0; i < threads[0].next.size(); ++i) {
            const std::uint32_t at = threads[0].next[i];
            if (accepts(code[at], c) && follow(at + 1, name, position, 0)) return Result::yes;
        }
    }
}

/// Changes a register and remembers its old value among the jobs, so that it comes back when this way fails.
void NamePattern::Program::set_register(std::size_t number, std::size_t value) {
    jobs.push_back({-1 - static_cast<std::int64_t>(number), registers[number]});
    registers[number] = value;
}

/// Tries all ways from `instruction` on. After a success the registers keep their values and `jobs` keeps the old ones.
bool NamePattern::Program::try_from(std::uint32_t instruction, std::string_view name, std::size_t position) {
    constexpr std::size_t unset = SIZE_MAX;
    const std::size_t base = jobs.size();
    jobs.push_back({instruction, position});
    while (jobs.size() > base) {
        const Job job = jobs.back();
        jobs.pop_back();
        if (job.instruction < 0) {
            registers[static_cast<std::size_t>(-1 - job.instruction)] = job.position;
            continue;
        }
        std::size_t at = static_cast<std::size_t>(job.instruction);
        position = job.position;
        for (bool alive = true; alive;) {
            count_step();
            const Instruction& current = code[at];
            const auto target = [&](std::int32_t distance) {
                return static_cast<std::size_t>(static_cast<std::int64_t>(at) + distance);
            };
            std::size_t next = at + 1;
            switch (current.op) {
                case Op::nothing: break;
                case Op::character:
                case Op::any:
                case Op::set: {
                    std::size_t length = 0;
                    alive = position < name.size() && accepts(current, character_at(name, position, length));
                    position += length;
                    break;
                }
                case Op::split:
                    jobs.push_back({static_cast<std::int64_t>(target(current.b)), position});
                    next = target(current.a);
                    break;
                case Op::jump: next = target(current.a); break;
                case Op::begin:
                case Op::end:
                case Op::word_border: alive = holds(current, name, position); break;
                case Op::look_ahead: {
                    const std::size_t before = jobs.size();
                    const bool found = try_from(static_cast<std::uint32_t>(at + 1), name, position);
                    alive = found != (current.value == 1);
                    if (found) {
                        // The other ways inside are not needed any more, but the old values of the registers are.
                        jobs.erase(std::remove_if(jobs.begin() + static_cast<std::ptrdiff_t>(before), jobs.end(),
                                                  [](const Job& j) { return j.instruction >= 0; }),
                                   jobs.end());
                    }
                    next = target(current.a);
                    break;
                }
                case Op::group_start: set_register(2 * std::size_t{current.value} + 1, unset); set_register(2 * std::size_t{current.value}, position); break;
                case Op::group_end: set_register(2 * std::size_t{current.value} + 1, position); break;
                case Op::forget_groups:
                    for (std::size_t i = 0; i < 2 * static_cast<std::size_t>(current.b); ++i) {
                        const std::size_t number = 2 * std::size_t{current.value} + i;
                        if (registers[number] != unset) set_register(number, unset);
                    }
                    break;
                case Op::loop_start: set_register(2 * std::size_t{groups} + current.value, position); break;
                case Op::loop_progress: alive = registers[2 * std::size_t{groups} + current.value] != position; break;
                case Op::same_as_group: {
                    const std::size_t from = registers[2 * std::size_t{current.value}];
                    const std::size_t to = registers[2 * std::size_t{current.value} + 1];
                    if (from == unset || to == unset) break;  // a group that did not take part is like an empty one
                    const std::string_view wanted = name.substr(from, to - from), found = name.substr(position, to - from);
                    alive = wanted.size() == found.size() && std::equal(wanted.begin(), wanted.end(), found.begin(), [&](char a, char b) {
                                return a == b || (ignore_case && to_lower(static_cast<unsigned char>(a)) == to_lower(static_cast<unsigned char>(b)));
                            });
                    steps += wanted.size() / 16;
                    position += wanted.size();
                    break;
                }
                case Op::match: return true;
            }
            at = next;
        }
    }
    return false;
}

NamePattern::Result NamePattern::Program::search_one_by_one(std::string_view name) {
    for (std::size_t position = 0; position <= name.size();) {
        if (!can_start_anywhere) {
            while (position < name.size() && !first_bytes[static_cast<unsigned char>(name[position])]) ++position;
            if (position == name.size()) return Result::no;
        }
        jobs.clear();
        registers.assign(2 * std::size_t{groups} + loops, SIZE_MAX);
        if (try_from(0, name, position)) return Result::yes;
        if (position == name.size()) break;
        std::size_t length = 0;
        character_at(name, position, length);
        position += length;
    }
    return Result::no;
}

}  // namespace abidump
