// Evaluation of DWARF expressions, which describe where a value is.
#pragma once

#include "binary/cursor.h"
#include "values/memory.h"
#include "values/registers.h"

#include <cstdint>
#include <optional>
#include <vector>

namespace calltrace {

struct Unit;

struct ExpressionContext {
    const Memory* memory = nullptr;
    const Registers* registers = nullptr;
    const Unit* unit = nullptr;  // for addresses stored by number
    std::uint64_t loadBias = 0;  // added to addresses from the file
    std::optional<std::uint64_t> frameAddress;  // DW_OP_call_frame_cfa
    std::optional<std::uint64_t> frameBase;     // DW_OP_fbreg
};

struct LocationPiece {
    enum class Kind { Memory, Register, Bytes, Lost };
    Kind kind = Kind::Lost;
    std::uint64_t place = 0;  // address or number of the register
    std::vector<std::uint8_t> bytes;
    std::uint64_t size = 0;  // 0: the whole value
};

// Nothing if the expression is damaged or uses something unknown. `start` is on the stack at the beginning.
std::optional<std::vector<LocationPiece>> evaluateLocation(ByteView expression, const ExpressionContext& context,
                                                           std::optional<std::uint64_t> start = std::nullopt);
// Same for expressions whose result is a number.
std::optional<std::uint64_t> evaluateNumber(ByteView expression, const ExpressionContext& context,
                                            std::optional<std::uint64_t> start = std::nullopt);

}  // namespace calltrace
