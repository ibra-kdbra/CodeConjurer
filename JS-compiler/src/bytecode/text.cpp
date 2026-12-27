#include "base/numbers.h"
#include "base/quote.h"
#include "base/unicode.h"
#include "bytecode/program.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>

namespace jsteps {

namespace {

std::string constantToText(const Constant& constant) {
    switch (constant.kind) {
        case Constant::Kind::Undefined: return "undefined";
        case Constant::Kind::Null: return "null";
        case Constant::Kind::False: return "false";
        case Constant::Kind::True: return "true";
        case Constant::Kind::Text: return quoted(constant.text);
        case Constant::Kind::Number: break;
    }
    return constant.number == 0 && std::signbit(constant.number) ? "-0" : numberToText(constant.number);
}

std::string operandToText(const Program& program, char kind, std::uint32_t operand) {
    switch (kind) {
        case 'v':
            if ((operand & kConstantFlag) != 0) {
                return constantToText(program.constants[operand & ~kConstantFlag]);
            }
            [[fallthrough]];
        case 'd':
        case 'r': return "r" + std::to_string(operand);
        case 'c': return "c" + std::to_string(operand);
        case 'f': return "f" + std::to_string(operand);
        case 'k': return constantToText(program.constants[operand]);
        default: return std::to_string(operand);
    }
}

class Printer {
public:
    Printer(const Program& program, const SourceText* source, Output& output)
        : program_(program), source_(source), output_(output) {}

    void run() {
        out_ = "source " + quotedUtf8(program_.sourceName) + "\n";
        for (std::uint32_t i = 0; i < program_.functions.size(); ++i) {
            print(program_.functions[i], i);
        }
        output_.write(out_);
    }

private:
    std::string textOf(std::uint32_t constant) const { return constantToText(program_.constants[constant]); }

    // One line of the source, shortened and without control characters.
    void sourceLine(std::uint32_t number) {
        constexpr std::size_t kWidth = 100;
        std::string_view line = source_->line(number);
        line.remove_prefix(std::min(line.find_first_not_of(" \t"), line.size()));
        // A line can be the whole program, and it can be needed many times.
        const std::u16string shown = toUtf16(line.substr(0, 4 * (kWidth + 1)));
        out_ += "    ; " + std::to_string(number) + ": ";
        std::size_t width = 0;
        for (std::size_t at = 0; at < shown.size() && width < kWidth; ++width) {
            const char32_t c = nextCodePoint(shown, at);
            appendUtf8(out_, c < 0x20 || (c >= 0x7F && c < 0xA0) ? U' ' : c);
        }
        out_ += width == kWidth ? "...\n" : "\n";
    }

    void collectLabels(const FunctionCode& function) {
        std::set<std::uint32_t> places;
        for (const Instruction& instruction : function.code) {
            const std::string_view kinds = infoOf(instruction.op).operands;
            if (!kinds.empty() && kinds.back() == 'l') {
                places.insert(instruction.operands[kinds.size() - 1]);
            }
        }
        for (const Guard& guard : function.guards) {
            places.insert({guard.from, guard.to, guard.handler});
        }
        labels_.clear();
        for (const std::uint32_t place : places) {
            labels_.emplace(place, "L" + std::to_string(labels_.size() + 1));
        }
    }

    std::string operand(char kind, std::uint32_t operand) const {
        return kind == 'l' ? labels_.at(operand) : operandToText(program_, kind, operand);
    }

    void print(const FunctionCode& function, std::uint32_t number) {
        collectLabels(function);
        out_ += "\nfunction f" + std::to_string(number);
        if (function.name != kNoText) {
            out_ += " " + textOf(function.name);
        }
        out_ += " length=" + std::to_string(function.length) + " parameters=" + std::to_string(function.parameters) +
                " registers=" + std::to_string(function.registers) + " carriers=" + std::to_string(function.carriers);
        out_ += function.constructs ? " constructs" : "";
        out_ += function.isArrow ? " arrow" : "";
        out_ += "\n";
        if (source_ != nullptr && !function.variables.empty()) {
            out_ += "    ; variables: " + function.variables + "\n";
        }
        auto line = function.lines.begin();
        auto spot = function.spots.begin();
        for (std::uint32_t i = 0; i < function.code.size(); ++i) {
            for (; line != function.lines.end() && line->instruction == i; ++line) {
                if (source_ != nullptr) {
                    sourceLine(line->line);
                }
            }
            printLabel(i);
            output_.write(out_);
            out_.clear();
            const OpcodeInfo& info = infoOf(function.code[i].op);
            out_ += "    " + std::string(info.name);
            for (std::size_t o = 0; o < info.operands.size(); ++o) {
                out_ += (o == 0 ? " " : ", ") + operand(info.operands[o], function.code[i].operands[o]);
            }
            if (spot != function.spots.end() && spot->instruction == i) {
                const std::size_t width = out_.size();
                out_.append(width < 39 ? 39 - width : 1, ' ');
                out_ += "@" + std::to_string(spot->at.line) + ":" + std::to_string(spot->at.column);
                if (spot->text != kNoText) {
                    out_ += " " + textOf(spot->text);
                }
                ++spot;
            }
            out_ += "\n";
        }
        printLabel(static_cast<std::uint32_t>(function.code.size()));
        for (const Guard& guard : function.guards) {
            out_ += "    guard " + labels_.at(guard.from) + ", " + labels_.at(guard.to) + ", " +
                    labels_.at(guard.handler) + ", c" + std::to_string(guard.carrier) + "\n";
        }
    }

    void printLabel(std::uint32_t place) {
        if (const auto found = labels_.find(place); found != labels_.end()) {
            out_ += found->second + ":\n";
        }
    }

    const Program& program_;
    const SourceText* source_;
    Output& output_;
    std::map<std::uint32_t, std::string> labels_;
    std::string out_;
};

}  // namespace

std::string instructionToText(const Program& program, const Instruction& instruction) {
    const OpcodeInfo& info = infoOf(instruction.op);
    std::string out(info.name);
    for (std::size_t o = 0; o < info.operands.size(); ++o) {
        out += (o == 0 ? " " : ", ") + operandToText(program, info.operands[o], instruction.operands[o]);
    }
    return out;
}

void printProgram(const Program& program, const SourceText* source, Output& out) {
    Printer(program, source, out).run();
}

}  // namespace jsteps
