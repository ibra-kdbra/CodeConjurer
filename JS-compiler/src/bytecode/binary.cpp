#include "base/fault.h"
#include "base/unicode.h"
#include "bytecode/program.h"

#include <cstring>
#include <limits>

namespace jsteps {

namespace {

// Six letters, a byte that no text contains, and the version of the format.
constexpr char kStart[] = {'J', 'S', 'T', 'E', 'P', 'S', '\x1A', 1};
constexpr std::string_view kMagic(kStart, 7);

// All numbers are stored with the lowest byte first, whatever the machine does.
class ByteWriter {
public:
    void byte(unsigned value) { out_ += static_cast<char>(value); }
    void word(std::uint32_t value) {
        for (int shift = 0; shift < 32; shift += 8) {
            byte((value >> shift) & 0xFF);
        }
    }
    void number(double value) {
        std::uint64_t bits;
        std::memcpy(&bits, &value, sizeof bits);
        word(static_cast<std::uint32_t>(bits));
        word(static_cast<std::uint32_t>(bits >> 32));
    }
    void text(std::u16string_view units) {
        word(static_cast<std::uint32_t>(units.size()));
        for (const char16_t unit : units) {
            byte(unit & 0xFF);
            byte(unit >> 8);
        }
    }
    void raw(std::string_view bytes) { out_ += bytes; }
    std::string take() { return std::move(out_); }

private:
    std::string out_;
};

class ByteReader {
public:
    ByteReader(std::string_view bytes, Budget& budget) : bytes_(bytes), budget_(budget) {}

    [[noreturn]] void fail(const std::string& text, std::size_t at) const {
        throw InputError("BytecodeError", "byte " + std::to_string(at) + ": " + text);
    }

    unsigned byte() {
        need(1);
        return static_cast<unsigned char>(bytes_[at_++]);
    }
    std::uint32_t word() {
        need(4);
        std::uint32_t value = 0;
        for (int shift = 0; shift < 32; shift += 8) {
            value |= static_cast<std::uint32_t>(static_cast<unsigned char>(bytes_[at_++])) << shift;
        }
        return value;
    }
    double number() {
        const std::uint64_t low = word();
        const std::uint64_t bits = low | (std::uint64_t{word()} << 32);
        double value;
        std::memcpy(&value, &bits, sizeof value);
        // Other patterns of "not a number" have a meaning inside of the engine.
        return value != value ? std::numeric_limits<double>::quiet_NaN() : value;
    }
    std::u16string text() {
        const std::uint32_t size = count(2);
        budget_.take(size * sizeof(char16_t));
        std::u16string units(size, u'\0');
        for (char16_t& unit : units) {
            const unsigned low = byte();
            unit = static_cast<char16_t>(low | (byte() << 8));
        }
        return units;
    }
    // Number of items that need at least `each` bytes. Items that cannot be in
    // the rest of the file are refused before any memory is taken for them.
    std::uint32_t count(std::size_t each) {
        const std::size_t at = at_;
        const std::uint32_t value = word();
        if (value > (bytes_.size() - at_) / each) {
            fail("the file is too short for this number of items", at);
        }
        return value;
    }
    void skip(std::size_t bytes) { at_ += bytes; }
    std::size_t at() const { return at_; }
    bool atEnd() const { return at_ == bytes_.size(); }

private:
    void need(std::size_t bytes) const {
        if (bytes_.size() - at_ < bytes) {
            fail("the file ends too early", at_);
        }
    }

    std::string_view bytes_;
    Budget& budget_;
    std::size_t at_ = 0;
};

// Optional constants are stored with 0 for "none".
std::uint32_t shifted(std::uint32_t constant) { return constant == kNoText ? 0 : constant + 1; }
std::uint32_t unshifted(std::uint32_t stored) { return stored == 0 ? kNoText : stored - 1; }

void writeFunction(ByteWriter& out, const FunctionCode& function) {
    out.word(shifted(function.name));
    out.word(function.length);
    out.word(function.parameters);
    out.word(function.registers);
    out.word(function.carriers);
    out.byte((function.constructs ? 1 : 0) | (function.isArrow ? 2 : 0));
    out.word(static_cast<std::uint32_t>(function.code.size()));
    for (const Instruction& instruction : function.code) {
        out.byte(static_cast<unsigned>(instruction.op));
        for (std::size_t o = 0; o < infoOf(instruction.op).operands.size(); ++o) {
            out.word(instruction.operands[o]);
        }
    }
    out.word(static_cast<std::uint32_t>(function.spots.size()));
    for (const Spot& spot : function.spots) {
        out.word(spot.instruction);
        out.word(spot.at.line);
        out.word(spot.at.column);
        out.word(shifted(spot.text));
    }
    out.word(static_cast<std::uint32_t>(function.guards.size()));
    for (const Guard& guard : function.guards) {
        out.word(guard.from);
        out.word(guard.to);
        out.word(guard.handler);
        out.word(guard.carrier);
    }
}

FunctionCode readFunction(ByteReader& in, Budget& budget) {
    FunctionCode function;
    function.name = unshifted(in.word());
    function.length = in.word();
    function.parameters = in.word();
    function.registers = in.word();
    function.carriers = in.word();
    const std::size_t flagsAt = in.at();
    const unsigned flags = in.byte();
    if (flags > 3) {
        in.fail("unknown properties of a function", flagsAt);
    }
    function.constructs = (flags & 1) != 0;
    function.isArrow = (flags & 2) != 0;
    const std::uint32_t instructions = in.count(1);
    for (std::uint32_t i = 0; i < instructions; ++i) {
        const std::size_t at = in.at();
        const unsigned op = in.byte();
        if (op >= kOpcodeCount) {
            in.fail("unknown instruction " + std::to_string(op), at);
        }
        Instruction instruction;
        instruction.op = static_cast<Opcode>(op);
        for (std::size_t o = 0; o < infoOf(instruction.op).operands.size(); ++o) {
            instruction.operands[o] = in.word();
        }
        budget.append(function.code, instruction);
    }
    for (std::uint32_t left = in.count(16); left > 0; --left) {
        Spot spot;
        spot.instruction = in.word();
        spot.at.line = in.word();
        spot.at.column = in.word();
        spot.text = unshifted(in.word());
        budget.append(function.spots, spot);
    }
    for (std::uint32_t left = in.count(16); left > 0; --left) {
        Guard guard;
        guard.from = in.word();
        guard.to = in.word();
        guard.handler = in.word();
        guard.carrier = in.word();
        budget.append(function.guards, guard);
    }
    return function;
}

}  // namespace

bool looksBinary(std::string_view bytes) { return bytes.substr(0, kMagic.size()) == kMagic; }

std::string programToBinary(const Program& program) {
    ByteWriter out;
    out.raw(std::string_view(kStart, sizeof kStart));
    out.text(toUtf16(program.sourceName));
    out.word(static_cast<std::uint32_t>(program.constants.size()));
    for (const Constant& constant : program.constants) {
        out.byte(static_cast<unsigned>(constant.kind));
        if (constant.kind == Constant::Kind::Number) {
            out.number(constant.number);
        } else if (constant.kind == Constant::Kind::Text) {
            out.text(constant.text);
        }
    }
    out.word(static_cast<std::uint32_t>(program.functions.size()));
    for (const FunctionCode& function : program.functions) {
        writeFunction(out, function);
    }
    return out.take();
}

Program programFromBinary(std::string_view bytes, std::size_t memory) {
    Budget budget(memory);
    ByteReader in(bytes, budget);
    if (!looksBinary(bytes)) {
        in.fail("this is not a bytecode file", 0);
    }
    in.skip(kMagic.size());
    if (const unsigned version = in.byte(); version != static_cast<unsigned char>(kStart[7])) {
        in.fail("version " + std::to_string(version) + " of the format is not supported", kMagic.size());
    }
    Program program;
    program.sourceName = toUtf8(in.text());
    for (std::uint32_t left = in.count(1); left > 0; --left) {
        const std::size_t at = in.at();
        const unsigned kind = in.byte();
        if (kind > static_cast<unsigned>(Constant::Kind::Text)) {
            in.fail("unknown kind of constant", at);
        }
        Constant constant;
        constant.kind = static_cast<Constant::Kind>(kind);
        if (constant.kind == Constant::Kind::Number) {
            constant.number = in.number();
        } else if (constant.kind == Constant::Kind::Text) {
            constant.text = in.text();
        }
        budget.append(program.constants, std::move(constant));
    }
    for (std::uint32_t left = in.count(1); left > 0; --left) {
        budget.append(program.functions, readFunction(in, budget));
    }
    if (!in.atEnd()) {
        in.fail("something follows after the end of the program", in.at());
    }
    Problem problem;
    if (!checkProgram(program, problem)) {
        const std::string place =
            problem.instruction == kNoText ? "" : ", instruction " + std::to_string(problem.instruction);
        throw InputError("BytecodeError", "function f" + std::to_string(problem.function) + place + ": " + problem.text);
    }
    return program;
}

}  // namespace jsteps
