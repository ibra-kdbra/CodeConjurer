#include "base/fault.h"
#include "base/numbers.h"
#include "base/unicode.h"
#include "bytecode/program.h"

#include <algorithm>
#include <limits>

namespace jsteps {

namespace {

const std::unordered_map<std::string_view, Opcode>& opcodes() {
    static const std::unordered_map<std::string_view, Opcode> kNames = {
#define X(name, text, operands) {text, Opcode::name},
        JSTEPS_INSTRUCTIONS(X)
#undef X
    };
    return kNames;
}

// Reads assembly text line by line.
class Assembler {
public:
    Assembler(const SourceText& source, std::size_t memory) : text_(source.text()), budget_(memory) {}

    Program run() {
        while (at_ < text_.size()) {
            readLine();
        }
        endFunction();
        if (program_.functions.empty()) {
            fail("the program has no function");
        }
        Problem problem;
        if (!checkProgram(program_, problem)) {
            const Places& places = places_[problem.function];
            throw error(problem.text,
                        problem.instruction == kNoText ? places.function : places.instructions[problem.instruction]);
        }
        normalize(program_);
        return std::move(program_);
    }

private:
    // A label that was used, maybe before its place is known.
    struct Use {
        std::string name;
        Position at;
        std::uint32_t instruction;  // or index of a guard
        std::size_t operand;
        bool inGuard;
    };
    struct Places {
        Position function;
        std::vector<Position> instructions;
    };

    static InputError error(const std::string& text, Position at) { return {"AssemblyError", text, at}; }
    [[noreturn]] void fail(const std::string& text) const { throw error(text, position()); }
    [[noreturn]] void failAt(const std::string& text, Position at) const { throw error(text, at); }

    // ---------------------------------------------------------- characters

    Position position() const { return {line_, column_}; }
    // The next character, 0 at the end.
    char32_t peek() const {
        char32_t c = 0;
        return at_ < text_.size() && decodeUtf8(text_, at_, c) != 0 ? c : at_ < text_.size() ? kReplacement : 0;
    }
    bool atLineEnd() const { return at_ >= text_.size() || isLineEnd(peek()); }
    void skip() {
        char32_t c = 0;
        const std::size_t length = decodeUtf8(text_, at_, c);
        if (length == 0) {
            fail("invalid UTF-8");
        }
        at_ += length;
        if (!isLineEnd(c)) {
            ++column_;
            return;
        }
        if (c == '\r' && at_ < text_.size() && text_[at_] == '\n') {
            ++at_;
        }
        ++line_;
        column_ = 1;
    }
    void skipBlanks() {
        while (at_ < text_.size() && isBlank(peek())) {
            skip();
        }
        if (at_ < text_.size() && text_[at_] == ';') {
            while (!atLineEnd()) {
                skip();
            }
        }
    }
    bool accept(char c) {
        skipBlanks();
        if (at_ < text_.size() && text_[at_] == c) {
            skip();
            return true;
        }
        return false;
    }
    void expect(char c) {
        if (!accept(c)) {
            fail(std::string("'") + c + "' is missing");
        }
    }
    // Letters, digits and the characters . _ + -
    std::string_view word() {
        skipBlanks();
        const std::size_t start = at_;
        while (at_ < text_.size()) {
            const char c = text_[at_];
            const bool belongs = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                                 c == '.' || c == '_' || c == '+' || c == '-';
            if (!belongs) {
                break;
            }
            skip();
        }
        return text_.substr(start, at_ - start);
    }

    // -------------------------------------------------------------- tokens

    std::uint32_t whole(std::string_view digits, Position at) const {
        if (digits.empty() || digits.find_first_not_of("0123456789") != digits.npos) {
            failAt("a whole number is expected", at);
        }
        std::uint64_t value = 0;
        for (const char c : digits) {
            value = value * 10 + static_cast<unsigned>(c - '0');
            if (value > std::numeric_limits<std::uint32_t>::max()) {
                failAt("the number is too large", at);
            }
        }
        return static_cast<std::uint32_t>(value);
    }

    // A letter with a number: r5, c0, f12.
    std::uint32_t numbered(char letter, const char* what) {
        skipBlanks();
        const Position at = position();
        const std::string_view name = word();
        if (name.size() < 2 || name[0] != letter) {
            failAt(std::string(what) + " is expected", at);
        }
        const std::uint32_t value = whole(name.substr(1), at);
        if (value >= kConstantFlag) {
            failAt("the number is too large", at);
        }
        return value;
    }

    bool atText() {
        skipBlanks();
        return at_ < text_.size() && text_[at_] == '"';
    }

    std::u16string quotedText() {
        if (!atText()) {
            fail("a text between double quotes is expected");
        }
        skip();
        std::u16string out;
        for (;;) {
            if (atLineEnd()) {
                fail("the closing quote is missing");
            }
            const char32_t c = peek();
            const Position at = position();
            skip();
            if (c == '"') {
                return out;
            }
            if (c != '\\') {
                appendUtf16(out, c);
                continue;
            }
            const char32_t escaped = atLineEnd() ? 0 : peek();
            static constexpr std::u32string_view kLetters = U"\"\\/bfnrt";
            static constexpr std::u16string_view kMeanings = u"\"\\/\b\f\n\r\t";
            if (const std::size_t found = kLetters.find(escaped); escaped != 0 && found != kLetters.npos) {
                skip();
                out += kMeanings[found];
            } else if (escaped == 'u') {
                skip();
                unsigned unit = 0;
                for (int i = 0; i < 4; ++i) {
                    const unsigned digit = atLineEnd() ? 99 : digitValue(peek());
                    if (digit > 15) {
                        failAt("\\u needs four hexadecimal digits", at);
                    }
                    unit = unit * 16 + digit;
                    skip();
                }
                out += static_cast<char16_t>(unit);
            } else {
                failAt("unknown escape sequence", at);
            }
        }
    }

    std::uint32_t constantValue() {
        if (atText()) {
            return pool_.text(quotedText());
        }
        const Position at = position();
        const std::string_view name = word();
        if (name == "undefined") {
            return pool_.special(Constant::Kind::Undefined);
        }
        if (name == "null") {
            return pool_.special(Constant::Kind::Null);
        }
        if (name == "true") {
            return pool_.special(Constant::Kind::True);
        }
        if (name == "false") {
            return pool_.special(Constant::Kind::False);
        }
        // The rules of JavaScript for numbers fit, apart from other radixes.
        const double value = textToNumber(toUtf16(name));
        const bool plain = name.size() < 2 || name[0] != '0' || digitValue(static_cast<unsigned char>(name[1])) < 10 ||
                           name[1] == '.' || name[1] == 'e' || name[1] == 'E';
        if (name.empty() || (value != value && name != "NaN") || !plain) {
            failAt("a register or a constant is expected", at);
        }
        return pool_.number(value);
    }

    // --------------------------------------------------------------- lines

    void readLine() {
        skipBlanks();
        if (!atLineEnd()) {
            readContent();
            skipBlanks();
            if (!atLineEnd()) {
                fail("the line should end here");
            }
        }
        if (at_ < text_.size()) {
            skip();
        }
    }

    void readContent() {
        const Position start = position();
        const std::string_view name = word();
        if (name.empty()) {
            fail("an instruction is expected");
        }
        if (at_ < text_.size() && text_[at_] == ':') {
            skip();
            readLabel(name, start);
        } else if (name == "source") {
            if (hasSource_ || !program_.functions.empty()) {
                failAt("the name of the source stands once, at the start", start);
            }
            hasSource_ = true;
            program_.sourceName = toUtf8(quotedText());
        } else if (name == "function") {
            endFunction();
            readFunction(start);
        } else if (program_.functions.empty()) {
            failAt("this has to be inside of a function", start);
        } else if (name == "guard") {
            readGuard();
        } else {
            readInstruction(name, start);
        }
    }

    void readFunction(Position start) {
        const Position at = position();
        if (numbered('f', "the number of the function") != program_.functions.size()) {
            failAt("functions are numbered in order, here is f" + std::to_string(program_.functions.size()), at);
        }
        FunctionCode function;
        if (atText()) {
            function.name = pool_.text(quotedText());
        }
        hasLength_ = hasRegisters_ = hasCarriers_ = false;
        for (skipBlanks(); !atLineEnd(); skipBlanks()) {
            const Position place = position();
            const std::string_view name = word();
            if (name == "constructs") {
                function.constructs = true;
            } else if (name == "arrow") {
                function.isArrow = true;
            } else if (name == "length" || name == "parameters" || name == "registers" || name == "carriers") {
                expect('=');
                skipBlanks();
                const Position valueAt = position();
                const std::uint32_t value = whole(word(), valueAt);
                if (name == "length") {
                    function.length = value;
                    hasLength_ = true;
                } else if (name == "parameters") {
                    function.parameters = value;
                } else if (name == "registers") {
                    function.registers = value;
                    hasRegisters_ = true;
                } else {
                    function.carriers = value;
                    hasCarriers_ = true;
                }
            } else {
                failAt("unknown property of a function", place);
            }
        }
        budget_.append(program_.functions, std::move(function));
        budget_.append(places_, {start, {}});
    }

    void readLabel(std::string_view name, Position at) {
        if (program_.functions.empty()) {
            failAt("this has to be inside of a function", at);
        }
        const auto place = static_cast<std::uint32_t>(program_.functions.back().code.size());
        constexpr std::size_t kEntry = 64;  // about what the table needs for a label
        budget_.take(kEntry + name.size());
        if (!labels_.emplace(std::string(name), place).second) {
            failAt("the label " + std::string(name) + " exists twice", at);
        }
    }

    // Notes the use of a label; endFunction() puts the place there.
    void labelUse(std::uint32_t instruction, std::size_t operand, bool inGuard) {
        skipBlanks();
        const Position at = position();
        const std::string_view name = word();
        if (name.empty()) {
            failAt("a label is expected", at);
        }
        budget_.take(name.size());
        budget_.append(uses_, {std::string(name), at, instruction, operand, inGuard});
    }

    void readGuard() {
        FunctionCode& function = program_.functions.back();
        const auto index = static_cast<std::uint32_t>(function.guards.size());
        for (std::size_t i = 0; i < 3; ++i) {
            labelUse(index, i, true);
            expect(',');
        }
        Guard guard;
        guard.carrier = numbered('c', "a carrier");
        carriersUsed_ = std::max(carriersUsed_, guard.carrier + 1);
        budget_.append(function.guards, guard);
    }

    void readInstruction(std::string_view name, Position start) {
        const auto found = opcodes().find(name);
        if (found == opcodes().end()) {
            failAt("unknown instruction '" + std::string(name) + "'", start);
        }
        FunctionCode& function = program_.functions.back();
        const auto index = static_cast<std::uint32_t>(function.code.size());
        Instruction instruction;
        instruction.op = found->second;
        const std::string_view kinds = infoOf(instruction.op).operands;
        for (std::size_t i = 0; i < kinds.size(); ++i) {
            if (i > 0) {
                expect(',');
            }
            instruction.operands[i] = readOperand(kinds[i], index, i);
        }
        noteGroup(instruction);
        skipBlanks();
        if (accept('@')) {
            Spot spot;
            spot.instruction = index;
            Position at = position();
            spot.at.line = whole(word(), at);
            expect(':');
            at = position();
            spot.at.column = whole(word(), at);
            if (atText()) {
                spot.text = pool_.text(quotedText());
            }
            budget_.append(function.spots, spot);
        }
        budget_.append(function.code, instruction);
        budget_.append(places_.back().instructions, start);
    }

    std::uint32_t readOperand(char kind, std::uint32_t instruction, std::size_t index) {
        skipBlanks();
        const Position at = position();
        switch (kind) {
            case 'v':
                // No constant begins with an r.
                if (at_ >= text_.size() || text_[at_] != 'r') {
                    return constantValue() | kConstantFlag;
                }
                [[fallthrough]];
            case 'd':
            case 'r': {
                const std::uint32_t number = numbered('r', "a register");
                registersUsed_ = std::max(registersUsed_, number + 1);
                return number;
            }
            case 'c': {
                const std::uint32_t number = numbered('c', "a carrier");
                carriersUsed_ = std::max(carriersUsed_, number + 1);
                return number;
            }
            case 'k': return pool_.text(quotedText());
            case 'f': return numbered('f', "a function");
            case 'l': labelUse(instruction, index, false); return 0;
            default: return whole(word(), at);
        }
    }

    // Registers that a call uses without naming them.
    void noteGroup(const Instruction& instruction) {
        std::uint64_t count = 0;
        if (instruction.op == Opcode::Call || instruction.op == Opcode::New) {
            count = std::uint64_t{instruction.operands[2]} + 2;
        } else if (instruction.op == Opcode::CallList || instruction.op == Opcode::NewList) {
            count = 3;
        }
        const std::uint64_t end = std::min<std::uint64_t>(instruction.operands[1] + count, kConstantFlag);
        if (count != 0) {
            registersUsed_ = std::max(registersUsed_, static_cast<std::uint32_t>(end));
        }
    }

    // Puts in what is only known at the end of a function.
    void endFunction() {
        if (program_.functions.empty()) {
            return;
        }
        FunctionCode& function = program_.functions.back();
        for (const Use& use : uses_) {
            const auto found = labels_.find(use.name);
            if (found == labels_.end()) {
                failAt("there is no label " + use.name + " in this function", use.at);
            }
            if (use.inGuard) {
                Guard& guard = function.guards[use.instruction];
                (use.operand == 0 ? guard.from : use.operand == 1 ? guard.to : guard.handler) = found->second;
            } else {
                function.code[use.instruction].operands[use.operand] = found->second;
            }
        }
        if (!hasLength_) {
            function.length = function.parameters;
        }
        if (!hasRegisters_) {
            function.registers = std::max(registersUsed_, function.parameters);
        }
        if (!hasCarriers_) {
            function.carriers = std::max(carriersUsed_, 1U);
        }
        uses_.clear();
        labels_.clear();
        registersUsed_ = 0;
        carriersUsed_ = 0;
    }

    std::string_view text_;
    std::size_t at_ = 0;
    std::uint32_t line_ = 1;
    std::uint32_t column_ = 1;

    Budget budget_;
    Program program_;
    ConstantPool pool_{program_.constants, budget_};
    std::vector<Places> places_;
    bool hasSource_ = false;
    // Of the current function.
    std::unordered_map<std::string, std::uint32_t> labels_;
    std::vector<Use> uses_;
    std::uint32_t registersUsed_ = 0;
    std::uint32_t carriersUsed_ = 0;
    bool hasLength_ = false;
    bool hasRegisters_ = false;
    bool hasCarriers_ = false;
};

}  // namespace

Program assemble(const SourceText& text, std::size_t memory) { return Assembler(text, memory).run(); }

}  // namespace jsteps
