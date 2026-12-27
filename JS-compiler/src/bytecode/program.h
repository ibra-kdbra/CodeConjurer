#pragma once

#include "base/budget.h"
#include "base/output.h"
#include "base/position.h"
#include "base/source.h"
#include "bytecode/instructions.h"

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace jsteps {

struct Constant {
    enum class Kind : std::uint8_t { Undefined, Null, False, True, Number, Text };

    Kind kind = Kind::Undefined;
    double number = 0;
    std::u16string text;
};

struct Instruction {
    Opcode op = Opcode::Set;
    std::uint32_t operands[kMaxOperands] = {};
};

// Set in an operand of the kind v if it names a constant and not a register.
constexpr std::uint32_t kConstantFlag = 0x80000000;
// Limit for registers, carriers and instructions of one function.
constexpr std::uint32_t kMaxPerFunction = 1u << 24;
constexpr std::uint32_t kNoText = 0xFFFFFFFF;

// Where in the source an instruction comes from, for the report of errors. An
// instruction without such an entry belongs to the closest one before it.
struct Spot {
    std::uint32_t instruction = 0;
    Position at;
    std::uint32_t text = kNoText;  // constant: how a message names the operand
};

// Exceptions between the instructions `from` and `to` (not included) continue at
// `handler`, with the exception in a carrier. The first entry that fits counts.
struct Guard {
    std::uint32_t from = 0;
    std::uint32_t to = 0;
    std::uint32_t handler = 0;
    std::uint32_t carrier = 0;
};

struct FunctionCode {
    std::uint32_t name = kNoText;  // constant
    std::uint32_t length = 0;      // the property `length`
    std::uint32_t parameters = 0;  // arguments that are copied to r0, r1 ...
    std::uint32_t registers = 0;
    std::uint32_t carriers = 1;
    bool constructs = false;
    bool isArrow = false;
    std::vector<Instruction> code;
    std::vector<Spot> spots;  // sorted by instruction
    std::vector<Guard> guards;

    // Only for comments in the assembly text, not part of the binary form.
    struct LineNote {
        std::uint32_t instruction;
        std::uint32_t line;
    };
    std::vector<LineNote> lines;
    std::string variables;
};

// A compiled program. Function 0 is the program itself.
struct Program {
    std::string sourceName;  // UTF-8
    std::vector<Constant> constants;
    std::vector<FunctionCode> functions;
};

// Collects constants, each only once.
class ConstantPool {
public:
    ConstantPool(std::vector<Constant>& constants, Budget& budget) : constants_(constants), budget_(budget) {}

    std::uint32_t text(std::u16string_view text);
    std::uint32_t number(double value);
    std::uint32_t special(Constant::Kind kind);
    std::uint32_t add(const Constant& constant);

private:
    std::uint32_t push(Constant constant);

    std::vector<Constant>& constants_;
    Budget& budget_;
    std::unordered_map<std::u16string, std::uint32_t> texts_;
    std::unordered_map<std::uint64_t, std::uint32_t> numbers_;
    std::uint32_t specials_[4] = {kNoText, kNoText, kNoText, kNoText};
};

// Numbers the constants in the order in which the program uses them and drops
// the unused ones, so that equal programs have equal bytes.
void normalize(Program& program);

// A fault that the check found.
struct Problem {
    std::uint32_t function = 0;
    std::uint32_t instruction = kNoText;  // kNoText: the function as a whole
    std::string text;
};
// Whether the machine can run the program without looking at the operands again.
// Returns false and describes the first fault otherwise.
bool checkProgram(const Program& program, Problem& problem);

// One instruction as assembly text; jump targets are numbers of instructions.
std::string instructionToText(const Program& program, const Instruction& instruction);
// Assembly text. If there is a `source`, comments show its lines.
void printProgram(const Program& program, const SourceText* source, Output& out);
// Throws InputError with a position, and LimitReached if more than `memory` bytes
// are needed.
Program assemble(const SourceText& text, std::size_t memory = kDefaultMemory);

// Binary form.
std::string programToBinary(const Program& program);
bool looksBinary(std::string_view bytes);
// Throws InputError and LimitReached. The result is checked.
Program programFromBinary(std::string_view bytes, std::size_t memory = kDefaultMemory);

}  // namespace jsteps
