#include "bytecode/program.h"

namespace jsteps {

namespace {

class Checker {
public:
    Checker(const Program& program, Problem& problem) : program_(program), problem_(problem) {}

    bool run() {
        if (program_.functions.empty()) {
            return fault(kNoText, "the program has no function");
        }
        for (std::uint32_t i = 0; i < program_.functions.size(); ++i) {
            problem_.function = i;
            if (!checkFunction(program_.functions[i])) {
                return false;
            }
        }
        return true;
    }

private:
    bool fault(std::uint32_t instruction, std::string text) {
        problem_.instruction = instruction;
        problem_.text = std::move(text);
        return false;
    }

    bool isText(std::uint32_t constant) const {
        return constant < program_.constants.size() && program_.constants[constant].kind == Constant::Kind::Text;
    }

    bool checkFunction(const FunctionCode& function) {
        const auto count = static_cast<std::uint32_t>(function.code.size());
        if (function.name != kNoText && !isText(function.name)) {
            return fault(kNoText, "the name of the function is no text constant");
        }
        if (function.registers > kMaxPerFunction || function.carriers > kMaxPerFunction ||
            function.code.size() > kMaxPerFunction) {
            return fault(kNoText, "the function is too large");
        }
        if (function.carriers == 0) {
            return fault(kNoText, "a function needs at least the carrier c0");
        }
        if (function.parameters > function.registers) {
            return fault(kNoText, "there are more parameters than registers");
        }
        if (count == 0 || !endsPath(function.code.back().op)) {
            return fault(kNoText, "the end of the function can be reached without return, throw or jump");
        }
        for (std::uint32_t i = 0; i < count; ++i) {
            if (!checkInstruction(function, i, count)) {
                return false;
            }
        }
        return checkSpots(function, count) && checkGuards(function, count);
    }

    bool checkInstruction(const FunctionCode& function, std::uint32_t at, std::uint32_t count) {
        const Instruction& instruction = function.code[at];
        const std::string_view kinds = infoOf(instruction.op).operands;
        for (std::size_t o = 0; o < kinds.size(); ++o) {
            const std::uint32_t operand = instruction.operands[o];
            switch (kinds[o]) {
                case 'v':
                    if ((operand & kConstantFlag) != 0) {
                        if ((operand & ~kConstantFlag) >= program_.constants.size()) {
                            return fault(at, "there is no such constant");
                        }
                        break;
                    }
                    [[fallthrough]];
                case 'd':
                case 'r':
                    if (operand >= function.registers) {
                        return fault(at, "there is no register r" + std::to_string(operand));
                    }
                    break;
                case 'c':
                    if (operand >= function.carriers) {
                        return fault(at, "there is no carrier c" + std::to_string(operand));
                    }
                    break;
                case 'k':
                    if (!isText(operand)) {
                        return fault(at, "the name is no text constant");
                    }
                    break;
                case 'l':
                    if (operand >= count) {
                        return fault(at, "the jump leaves the function");
                    }
                    break;
                case 'f':
                    if (operand >= program_.functions.size()) {
                        return fault(at, "there is no function f" + std::to_string(operand));
                    }
                    break;
                default: break;
            }
        }
        // Calls use a group of registers: function, this, arguments.
        std::uint64_t group = 0;
        switch (instruction.op) {
            case Opcode::Call:
            case Opcode::New: group = std::uint64_t{instruction.operands[2]} + 2; break;
            case Opcode::CallList:
            case Opcode::NewList: group = 3; break;
            default: break;
        }
        if (instruction.op == Opcode::Scope && instruction.operands[2] > kMaxPerFunction) {
            return fault(at, "the scope is too large");
        }
        if (instruction.operands[1] + group > function.registers && group != 0) {
            return fault(at, "the arguments of the call lie outside of the registers");
        }
        return true;
    }

    bool checkSpots(const FunctionCode& function, std::uint32_t count) {
        std::uint32_t next = 0;
        for (const Spot& spot : function.spots) {
            if (spot.instruction < next || spot.instruction >= count) {
                return fault(kNoText, "the list of source positions is not in order");
            }
            if (spot.text != kNoText && !isText(spot.text)) {
                return fault(spot.instruction, "the description is no text constant");
            }
            next = spot.instruction + 1;
        }
        return true;
    }

    bool checkGuards(const FunctionCode& function, std::uint32_t count) {
        for (const Guard& guard : function.guards) {
            if (guard.from >= guard.to || guard.to > count || guard.handler >= count) {
                return fault(kNoText, "a guard has a range that does not exist");
            }
            if (guard.carrier >= function.carriers) {
                return fault(kNoText, "a guard uses the missing carrier c" + std::to_string(guard.carrier));
            }
        }
        return true;
    }

    const Program& program_;
    Problem& problem_;
};

}  // namespace

bool checkProgram(const Program& program, Problem& problem) { return Checker(program, problem).run(); }

}  // namespace jsteps
