// Call frame information: how to get from a function to its caller at any instruction.
#pragma once

#include "binary/elf_file.h"
#include "values/memory.h"
#include "values/registers.h"

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <unordered_map>
#include <vector>

namespace calltrace {

// The registers as the caller will find them, as far as they are known.
struct FrameState {
    std::array<std::uint64_t, 17> general{};
    std::uint32_t known = 0;  // one bit for each register
    bool has(unsigned number) const { return known >> number & 1u; }
    void set(unsigned number, std::uint64_t value) {
        general[number] = value;
        known |= 1u << number;
    }
    std::uint64_t pc() const { return general[Registers::rip]; }
};

struct CallerFrame {
    FrameState state;                // in the caller, after the return
    std::uint64_t frameAddress = 0;  // the place of the return address is 8 bytes below
    bool wasInterrupted = false;     // the caller did not call but was interrupted by a signal
};

class FrameTable {
public:
    // Unreadable parts of the table are ignored; for the functions described there no caller can be found.
    explicit FrameTable(ElfFile& file);

    // `state.pc()` is an address in the running program, `afterCall` tells that it is a return address.
    // Nothing if there is no information, or if this is the outermost function; `isOutermost` tells which.
    std::optional<CallerFrame> caller(const FrameState& state, bool afterCall, std::uint64_t loadBias,
                                      const Memory& memory, bool& isOutermost);

    struct Rule {
        enum class Kind : std::uint8_t { Unspecified, Undefined, Same, Offset, ValueOffset, Register, At, Value };
        Kind kind = Kind::Unspecified;
        std::int64_t number = 0;
        ByteView expression;
    };
    struct Row {
        Rule frame;  // Kind::Register: register `frameRegister` plus number; Kind::Value: an expression
        unsigned frameRegister = 0;
        std::array<Rule, 17> registers{};
        bool isSignalFrame = false;
    };

private:
    struct Description {
        std::uint64_t low = 0;
        std::uint64_t high = 0;
        std::uint32_t common = 0;
        ByteView instructions;
    };
    struct Common {
        std::uint64_t codeFactor = 1;
        std::int64_t dataFactor = 1;
        std::uint8_t encoding = 0;
        bool hasAugmentation = false;
        bool isSignalFrame = false;
        ByteView instructions;
    };

    void load(ByteView data, std::uint64_t address, bool ehFrame);
    const Row* rowAt(std::uint64_t address);
    std::optional<Row> compute(const Description& description, std::uint64_t address) const;

    std::vector<Description> descriptions_;
    std::vector<Common> commons_;
    std::unordered_map<std::uint64_t, std::optional<Row>> rows_;
};

}  // namespace calltrace
