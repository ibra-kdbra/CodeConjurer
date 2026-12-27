#include "bytecode/program.h"

#include <cstring>
#include <limits>

namespace jsteps {

const OpcodeInfo& infoOf(Opcode op) {
    static constexpr OpcodeInfo kInfos[] = {
#define X(name, text, operands) {text, operands},
        JSTEPS_INSTRUCTIONS(X)
#undef X
    };
    return kInfos[static_cast<std::size_t>(op)];
}

// ------------------------------------------------------------- ConstantPool

std::uint32_t ConstantPool::push(Constant constant) {
    // The text is here and in the table, together with some pointers.
    constexpr std::size_t kEntry = 64;
    budget_.take(kEntry + 2 * constant.text.size() * sizeof(char16_t));
    budget_.append(constants_, std::move(constant));
    return static_cast<std::uint32_t>(constants_.size() - 1);
}

std::uint32_t ConstantPool::text(std::u16string_view text) {
    const auto [place, added] = texts_.try_emplace(std::u16string(text), 0);
    if (added) {
        place->second = push({Constant::Kind::Text, 0, place->first});
    }
    return place->second;
}

std::uint32_t ConstantPool::number(double value) {
    // Told apart by their bits, because 0 and -0 are different constants.
    std::uint64_t bits;
    if (value != value) {
        value = std::numeric_limits<double>::quiet_NaN();
    }
    std::memcpy(&bits, &value, sizeof bits);
    const auto [place, added] = numbers_.try_emplace(bits, 0);
    if (added) {
        place->second = push({Constant::Kind::Number, value, {}});
    }
    return place->second;
}

std::uint32_t ConstantPool::special(Constant::Kind kind) {
    std::uint32_t& place = specials_[static_cast<std::size_t>(kind)];
    if (place == kNoText) {
        place = push({kind, 0, {}});
    }
    return place;
}

std::uint32_t ConstantPool::add(const Constant& constant) {
    switch (constant.kind) {
        case Constant::Kind::Number: return number(constant.number);
        case Constant::Kind::Text: return text(constant.text);
        default: return special(constant.kind);
    }
}

void normalize(Program& program) {
    std::vector<Constant> ordered;
    Budget passing(std::numeric_limits<std::size_t>::max());  // the old constants are released at the end
    ConstantPool pool(ordered, passing);
    const auto renumber = [&](std::uint32_t& index) { index = pool.add(program.constants[index]); };
    for (FunctionCode& function : program.functions) {
        if (function.name != kNoText) {
            renumber(function.name);
        }
        auto spot = function.spots.begin();
        for (std::uint32_t i = 0; i < function.code.size(); ++i) {
            Instruction& instruction = function.code[i];
            const std::string_view kinds = infoOf(instruction.op).operands;
            for (std::size_t o = 0; o < kinds.size(); ++o) {
                std::uint32_t& operand = instruction.operands[o];
                if (kinds[o] == 'k') {
                    renumber(operand);
                } else if (kinds[o] == 'v' && (operand & kConstantFlag) != 0) {
                    operand &= ~kConstantFlag;
                    renumber(operand);
                    operand |= kConstantFlag;
                }
            }
            if (spot != function.spots.end() && spot->instruction == i) {
                if (spot->text != kNoText) {
                    renumber(spot->text);
                }
                ++spot;
            }
        }
    }
    program.constants = std::move(ordered);
}

}  // namespace jsteps
